// Marca en el panel que pad toca cada tecla o pad del controlador: se enciende al tocarlo y se queda con el numero de su nota.
#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>

namespace xstudio
{
class PadMarks
{
public:
    PadMarks() { for (auto& n : notes) n = -1; for (auto& t : times) t = 0; for (auto& h : held) h = false; for (auto& s : spot) s = -1; }
    /** Desde el hilo de audio. bank 0-3, pad 0-15 (en el orden del panel). */
    void on (int bank, int pad, int note) { const int i = at (bank, pad); notes[(size_t) i] = note; times[(size_t) i] = juce::Time::getMillisecondCounter(); held[(size_t) i] = true; spot[(size_t) (note & 127)] = i; }
    void off (int note) { if (const int i = spot[(size_t) (note & 127)].exchange (-1); i >= 0) held[(size_t) i] = false; }
    bool lit (int bank, int pad) const { const auto i = (size_t) at (bank, pad); return held[i].load() || (notes[i].load() >= 0 && juce::Time::getMillisecondCounter() - times[i].load() < 220); }
    /** Nota del controlador que toco este pad la ultima vez; vacio si ninguna. */
    juce::String tag (int bank, int pad) const { const int n = notes[(size_t) at (bank, pad)].load(); return n < 0 ? juce::String() : juce::String (n); }
private:
    static int at (int bank, int pad) { return (bank & 3) * 16 + (pad & 15); }
    std::array<std::atomic<int>, 64> notes; std::array<std::atomic<uint32_t>, 64> times; std::array<std::atomic<bool>, 64> held; std::array<std::atomic<int>, 128> spot;
};
}
