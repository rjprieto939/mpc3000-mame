// Pruebas del controlador del panel: comprueban byte a byte el protocolo de la ROM IC602.
#include "MPC3000PanelController.h"

#include <cstdio>
#include <vector>

using namespace mpc3000;

static int failures = 0;
#define CHECK(cond) do { if (! (cond)) { std::printf ("FALLO linea %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

static std::vector<uint8_t> drain (MPC3000PanelController& c)
{
    std::vector<uint8_t> v;
    uint8_t b;
    while (c.popPanelByte (b)) v.push_back (b);
    return v;
}

static std::vector<PanelEvent> events (MPC3000PanelController& c)
{
    std::vector<PanelEvent> v;
    PanelEvent e;
    while (c.popEvent (e)) v.push_back (e);
    return v;
}

int main()
{
    // Tabla del sistema operativo: pad del panel -> pad logico
    const uint8_t osTable[16] = { 0x0c, 0x0d, 0x0e, 0x0f, 0x08, 0x09, 0x0a, 0x0b, 0x04, 0x05, 0x06, 0x07, 0x00, 0x01, 0x02, 0x03 };
    for (int pad = 0; pad < 16; ++pad)
        CHECK (osTable[panelPadNumber (pad)] == pad);

    {
        MPC3000PanelController c;
        c.velocityCurve = VelocityCurve::Fixed127;
        c.padDown (0, 0.3f);                    // A01 = abajo a la izquierda -> pad 12 del panel
        c.padUp (0);
        auto b = drain (c);
        CHECK ((b == std::vector<uint8_t> { 0x90, 0x0c, 0x7f, 0x90, 0x0c, 0x00 }));
        auto ev = events (c);
        CHECK (ev.size() == 2 && ev[0].type == PanelEvent::Type::PadDown && ev[0].a == 0 && ev[0].b == 127);
    }
    {
        MPC3000PanelController c;
        c.buttonDown (Button::Num7);
        c.buttonDown (Button::Num7);            // repeticion del teclado: no se repite
        c.buttonUp (Button::Num7);
        c.buttonDown (Button::Enter);
        c.buttonUp (Button::Enter);
        auto b = drain (c);
        CHECK ((b == std::vector<uint8_t> { 0x90, 0x43, 0x7f, 0x90, 0x43, 0x00, 0x90, 0x5f, 0x7f, 0x90, 0x5f, 0x00 }));
    }
    {
        MPC3000PanelController c;
        c.wheel (2);
        c.wheel (-1);
        auto b = drain (c);
        CHECK ((b == std::vector<uint8_t> { 0xe0, 0, 0, 0xe0, 0, 0, 0xe0, 0x7f, 0x7f }));
        c.buttonDown (Button::Shift);           // SHIFT: ajuste fino, de uno en uno
        drain (c);
        c.wheel (5);
        CHECK (drain (c).size() == 3);
    }
    {
        MPC3000PanelController c;
        c.slider (100);
        c.slider (100);                         // sin cambio: no se envia
        auto b = drain (c);
        CHECK ((b == std::vector<uint8_t> { 0xb0, 0x00, 100 }));
    }
    {
        MPC3000PanelController c;
        c.padDown (15, 1.0f);
        drain (c);
        c.padPressure (15, 0.5f);
        auto b = drain (c);
        CHECK (b.size() == 3 && b[0] == 0xa0 && b[1] == panelPadNumber (15) && b[2] == 64);
    }
    {
        // curvas
        CHECK (MPC3000PanelController::applyCurve (1.0f, VelocityCurve::Linear) == 127);
        CHECK (MPC3000PanelController::applyCurve (0.0f, VelocityCurve::Linear) == 1);
        CHECK (MPC3000PanelController::applyCurve (0.5f, VelocityCurve::Log) > MPC3000PanelController::applyCurve (0.5f, VelocityCurve::Linear));
        CHECK (MPC3000PanelController::applyCurve (0.5f, VelocityCurve::Exp) < MPC3000PanelController::applyCurve (0.5f, VelocityCurve::Linear));
        CHECK (MPC3000PanelController::applyCurve (0.1f, VelocityCurve::Fixed127) == 127);
    }
    {
        // MIDI: 37-52 banco A, 53 = B01; las notas MIDI no van al flujo del panel
        MPC3000PanelController c;
        CHECK (c.midiNoteOn (37, 100));
        CHECK (c.midiNoteOn (53, 90));
        CHECK (! c.midiNoteOn (36, 90));
        CHECK (drain (c).empty());
        auto ev = events (c);
        CHECK (ev.size() == 2 && ev[0].a == 0 && ev[1].a == 16);
    }
    {
        // FULL LEVEL, PAD BANK y 16 LEVELS en el modelo local
        MPC3000PanelController c;
        c.buttonDown (Button::FullLevel); c.buttonUp (Button::FullLevel);
        CHECK (c.isFullLevel() && (c.getLeds() & ledBit (Led::FullLevel)));
        events (c);
        c.padDown (3, 0.1f);
        auto ev = events (c);
        CHECK (ev.size() == 1 && ev[0].b == 127);
        drain (c);
        c.buttonDown (Button::PadBank); c.buttonUp (Button::PadBank);
        CHECK (c.currentBank() == 1 && (c.getLeds() & ledBit (Led::BankB)));
        CHECK ((drain (c) == std::vector<uint8_t> { 0x90, 0x5c, 0x7f, 0x90, 0x5c, 0x00 })); // 'd' en el sistema
        c.buttonDown (Button::SixteenLevels); c.buttonUp (Button::SixteenLevels);
        CHECK (c.isSixteenLevels() && ! c.isFullLevel());
        events (c);
        c.padDown (15, 0.2f);
        ev = events (c);
        CHECK (ev.size() == 1 && ev[0].level == 15 && ev[0].a == 3 && ev[0].b == 127);
    }

    std::printf (failures ? "%d fallos\n" : "Todas las pruebas del panel pasan\n", failures);
    return failures ? 1 : 0;
}
