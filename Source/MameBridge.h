// MPC3000 Studio - puente con el nucleo emulado (MAME con el driver mpc3000 de este proyecto).
//
// El plugin abre un puerto TCP local, arranca mpc3000(.exe) con MPC3000_BRIDGE=puerto y habla con el
// driver por ese socket (ver overlay/src/mame/akai/mpc3000.cpp). Cada mensaje es
// [tipo][longitud 16 bits LE][datos]:
//   plugin -> MAME  'P' bytes del panel IC602   'M' MIDI IN 1   'Q' salir
//                  'I' entrada de sampleo (L R int16 a 44,1 kHz)   'S' / 'R' guardar / recuperar la maquina entera
//   MAME -> plugin  'T' texto de la pantalla (8 x 40)   'O' MIDI OUT [conector][bytes]   'H' hola   'A' audio 10 canales int16 44,1 kHz   'L' pantalla 240x64x1   'E' LEDs
//
// Hilos: la interfaz llama a start()/stop(); el hilo del puente lee y escribe el socket; el hilo de
// audio llama a pushMidi() y readAudio(). Todo lo compartido va por colas sin bloqueo o atomicos.
#pragma once

#include "MPC3000PanelController.h"

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <vector>

namespace mpc3000
{
class MameBridge final : private juce::Thread
{
public:
    static constexpr int kChannels = 10;           // L, R y salidas 1-8
    static constexpr double kCoreRate = 44100.0;   // DAWCK del DSP: 33,8688 MHz / 768

    struct Settings
    {
        juce::File mameExe;      // mpc3000.exe (o mpc3000 en Linux)
        juce::File mpcSys;       // MPC.SYS del usuario (sistema 3.11)
        juce::File floppy;       // imagen de disquete opcional (.img, .hfe...)
        juce::File scsiDisk;     // disco duro SCSI (ID 0), imagen cruda .hd de MpcDisk
        juce::File dataDir;      // carpeta propia: roms/, nvram/, cfg/
    };

    explicit MameBridge (MPC3000PanelController& controller);
    ~MameBridge() override;

    // Hilo de la interfaz. Devuelve false con un mensaje si no se puede arrancar.
    bool start (const Settings& s, juce::String& message);
    void stop();

    enum class State { Off, Starting, Running, Failed };
    State state() const noexcept { return currentState.load(); }
    juce::String statusText() const;

    // Pantalla (cualquier hilo). Devuelve true si hay una imagen del nucleo.
    bool copyLcd (std::array<uint8_t, kLcdWidth * kLcdHeight / 8>& out) const;
    uint32_t lcdSerial() const noexcept { return lcdCount.load(); }

    // Hilo de audio.
    void pushMidi (const uint8_t* data, int size) noexcept;
    // Saca 'frames' muestras a la frecuencia del host en out[0..9] (canales del nucleo),
    // remuestreando 44,1 kHz -> hostRate y corrigiendo la deriva con el llenado del bufer.
    void readAudio (float* const* out, int frames, double hostRate) noexcept;

    // Entrada de sampleo (hilo de audio): a la frecuencia del host. Se manda al ritmo del reloj de la propia maquina.
    void writeInput (const float* l, const float* r, int frames, double hostRate) noexcept;
    // MIDI OUT del sistema (hilo de audio): bytes del conector A (salida 1). Devuelve false si no hay mas.
    bool popMidiOut (uint8_t& b) noexcept { return midiFromCore.pop (b); }
    // Lo que dice la pantalla, linea 0-7 (40 caracteres)
    juce::String text (int line) const;
    bool copyText (uint8_t* out320) const;      // las 8 lineas de 40, sin reservar memoria
    bool booted() const { return state() == State::Running && text (0).contains ("Play/Record"); }
    // La maquina entera (secuencias, sonidos, ajustes) en un archivo. save espera a que MAME lo escriba (hilo de mensajes).
    bool saveMachine (juce::MemoryBlock& out, int timeoutMs = 4000);
    bool loadMachine (const void* data, size_t size);
    // Sectores para el disco SCSI, con la maquina en marcha (el emulador tiene el archivo abierto para el solo)
    void writeDisk (const std::vector<std::pair<uint32_t, juce::MemoryBlock>>& sectors);
    // Teclas y pads desde el hilo de audio (los pads de un controlador)
    void pushPanel (uint8_t a, uint8_t b, uint8_t c) noexcept { if (state() == State::Running && fromMidi.size() < 1000) { fromMidi.push (a); fromMidi.push (b); fromMidi.push (c); } }

    // Diagnostico (pruebas)
    uint64_t audioFramesReceived() const noexcept { return framesIn.load(); }
    int bufferedFrames() const noexcept { return audioFifo.getNumReady(); }

    // Busca mpc3000(.exe) junto al plugin y en la carpeta de datos.
    static juce::File findMameNear (const juce::File& dataDir);
    static juce::File defaultDataDir();
    // Busca MPC.SYS (sistema 3.11) en los sitios habituales: carpeta de datos, junto al plugin,
    // Documentos, Escritorio, Descargas y Musica (hasta 3 niveles de carpetas).
    static juce::File findMpcSys (const juce::File& dataDir);

private:
    void run() override;
    bool sendFrame (juce::StreamingSocket& s, uint8_t type, const uint8_t* data, int len);
    void handleFrame (uint8_t type, const uint8_t* d, int len);

    MPC3000PanelController& controller;
    std::unique_ptr<juce::StreamingSocket> listener;
    std::unique_ptr<juce::ChildProcess> child;
    std::atomic<State> currentState { State::Off };
    std::atomic<bool> helloSeen { false };
    juce::String failReason;   // solo se escribe antes de cambiar el estado a Failed

    // pantalla
    mutable juce::SpinLock lcdLock;
    std::array<uint8_t, kLcdWidth * kLcdHeight / 8> lcd {};
    std::atomic<uint32_t> lcdCount { 0 };

    // MIDI: hilo de audio -> hilo del puente
    SpscQueue<uint8_t, 8192> midiOut;

    SpscQueue<uint8_t, 8192> midiFromCore;
    SpscQueue<uint8_t, 1024> fromMidi;
    std::vector<juce::MemoryBlock> diskWrites;                  // con commandLock
    juce::CriticalSection textLock, commandLock;
    std::array<char, 320> lcdText {};
    std::vector<std::pair<uint8_t, juce::String>> commands;     // 'S' y 'R' pendientes de mandar
    juce::File stateDir;
    int stateSerial = 0;

    // entrada de sampleo: hilo de audio -> hilo del puente (pares L R)
    juce::AbstractFifo inFifo { 22050 };
    std::vector<int16_t> inData = std::vector<int16_t> (22050 * 2);
    double inFrac = 0;
    float inPrev[2] {};
    bool inUsed = false, inPrimed = false;
    int inQuiet = 0;
    void sendInput (juce::StreamingSocket& s, int frames);

    // audio: hilo del puente -> hilo de audio (muestras intercaladas de 10 canales)
    static constexpr int kFifoFrames = 44100;
    juce::AbstractFifo audioFifo { kFifoFrames };
    std::vector<float> audioData = std::vector<float> ((size_t) kFifoFrames * kChannels);
    std::atomic<uint64_t> framesIn { 0 };

    // estado del remuestreo (solo hilo de audio)
    double readFrac = 0.0;
    std::array<float, kChannels> prevFrame {}, nextFrame {};
    bool primed = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MameBridge)
};

} // namespace mpc3000
