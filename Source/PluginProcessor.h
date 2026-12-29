// MPC3000 Studio - procesador (VST3 / Standalone).
//
// Dos motores:
//  - la MPC3000 real: el emulador (MAME con el driver de este proyecto) corre el sistema 3.11 desde tu
//    MPC.SYS; el panel le manda los bytes del protocolo IC602 y el devuelve audio (10 canales),
//    pantalla y LEDs por el puente (MameBridge);
//  - un motor interno de pruebas (bateria sintetizada, transporte a 96 PPQN, metronomo) para cuando
//    no hay emulador o MPC.SYS.
#pragma once

#include "PadMarks.h"
#include "MPC3000PanelController.h"
#include "MameBridge.h"
#include "StudioBridge.h"
#include "MpcDisk.h"
#include "TrackSetter.h"
#include "PadLoader.h"
#include "MpkMini.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <atomic>

namespace mpc3000
{
// Imagen de 1 bit de la pantalla de 240x64.
struct LcdFrame
{
    std::array<uint8_t, kLcdWidth * kLcdHeight / 8> bits {};
    void clear() noexcept { bits.fill (0); }
    void set (int x, int y, bool on) noexcept
    {
        if (x < 0 || y < 0 || x >= kLcdWidth || y >= kLcdHeight) return;
        const int i = y * kLcdWidth + x;
        if (on) bits[(size_t) (i >> 3)] |= uint8_t (0x80 >> (i & 7));
        else    bits[(size_t) (i >> 3)] &= uint8_t (~(0x80 >> (i & 7)));
    }
    bool get (int x, int y) const noexcept
    {
        const int i = y * kLcdWidth + x;
        return (bits[(size_t) (i >> 3)] >> (7 - (i & 7))) & 1;
    }
    // Texto en la rejilla de 40x8 (celdas de 6x8). invert = video inverso.
    void text (int col, int row, std::string_view s, bool invert = false) noexcept;
};

class MPC3000AudioProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    MPC3000AudioProcessor();
    ~MPC3000AudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MPC3000 Studio"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    MPC3000PanelController controller;
    MameBridge bridge { controller };
    std::atomic<float> masterGain { 0.8f };   // perilla STEREO VOLUME (0-1)

    // Nucleo emulado (hilo de mensajes). Los ajustes se guardan en la carpeta de datos del usuario.
    MameBridge::Settings coreSettings;
    bool coreEnabled = false;
    bool startCore (juce::String& message);
    void stopCore();
    void saveCoreSettings() const;
    // Escribe un programa (WAV/MP3 ya convertidos) en el disco SCSI y reinicia la maquina con el disco.
    juce::String writeProgramToDisk (const MpcProgram& p, bool startup);
    // ---- Proyectos: la maquina entera (secuencias, sonidos, ajustes) en un archivo ----
    juce::String saveProject (const juce::File& f);
    juce::String openProject (const juce::File& f);
    // ---- Los 34 sonidos de la MPC60, como programa MPC60 en el disco SCSI ----
    static juce::File mpc60Folder();
    juce::String addMpc60Kit();
    // ---- Prepara una pista para tocar otra maquina por el canal MIDI dado (1-16) ----
    void prepareTrack (int channel);
    int padBank() const { const auto l = controller.getLeds(); for (int b = 1; b < 4; ++b) if (l & ledBit ((Led) ((int) Led::BankA + b))) return b; return 0; }
    void soundToPad (int pad, const juce::File& f);              // pad 0-63, con la maquina en marcha
    juce::String news() const { const juce::ScopedLock l (newsLock); return lastNews; }
    bool coreRunning() const noexcept { return bridge.state() == MameBridge::State::Running; }

    // ---- Studio Bridge ----
    xstudio::BridgeRecorder recorder;
    bool powered() const noexcept { return poweredOn.load(); }
    void setPowered (bool on);
    std::atomic<bool> poweredOn { true };
    bool wasCoreOnBeforeOff = true;

    // La interfaz pide la pantalla con esto (hilo de mensajes). Solo lee atomicos.
    void renderScreen (LcdFrame& frame) const;

    // Fase del metronomo 0..1 dentro de la negra, -1 si esta parado (para el parpadeo).
    float beatPhase() const noexcept { return playing.load() ? beatPhaseValue.load() : -1.0f; }

    // Ultimo golpe de pad (raton, teclado o MIDI) para el destello en la interfaz.
    uint32_t hitSerial() const noexcept { return hits.load(); }
    xstudio::PadMarks marks;                 // que pad toca cada tecla o pad del controlador
    int lastHitPad() const noexcept { return lastPad.load(); }
    int lastHitVelocity() const noexcept { return lastVel.load(); }

private:
    struct Voice
    {
        bool active = false;
        int pad = 0;
        float amp = 0, decay = 0.999f, phase = 0, freq = 100, freqEnd = 50, sweep = 0.999f;
        float noiseMix = 0, toneMix = 1, hp = 0, lastNoise = 0, pan = 0.5f;
        uint32_t seed = 22222;
    };

    void handleEvent (const PanelEvent& e);
    void startVoice (int pad, int velocity, int level);
    void renderVoices (float* l, float* r, int n);
    void advanceTransport (int n);
    void moveCursor (int delta);
    void editField (int delta);
    void tapTempo();

    void loadCoreSettings();
    void timerCallback() override;
    void firstMpc60Kit();
    void putMachine (const juce::MemoryBlock&);
    bool mpc60Program (MpcProgram&, juce::String&) const;
    juce::MemoryBlock waiting, cached;         // proyecto por abrir en cuanto arranque; ultimo estado guardado
    juce::AudioBuffer<float> inBuf;
    std::array<uint8_t, kLcdWidth * kLcdHeight / 8> lcdNow {}, lcdSent {}; int lcdWanted = 0, lcdClock = 0; bool lcdFresh = false; uint16_t lcdLeds = 0; void packLcd (juce::MidiBuffer&);
    std::unique_ptr<xstudio::TrackSetter> setter;
    std::atomic<int> askedTrack { 0 }; std::atomic<bool> drumTrack { true }; std::atomic<int> trackChannel { 0 }; std::atomic<bool> hostIsStudio { false }; int toldChannel = -1, toldAt = 0; xstudio::MpkInbox mpk; void knob (int k, float v); void button (int b); void tapKey (Button b, int after = 0); void chooseBank (int b); std::array<uint8_t, 128> padOf {}; std::unique_ptr<PadLoader> padLoader;
    juce::CriticalSection newsLock; juce::String lastNews; bool mpc60Done = false;
    uint8_t outMsg[3] {}; int outLen = 0; bool outSysex = false;      // MIDI OUT a medio llegar
    void takeMidiOut (juce::MidiBuffer&, int samples);
    std::vector<std::vector<float>> coreBuf;   // 10 canales del nucleo, a la frecuencia del host
    std::vector<float*> corePtrs;

    std::array<Voice, 24> voices;
    double sr = 44100.0;
    uint64_t sampleClock = 0;

    // Estado del motor (escribe el hilo de audio, lee la interfaz)
    std::atomic<int> tempo10 { 900 };        // tempo x 10 (90.0 BPM)
    std::atomic<int> swing { 50 };           // 50-75 %
    std::atomic<int> timingCorrect { 3 };    // indice en kTcNames
    std::atomic<bool> countIn { true };
    std::atomic<bool> playing { false }, recording { false }, overdubbing { false };
    std::atomic<int64_t> tickPos { 0 };      // posicion en pulsos de 96 PPQN
    std::atomic<float> beatPhaseValue { 0 };
    std::atomic<int> lastPad { 0 }, lastVel { 0 };
    std::atomic<int> cursorField { 0 };
    std::atomic<int> sliderNow { 64 };
    std::atomic<uint32_t> hits { 0 };

    double tickFrac = 0;
    int64_t lastTapSample = -1;
    float clickAmp = 0, clickPhase = 0, clickFreq = 1000;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MPC3000AudioProcessor)
    JUCE_DECLARE_WEAK_REFERENCEABLE (MPC3000AudioProcessor)
};

} // namespace mpc3000
