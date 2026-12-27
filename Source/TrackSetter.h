// Prepara sola una pista del secuenciador de la MPC60 o la MPC3000 para tocar otra maquina por MIDI: busca la pista que ya manda a ese canal
// o coge la primera libre, le pone el canal y la deja activa. Lo hace con las teclas de la maquina, leyendo su pantalla, como una persona.
#pragma once
#include <juce_core/juce_core.h>
#include <functional>
#include <memory>

namespace xstudio
{
struct SequencerPanel      // las dos maquinas usan los mismos codigos de tecla
{
    std::function<juce::String (int)> text;           // linea 0-7 de la pantalla
    std::function<void (int, bool)> key;              // codigo, pulsada
    std::function<void (int)> wheel;                  // pasos, + o -
    bool mpc3000 = false;
    std::function<bool()> ready;                      // puede estar aun arrancando o cargando sonidos: se espera
};

class TrackSetter final : private juce::Thread
{
public:
    TrackSetter (SequencerPanel p, int midiChannel, std::function<void (juce::String)> tell) : juce::Thread ("Preparar pista"), panel (std::move (p)), channel (midiChannel), report (std::move (tell)) { startThread(); }
    ~TrackSetter() override { stopThread (4000); }
    bool busy() const { return isThreadRunning(); }
    enum { Stop = 0, Play = -1, Record = -2, Overdub = -3, Drums = -4 };      // en vez del canal
private:
    enum { Up = 0x62, Down = 0x6b, Left = 0x6a, Right = 0x6c, Main = 0x6d };
    SequencerPanel panel; int channel; std::function<void (juce::String)> report;

    void press (int k, int times = 1) { for (; times > 0 && ! threadShouldExit(); --times) { panel.key (k, true); wait (35); panel.key (k, false); wait (45); } wait (120); }
    void turn (int n) { for (int i = 0; i < std::abs (n) && ! threadShouldExit(); ++i) { panel.wheel (n > 0 ? 1 : -1); wait (45); } wait (220); }
    juce::String trackLine() const { return panel.text (panel.mpc3000 ? 4 : 3); }
    int track() const { return trackLine().substring (panel.mpc3000 ? 4 : 5).trimStart().getIntValue(); }
    bool unused() const { return trackLine().contains ("(unused)"); }
    int current() const      // canal 1-16 del primer conector; 0 si es otro o esta apagado
    {
        if (! panel.mpc3000) return panel.text (4).substring (5, 7).trim().getIntValue();
        const auto s = panel.text (5).substring (4, 7).trim(); return s.endsWithChar ('A') ? s.getIntValue() : 0;
    }
    int position() const { if (! panel.mpc3000) return current(); const auto s = panel.text (5).substring (4, 7).trim(); return s.getIntValue() > 0 ? s.getIntValue() + 16 * (s.getLastCharacter() - 'A') : 0; }
    // el cursor arriba a la izquierda (numero de secuencia); una fila abajo esta la pista, y otra mas abajo su canal
    void home (int down) { press (Main); press (Up, 5); press (Left, 24); press (Down, down); }
    // el transporte desde fuera: grabar y sobregrabar se piden manteniendo REC / OVER DUB y pulsando PLAY START
    void transport (int what)
    {
        const int hold = what == Record ? 0x74 : what == Overdub ? 0x75 : 0, k = what == Stop ? 0x76 : 0x78;
        if (hold != 0) { panel.key (hold, true); wait (60); } panel.key (k, true); wait (50); panel.key (k, false); if (hold != 0) { wait (60); panel.key (hold, false); }
    }
    void run() override
    {
        for (int i = 0; i < 1200 && panel.ready && ! panel.ready(); ++i) if (wait (50); threadShouldExit()) return;
        if (channel == Drums) { press (Main); home (1); for (int i = 0; i < 6 && track() > 1; ++i) turn (1 - track()); return; }      // de vuelta a la pista 1, la de su bateria
        if (channel <= 0) { transport (channel); return; }
        press (Main); if (! panel.text (0).contains ("Play/Record")) { say ("Vuelve a la pantalla principal (MAIN SCREEN) y prueba otra vez"); return; }
        home (1); for (int i = 0; i < 6 && track() > 1; ++i) turn (1 - track());
        bool found = false;
        for (int t = 1; t < 60 && ! threadShouldExit(); ++t)
        {
            if (unused() ? t > 1 : current() == channel) { found = true; break; }      // la pista 1 queda para la bateria de la maquina
            const int was = track(); panel.wheel (1); for (int i = 0; i < 40 && track() == was; ++i) wait (20); wait (60);
        }
        if (! found) { say ("No encontre una pista libre"); return; }
        const int mine = track(); press (Down); if (unused()) turn (1);
        for (int i = 0; i < 12 && position() != channel && ! threadShouldExit(); ++i) turn (channel - position());
        if (panel.mpc3000 && trackLine().contains ("Type:DRUM")) { home (1); press (Right, 2); turn (-1); }      // si queda en DRUM sonarian ademas los pads de la MPC
        home (1); say (current() == channel && track() == mine && ! (panel.mpc3000 && trackLine().contains ("Type:DRUM")) ? "Pista " + juce::String (mine) + " lista: canal " + juce::String (channel) + ". Graba con REC u OVER DUB y PLAY START" : juce::String ("No pude preparar la pista; hazlo a mano en la pantalla principal"));
    }
    void say (const juce::String& s) { if (report && ! threadShouldExit()) report (s); }
};
}
