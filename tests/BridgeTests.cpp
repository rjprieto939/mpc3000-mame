// Prueba del puente con el nucleo: arranca el emulador real y lo maneja como lo haria el plugin.
// Necesita MPC3000_MAME (ruta a mpc3000 / mpc3000.exe) y MPC3000_SYS (ruta a MPC.SYS); sin ellas se salta.
#include "MameBridge.h"

#include <cstdio>

using namespace mpc3000;

static int failures = 0;
#define CHECK(c) do { if (! (c)) { std::printf ("FALLO: %s (linea %d)\n", #c, __LINE__); ++failures; } } while (0)

int main()
{
    const auto mame = juce::SystemStats::getEnvironmentVariable ("MPC3000_MAME", {});
    const auto sys = juce::SystemStats::getEnvironmentVariable ("MPC3000_SYS", {});
    if (mame.isEmpty() || sys.isEmpty())
    {
        std::printf ("Sin MPC3000_MAME / MPC3000_SYS: prueba del puente omitida\n");
        return 0;
    }

    MPC3000PanelController controller;
    MameBridge bridge (controller);
    MameBridge::Settings s;
    s.mameExe = juce::File (mame);
    s.mpcSys = juce::File (sys);
    s.dataDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("mpc3000-bridge-test");
    juce::String msg;
    CHECK (bridge.start (s, msg));
    std::printf ("%s\n", msg.toRawUTF8());

    // "hilo de audio" simulado: bloques de 512 a 48 kHz
    std::vector<std::vector<float>> chans (MameBridge::kChannels, std::vector<float> (512));
    std::vector<float*> ptrs;
    for (auto& c : chans) ptrs.push_back (c.data());
    float peak = 0;
    double blocksOut = 0;
    auto pump = [&] (double seconds)
    {
        const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
        while (juce::Time::getMillisecondCounterHiRes() < end)
        {
            bridge.readAudio (ptrs.data(), 512, 48000.0);
            for (int i = 0; i < 512; ++i) peak = std::max (peak, std::abs (chans[0][(size_t) i]));
            blocksOut += 1;
            juce::Thread::sleep (10);   // ~512/48000 = 10,7 ms
        }
    };

    pump (8);   // arranque rapido: sin SCSI se cancela la busqueda y el arranque va a toda velocidad
    std::printf ("estado: %s ; audio recibido %llu frames ; pantallas %u\n", bridge.statusText().toRawUTF8(),
                 (unsigned long long) bridge.audioFramesReceived(), bridge.lcdSerial());
    CHECK (bridge.state() == MameBridge::State::Running);
    CHECK (bridge.lcdSerial() > 0);
    CHECK (bridge.audioFramesReceived() > 44100 * 4);
    CHECK (! controller.localModel.load());

    // REC + PLAY desde el panel (como con el raton)
    controller.buttonDown (Button::Rec);
    juce::Thread::sleep (100);   // como una persona: REC primero y luego PLAY
    controller.buttonDown (Button::Play);
    juce::Thread::sleep (150);
    controller.buttonUp (Button::Play);
    controller.buttonUp (Button::Rec);
    pump (4);
    const auto ledsRec = controller.getLeds();
    std::printf ("LEDs grabando: %04x ; pico de audio %.4f\n", ledsRec, peak);
    CHECK ((ledsRec & ledBit (Led::Play)) && (ledsRec & (ledBit (Led::Rec) | ledBit (Led::Overdub))));   // el LED de REC parpadea
    CHECK (peak > 0.01f);   // el metronomo del sistema suena

    controller.buttonDown (Button::Stop);
    juce::Thread::sleep (150);
    controller.buttonUp (Button::Stop);
    pump (2);
    CHECK (! (controller.getLeds() & ledBit (Led::Play)));

    // PAD BANK: el banco lo cambia el sistema
    const auto before = controller.getLeds();
    controller.buttonDown (Button::PadBank);
    juce::Thread::sleep (150);
    controller.buttonUp (Button::PadBank);
    pump (1.5);
    const auto after = controller.getLeds();
    std::printf ("LEDs banco: %04x -> %04x\n", before, after);
    CHECK ((before & ledBit (Led::BankA)) && (after & ledBit (Led::BankB)));

    // MIDI desde el host
    const uint8_t on[3] = { 0x90, 37, 100 }, off[3] = { 0x80, 37, 0 };
    bridge.pushMidi (on, 3);
    pump (0.2);
    bridge.pushMidi (off, 3);
    pump (0.5);

    // texto de la pantalla en ASCII (para ver que es la del sistema)
    std::array<uint8_t, kLcdWidth * kLcdHeight / 8> lcd {};
    if (bridge.copyLcd (lcd))
        for (int y = 0; y < 16; y += 2)
        {
            std::string line;
            for (int x = 0; x < 240; x += 2)
                line += ((lcd[(size_t) ((y * 240 + x) >> 3)] >> (7 - (x & 7))) & 1) ? '#' : ' ';
            std::printf ("|%s|\n", line.c_str());
        }

    bridge.stop();
    CHECK (bridge.state() == MameBridge::State::Off);
    std::printf (failures ? "%d fallos\n" : "Todas las pruebas del puente pasan\n", failures);
    return failures ? 1 : 0;
}
