#include "MPC3000PanelController.h"

#include <cmath>

namespace mpc3000
{
MPC3000PanelController::MPC3000PanelController()
{
    updateLocalLeds();
}

int MPC3000PanelController::applyCurve (float v, VelocityCurve c) noexcept
{
    v = juce::jlimit (0.0f, 1.0f, v);
    float out = v;
    switch (c)
    {
        case VelocityCurve::Linear:   out = v; break;
        case VelocityCurve::Log:      out = std::log1p (9.0f * v) / std::log (10.0f); break;  // mas sensible al principio
        case VelocityCurve::Exp:      out = v * v; break;                                     // hay que golpear mas fuerte
        case VelocityCurve::Fixed127: return 127;
    }
    return juce::jlimit (1, 127, (int) std::lround (1.0f + out * 126.0f));
}

void MPC3000PanelController::sendPanel (uint8_t status, uint8_t d1, uint8_t d2) noexcept
{
    // Un mensaje son 3 bytes: si no caben los tres no se envia ninguno (como un bufer lleno).
    if (panelBytes.size() > 4096 - 4)
        return;
    panelBytes.push (status);
    panelBytes.push (uint8_t (d1 & 0x7f));
    panelBytes.push (uint8_t (d2 & 0x7f));
}

void MPC3000PanelController::setLed (Led l, bool on) noexcept
{
    auto cur = leds.load();
    while (! leds.compare_exchange_weak (cur, on ? uint16_t (cur | ledBit (l)) : uint16_t (cur & ~ledBit (l))))
    {
    }
}

void MPC3000PanelController::updateLocalLeds() noexcept
{
    if (! localModel.load())
        return;
    const int b = bank.load();
    setLed (Led::BankA, b == 0);
    setLed (Led::BankB, b == 1);
    setLed (Led::BankC, b == 2);
    setLed (Led::BankD, b == 3);
    setLed (Led::FullLevel, fullLevel.load());
    setLed (Led::SixteenLevels, sixteenLevels.load());
}

//==============================================================================
void MPC3000PanelController::buttonDown (Button b)
{
    const auto bit = uint64_t (1) << static_cast<int> (b);
    if (held.fetch_or (bit) & bit)
        return;   // ya estaba pulsado (repeticion del teclado)

    if (const auto code = info (b).panelCode)
        sendPanel (proto::kPadOrButton, code, 0x7f);

    // Modelo local: lo mismo que hace el sistema con estos botones.
    if (localModel.load())
    {
        switch (b)
        {
            case Button::PadBank:       bank.store ((bank.load() + 1) % kNumBanks); break;
            case Button::FullLevel:     fullLevel.store (! fullLevel.load()); sixteenLevels.store (false); break;
            case Button::SixteenLevels:
                sixteenLevels.store (! sixteenLevels.load());
                fullLevel.store (false);
                sixteenLevelsSourcePad.store (lastPad.load());
                break;
            default: break;
        }
        updateLocalLeds();
    }

    uiEvents.push ({ PanelEvent::Type::ButtonDown, static_cast<uint8_t> (b), 0, 0 });
}

void MPC3000PanelController::buttonUp (Button b)
{
    const auto bit = uint64_t (1) << static_cast<int> (b);
    if (! (held.fetch_and (~bit) & bit))
        return;
    if (const auto code = info (b).panelCode)
        sendPanel (proto::kPadOrButton, code, 0x00);
    uiEvents.push ({ PanelEvent::Type::ButtonUp, static_cast<uint8_t> (b), 0, 0 });
}

//==============================================================================
PanelEvent MPC3000PanelController::makePadEvent (PanelEvent::Type t, int bk, int pad, int value) const noexcept
{
    PanelEvent e;
    e.type = t;
    e.a = uint8_t (bk * kPadsPerBank + pad);
    e.b = int16_t (value);
    if (sixteenLevels.load() && localModel.load())
    {
        // 16 LEVELS: los 16 pads tocan el mismo sonido; el pad da el nivel del parametro.
        e.level = uint8_t (pad);
        e.a = uint8_t (sixteenLevelsSourcePad.load());
        if (sixteenLevelsParam.load() == SixteenLevelsParam::Velocity && t == PanelEvent::Type::PadDown)
            e.b = int16_t (juce::jlimit (1, 127, (pad + 1) * 8 - 1));
    }
    return e;
}

void MPC3000PanelController::hitPad (int bk, int pad, int velocity, bool fromMidi)
{
    if (fullLevel.load() && localModel.load())
        velocity = 127;
    lastPad.store (bk * kPadsPerBank + pad);
    const auto e = makePadEvent (PanelEvent::Type::PadDown, bk, pad, velocity);
    if (fromMidi)
        midiEvents.push (e);
    else
        uiEvents.push (e);
}

void MPC3000PanelController::releasePad (int bk, int pad, bool fromMidi)
{
    const auto e = makePadEvent (PanelEvent::Type::PadUp, bk, pad, 0);
    if (fromMidi)
        midiEvents.push (e);
    else
        uiEvents.push (e);
}

void MPC3000PanelController::padDown (int pad, float velocity01)
{
    if (pad < 0 || pad >= kPadsPerBank)
        return;
    const int vel = applyCurve (velocity01, velocityCurve.load());
    padsHeld.fetch_or (uint16_t (1u << pad));
    // El panel siempre manda la velocidad real: FULL LEVEL y 16 LEVELS los aplica el sistema.
    sendPanel (proto::kPadOrButton, panelPadNumber (pad), uint8_t (vel));
    hitPad (bank.load(), pad, vel, false);
}

void MPC3000PanelController::padUp (int pad)
{
    if (pad < 0 || pad >= kPadsPerBank)
        return;
    if (! (padsHeld.fetch_and (uint16_t (~(1u << pad))) & (1u << pad)))
        return;
    sendPanel (proto::kPadOrButton, panelPadNumber (pad), 0);
    releasePad (bank.load(), pad, false);
}

void MPC3000PanelController::padPressure (int pad, float pressure01)
{
    if (pad < 0 || pad >= kPadsPerBank || ! padHeld (pad))
        return;
    const int p = juce::jlimit (0, 127, (int) std::lround (pressure01 * 127.0f));
    sendPanel (proto::kPressure, panelPadNumber (pad), uint8_t (p));
    uiEvents.push (makePadEvent (PanelEvent::Type::PadPressure, bank.load(), pad, p));
}

void MPC3000PanelController::wheel (int steps)
{
    if (steps == 0)
        return;
    if (isShiftHeld())
        steps = steps > 0 ? 1 : -1;   // ajuste fino
    const int n = std::abs (steps);
    for (int i = 0; i < n; ++i)
        steps > 0 ? sendPanel (proto::kWheel, 0x00, 0x00) : sendPanel (proto::kWheel, 0x7f, 0x7f);
    uiEvents.push ({ PanelEvent::Type::Wheel, 0, int16_t (steps), 0 });
}

void MPC3000PanelController::slider (int value)
{
    value = juce::jlimit (0, 127, value);
    if (sliderPos.exchange (value) == value)
        return;
    sendPanel (proto::kSlider, 0x00, uint8_t (value));
    uiEvents.push ({ PanelEvent::Type::Slider, 0, int16_t (value), 0 });
}

//==============================================================================
bool MPC3000PanelController::midiNoteOn (int note, int velocity)
{
    int bk = 0, pad = 0;
    if (! padForNote (note, bk, pad))
        return false;
    if (velocity <= 0)
        return midiNoteOff (note);
    // La velocidad MIDI ya viene del controlador: se pasa por la curva elegida.
    hitPad (bk, pad, applyCurve (float (velocity) / 127.0f, velocityCurve.load()), true);
    return true;
}

bool MPC3000PanelController::midiNoteOff (int note)
{
    int bk = 0, pad = 0;
    if (! padForNote (note, bk, pad))
        return false;
    releasePad (bk, pad, true);
    return true;
}

void MPC3000PanelController::midiPolyPressure (int note, int pressure)
{
    int bk = 0, pad = 0;
    if (padForNote (note, bk, pad))
        midiEvents.push (makePadEvent (PanelEvent::Type::PadPressure, bk, pad, pressure));
}

void MPC3000PanelController::midiChannelPressure (int pressure)
{
    const int p = lastPad.load();
    midiEvents.push (makePadEvent (PanelEvent::Type::PadPressure, p / kPadsPerBank, p % kPadsPerBank, pressure));
}

void MPC3000PanelController::midiController (int cc, int value)
{
    if (cc == 1)
    {
        sliderPos.store (juce::jlimit (0, 127, value));
        midiEvents.push ({ PanelEvent::Type::Slider, 0, int16_t (value), 0 });
    }
}

} // namespace mpc3000
