// Pone un sonido en un pad con la MPC3000 en marcha, sin apagarla ni perder la secuencia: escribe el .SND en el disco SCSI de la maquina (lo hace el emulador,
// que tiene el disco abierto) y pulsa sus teclas como una persona: DISK, LOAD, y PROGRAM/SOUNDS para asignarlo al pad. Lee la pantalla en cada paso.
#pragma once
#include "MpcDisk.h"
#include <juce_core/juce_core.h>

namespace mpc3000
{
struct PadLoaderMachine
{
    std::function<juce::String (int)> text; std::function<void (int, bool)> key; std::function<void (int)> wheel; std::function<void (int, int)> pad;      // pad del banco actual y fuerza (0 = soltar)
    std::function<int()> bank; std::function<bool()> ready; std::function<void (const std::vector<std::pair<uint32_t, juce::MemoryBlock>>&)> writeDisk; juce::File disk;
};
class PadLoader final : private juce::Thread
{
public:
    PadLoader (PadLoaderMachine m, int padNumber, MpcSound s, std::function<void (juce::String)> t) : Thread ("Sonido al pad"), box (std::move (m)), target (padNumber), sound (std::move (s)), tell (std::move (t)) { startThread(); }
    ~PadLoader() override { stopThread (5000); }
    bool busy() const { return isThreadRunning(); }
private:
    enum { Disk = 0x4e, Sounds = 0x51, K7 = 0x43, K0 = 0x5e, K1 = 0x54, F1 = 0x46, Up = 0x62, Down = 0x6b, Left = 0x6a, Main = 0x6d, PadBank = 0x5c };
    PadLoaderMachine box; int target; MpcSound sound; juce::String used; std::function<void (juce::String)> tell;
    void press (int k, int settle = 110) { if (threadShouldExit()) return; box.key (k, true); wait (40); box.key (k, false); wait (settle); }
    bool until (int line, const char* s, int ms = 2500) { for (int t = 0; t < ms && ! threadShouldExit(); t += 20) { if (box.text (line).contains (s)) return true; wait (20); } return false; }
    bool turn (int n, int line) { const auto was = box.text (line); box.wheel (n); for (int t = 0; t < 260 && ! threadShouldExit(); t += 10) { wait (10); if (box.text (line) != was) { wait (15); return true; } } return false; }
    bool choose (const char* part)      // el disco: la particion
    {
        press (Disk); if (! until (7, "Select option")) return false; press (K0); if (! until (0, "Select Disk")) return false; for (int i = 0; i < 12 && ! box.text (4).contains (part); ++i) turn (1, 4); for (int i = 0; i < 24 && ! box.text (4).contains (part); ++i) turn (-1, 4);
        if (! box.text (4).contains (part)) return false; press (F1, 200); press (Disk); if (! until (7, "Select option")) return false; press (K7); return until (0, "Load/Erase", 6000) && (wait (150), true);
    }
    juce::String current() const { return box.text (3).fromFirstOccurrenceOf ("Sound:", false, false).substring (0, 17).trim(); }
    // al abrir la pantalla el cursor esta en el programa: abajo la nota, abajo el modo, a la izquierda el sonido. Se comprueba con un paso de la rueda, que se deshace
    bool soundField()
    {
        for (int k : { Up, Up, Up, Up, Down, Down, Left }) press (k, 110);
        const auto program = box.text (1), note = box.text (2), line = box.text (3); int step = 1; box.wheel (1); wait (250); if (box.text (3) == line && box.text (2) == note) { step = -1; box.wheel (-1); wait (250); }
        const bool here = box.text (1) == program && box.text (2) == note && box.text (3).substring (0, 24) != line.substring (0, 24); box.wheel (-step); wait (250); return here;
    }
    void run() override
    {
        for (int i = 0; i < 1200 && ! box.ready(); ++i) if (wait (50); threadShouldExit()) return;
        juce::StringArray taken; auto loaded = [this] { return "El sonido esta cargado en la MPC como " + (used.isEmpty() ? sound.name : used) + ", pero no pude asignarlo: hazlo en PROGRAM/SOUNDS, 1"; }; const juce::String pad = juce::String::charToString (juce::juce_wchar ('A' + target / 16)) + juce::String (target % 16 + 1).paddedLeft ('0', 2);
        for (int go = 0; go < 4 && ! threadShouldExit(); ++go)
        {
            tell ("Poniendo " + sound.name + " en el pad " + pad + "..."); MpcDisk d; juce::String msg; if (! d.open (box.disk, msg)) { tell (msg); return; }
            const auto before = d.bytes(); const auto name = d.addSound (sound, taken, msg); used = name; if (name.isEmpty()) { tell (msg); return; } box.writeDisk (MpcDisk::changes (before, d.bytes())); wait (250);
            // el sistema guarda en memoria el indice del ultimo disco que miro: al pasar por otra particion, lo vuelve a leer
            if (! choose ("PART B") || ! choose ("PART A")) { fail(); return; }
            int stuck = 0; while (! box.text (1).contains (name + ".SND") && ! threadShouldExit() && stuck < 3) stuck = turn (1, 1) ? 0 : stuck + 1;
            if (! box.text (1).contains (name + ".SND")) { fail(); return; } press (F1, 200); for (int t = 0; t < 6000 && ! box.text (0).contains ("Load/Erase") && ! box.text (0).contains ("Attention"); t += 20) wait (20); wait (150);
            if (box.text (0).contains ("Attention")) { const bool same = box.text (3).contains ("name already") || box.text (2).contains ("name already"); const auto why = box.text (1).trim(); press (F1); if (same) { taken.add (name); continue; } press (Main); tell ("La MPC no pudo cargarlo: " + why); return; }
            press (Sounds); if (! until (7, "Select option")) { fail(); return; } press (K1); if (! until (0, "Select Program")) { fail(); return; }
            for (int i = 0; i < 4 && box.bank() != target / 16; ++i) press (PadBank, 160); box.pad (target % 16, 12); wait (60); box.pad (target % 16, 0); if (! until (2, ("/" + pad).toRawUTF8())) { fail(); return; }
            if (! soundField()) { press (Main); tell (loaded()); return; } stuck = 0;
            for (int i = 0; i < 260 && current() != name && ! threadShouldExit(); ++i) { const auto c = current(); if (turn (c == "OFF" || c.compare (name) < 0 ? 1 : -1, 3)) stuck = 0; else if (++stuck > 4) break; }
            const bool ok = current() == name; press (Main); tell (ok ? name + " esta en el pad " + pad : loaded()); return;
        }
    }
    void fail() { const auto s = box.text (0).retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz /!"); press (Main); tell ("No pude: la MPC esta en otra pantalla (" + s.trim() + "). Pulsa MAIN SCREEN y prueba otra vez"); }
};
}
