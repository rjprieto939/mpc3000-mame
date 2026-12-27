// Lo que manda un Akai MPK mini (mk2, mk3, Plus) con su programa de fabrica, para que todas las maquinas lo entiendan igual:
// pads A y B (canal 10, notas 36-51; en modo CC, CC 16-31; en PROG CHANGE, programas 0-15), perillas K1-K8 (CC 70-77), joystick, pedal y transporte (CC 115-119 o MMC).
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>
#include <array>
#include <atomic>
#include <functional>

namespace xstudio
{
struct MpkMini
{
    enum Button { Rewind = 0, Forward, Stop, Play, Record };
    static int knob (const juce::MidiMessage& m) { return m.isController() && m.getControllerNumber() >= 70 && m.getControllerNumber() <= 77 ? m.getControllerNumber() - 70 : -1; }
    static int transport (const juce::MidiMessage& m)
    {
        if (m.isController() && m.getControllerNumber() >= 115 && m.getControllerNumber() <= 119) return m.getControllerNumber() - 115;
        if (m.isSysEx() && m.getSysExDataSize() >= 4) { const auto* d = m.getSysExData(); if (d[0] == 0x7f && d[2] == 6) switch (d[3]) { case 1: case 9: return Stop; case 2: case 3: return Play; case 4: return Forward; case 5: return Rewind; case 6: return Record; default: break; } }
        return -1;
    }
    static bool pressed (const juce::MidiMessage& m) { return ! m.isController() || m.getControllerValue() > 0; }
    // los pads en modo CC, como notas
    static bool padAsCc (const juce::MidiMessage& m, juce::MidiMessage& note)
    {
        if (! m.isController() || m.getChannel() != 10 || m.getControllerNumber() < 16 || m.getControllerNumber() > 31) return false; const int n = 36 + m.getControllerNumber() - 16, v = m.getControllerValue();
        note = v > 0 ? juce::MidiMessage::noteOn (10, n, (juce::uint8) v) : juce::MidiMessage::noteOff (10, n); note.setTimeStamp (m.getTimeStamp()); return true;
    }
    static const char* const* names() { static const char* const n[5] = { "<<", ">>", "STOP", "PLAY", "REC" }; return n; }
};
// Del hilo MIDI o de audio al de mensajes: perillas (solo la ultima posicion), botones y programas. nudge() convierte el giro en pasos, para lo que en la maquina es una rueda o unas flechas
class MpkInbox final : private juce::AsyncUpdater
{
public:
    std::function<void (int, float)> onKnob; std::function<void (int)> onTransport, onProgram;
    MpkInbox() { for (auto& k : knobs) k = -1; for (auto& b : buttons) b = 0; for (auto& l : last) l = -1; } ~MpkInbox() override { cancelPendingUpdate(); }
    // devuelve si el mensaje era para aqui
    bool take (const juce::MidiMessage& m, bool wantKnobs, bool wantPrograms)
    {
        if (const int t = MpkMini::transport (m); t >= 0) { if (MpkMini::pressed (m)) { ++buttons[(size_t) t]; triggerAsyncUpdate(); } return true; }
        if (const int k = MpkMini::knob (m); k >= 0 && wantKnobs) { knobs[(size_t) k] = m.getControllerValue(); triggerAsyncUpdate(); return true; }
        if (m.isProgramChange() && wantPrograms) { program = m.getProgramChangeNumber(); triggerAsyncUpdate(); return true; } return false;
    }
    int nudge (int k, float v, int range = 32) { const int now = juce::roundToInt (v * (float) range), was = last[(size_t) k]; last[(size_t) k] = now; return was < 0 ? 0 : now - was; }
    void flush() { handleUpdateNowIfNeeded(); }
private:
    std::array<std::atomic<int>, 8> knobs; std::array<std::atomic<int>, 5> buttons; std::array<int, 8> last; std::atomic<int> program { -1 };
    void handleAsyncUpdate() override
    {
        for (int i = 0; i < 8; ++i) if (const int v = knobs[(size_t) i].exchange (-1); v >= 0 && onKnob) onKnob (i, (float) v / 127.0f);
        for (int i = 0; i < 5; ++i) for (int n = juce::jmin (3, buttons[(size_t) i].exchange (0)); n > 0; --n) if (onTransport) onTransport (i); if (const int p = program.exchange (-1); p >= 0 && onProgram) onProgram (p);
    }
};
}
