// MPC3000 Studio - controlador del panel: hace el trabajo de la ROM IC602.
//
// Recibe la entrada de la interfaz (raton/teclado), del MIDI y del motor, y produce:
//   1. el flujo de bytes exacto que el procesador del panel envia al sistema operativo
//      (para el nucleo emulado, que lo inyecta en el canal 3 del TE7774), y
//   2. eventos de alto nivel para el motor interno de pruebas.
// Todo se comunica con colas sin bloqueo (un productor y un consumidor por cola) y atomicos:
//   interfaz -> panelBytes + uiEvents      MIDI (hilo de audio) -> midiEvents
// Las notas MIDI no van al flujo del panel: en la maquina real entran por el MIDI IN y las
// interpreta el sistema operativo, asi que el nucleo emulado las recibe por su puerto MIDI.
#pragma once

#include "MPC3000HardwareDefinitions.h"

#include <juce_core/juce_core.h>

#include <atomic>

namespace mpc3000
{
struct PanelEvent
{
    enum class Type : uint8_t { PadDown, PadUp, PadPressure, ButtonDown, ButtonUp, Wheel, Slider };
    Type type {};
    uint8_t a = 0;    // pad logico (0-63) o boton
    int16_t b = 0;    // velocidad / presion / delta de la rueda / valor del slider
    uint8_t level = 0; // en modo 16 LEVELS: nivel 0-15 del parametro asignado
};

// Cola sin bloqueo de un productor y un consumidor sobre juce::AbstractFifo.
template <typename T, int Capacity>
class SpscQueue
{
public:
    bool push (const T& v) noexcept
    {
        const auto scope = fifo.write (1);
        if (scope.blockSize1 + scope.blockSize2 == 0)
            return false;
        buffer[(size_t) (scope.blockSize1 ? scope.startIndex1 : scope.startIndex2)] = v;
        return true;
    }
    bool pop (T& v) noexcept
    {
        const auto scope = fifo.read (1);
        if (scope.blockSize1 + scope.blockSize2 == 0)
            return false;
        v = buffer[(size_t) (scope.blockSize1 ? scope.startIndex1 : scope.startIndex2)];
        return true;
    }
    int size() const noexcept { return fifo.getNumReady(); }
    void clear() noexcept { fifo.reset(); }

private:
    juce::AbstractFifo fifo { Capacity };
    std::array<T, (size_t) Capacity> buffer {};
};

class MPC3000PanelController
{
public:
    MPC3000PanelController();

    //==========================================================================
    // Entrada. Hilo de la interfaz (raton/teclado).
    void buttonDown (Button b);
    void buttonUp (Button b);
    // velocity01: 0..1 antes de la curva. pad = 0-15 del banco activo.
    void padDown (int pad, float velocity01);
    void padUp (int pad);
    void padPressure (int pad, float pressure01);
    // Rueda Data Entry: delta en pasos; con SHIFT pulsado se envia de uno en uno (ajuste fino).
    void wheel (int steps);
    // Slider Note Variation, 0-127.
    void slider (int value);

    // Entrada MIDI (hilo de audio). Devuelve true si la nota era de un pad.
    bool midiNoteOn (int note, int velocity);
    bool midiNoteOff (int note);
    void midiPolyPressure (int note, int pressure);
    void midiChannelPressure (int pressure);
    void midiController (int cc, int value);   // CC1 (rueda de modulacion) -> slider

    //==========================================================================
    // Salida para el nucleo emulado: bytes del protocolo IC602 (hilo de audio).
    bool popPanelByte (uint8_t& out) noexcept { return panelBytes.pop (out); }
    int pendingPanelBytes() const noexcept { return panelBytes.size(); }

    // Salida para el motor interno (hilo de audio): primero lo del MIDI, luego lo de la interfaz.
    bool popEvent (PanelEvent& e) noexcept { return midiEvents.pop (e) || uiEvents.pop (e); }

    //==========================================================================
    // Configuracion (cualquier hilo).
    std::atomic<VelocityCurve> velocityCurve { VelocityCurve::Linear };
    std::atomic<SixteenLevelsParam> sixteenLevelsParam { SixteenLevelsParam::Velocity };
    std::atomic<SliderTarget> sliderTarget { SliderTarget::Tune };
    std::atomic<int> sixteenLevelsSourcePad { 0 };   // pad cuyo sonido se reparte en los 16 niveles

    // Modelo local de bancos/modos. Con el nucleo emulado conectado, quien decide es el sistema
    // operativo: el motor lo desactiva y escribe los LEDs con setLeds().
    std::atomic<bool> localModel { true };

    //==========================================================================
    // Estado (lectura sin bloqueo desde la interfaz).
    int currentBank() const noexcept { return bank.load(); }
    bool isFullLevel() const noexcept { return fullLevel.load(); }
    bool isSixteenLevels() const noexcept { return sixteenLevels.load(); }
    bool isShiftHeld() const noexcept { return buttonHeld (Button::Shift); }
    bool buttonHeld (Button b) const noexcept { return (held.load() >> static_cast<int> (b)) & 1u; }
    bool padHeld (int pad) const noexcept { return (padsHeld.load() >> pad) & 1u; }
    int sliderValue() const noexcept { return sliderPos.load(); }

    // LEDs: el motor los escribe, la interfaz los lee.
    void setLeds (uint16_t mask) noexcept { leds.store (mask); }
    void setLed (Led l, bool on) noexcept;
    uint16_t getLeds() const noexcept { return leds.load(); }

    // Curva de velocidad (publica para pruebas).
    static int applyCurve (float v01, VelocityCurve c) noexcept;

    // un mensaje del panel tal cual (teclas que pulsa el propio programa)
    void rawPanel (uint8_t status, uint8_t d1, uint8_t d2) noexcept { sendPanel (status, d1, d2); }

private:
    void sendPanel (uint8_t status, uint8_t d1, uint8_t d2) noexcept;
    void hitPad (int bank, int pad, int velocity, bool fromMidi);
    void releasePad (int bank, int pad, bool fromMidi);
    PanelEvent makePadEvent (PanelEvent::Type t, int bank, int pad, int value) const noexcept;
    void updateLocalLeds() noexcept;

    SpscQueue<uint8_t, 4096> panelBytes;
    SpscQueue<PanelEvent, 1024> uiEvents;
    SpscQueue<PanelEvent, 1024> midiEvents;

    std::atomic<uint64_t> held { 0 };
    std::atomic<uint16_t> padsHeld { 0 };
    std::atomic<int> bank { 0 };
    std::atomic<bool> fullLevel { false }, sixteenLevels { false };
    std::atomic<int> sliderPos { 64 };
    std::atomic<uint16_t> leds { 0 };
    std::atomic<int> lastPad { 0 };
};

} // namespace mpc3000
