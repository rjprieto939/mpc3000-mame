// Studio Bridge: barra de estudio comun para las maquinas de XStudio (XS-12 Turbo, XS-81, MPC3000 Studio),
// como la del XS-10: boton de encendido, carpeta de ROM, grabar la salida en WAV, grabar en MIDI lo que toca
// la maquina, proyectos y controladores. BridgedEditor pone la barra encima del panel de cada maquina.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace xstudio
{
//==============================================================================
// Grabadora: el hilo de audio escribe (sin bloquear) y un hilo aparte guarda el WAV.
// Las notas MIDI salen de los disparos de las voces de la maquina (lo que suena, incluido el secuenciador).
class BridgeRecorder
{
public:
    BridgeRecorder() { thread.startThread(); }
    ~BridgeRecorder() { stopWav(); thread.stopThread (2000); }

    void prepare (double sampleRate) { rate = sampleRate > 0 ? sampleRate : 44100.0; }

    // ---- hilo de audio ----
    void process (const juce::AudioBuffer<float>& buffer)
    {
        const int n = buffer.getNumSamples();
        if (wavOn.load())
        {
            const juce::ScopedTryLock l (writerLock);
            if (l.isLocked() && writer != nullptr && buffer.getNumChannels() >= 1)
            {
                const float* ch[2] = { buffer.getReadPointer (0), buffer.getReadPointer (buffer.getNumChannels() > 1 ? 1 : 0) };
                writer->write (ch, n);
            }
        }
        clock += n;
    }
    void note (int noteNumber, int velocity, int sampleOffset)
    {
        if (! midiOn.load()) return;
        const auto scope = fifo.write (1);
        if (scope.blockSize1 > 0) events[(size_t) scope.startIndex1] = { clock + sampleOffset, (uint8_t) noteNumber, (uint8_t) velocity };
    }

    // ---- hilo de mensajes ----
    bool startWav (const juce::File& f, juce::String& msg)
    {
        stopWav();
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out (f.createOutputStream());
        if (out == nullptr) { msg = "No pude crear " + f.getFullPathName(); return false; }
        juce::WavAudioFormat wav;
        auto* w = wav.createWriterFor (out.get(), rate, 2, 24, {}, 0);
        if (w == nullptr) { msg = "No pude escribir el WAV"; return false; }
        out.release();
        {
            const juce::ScopedLock l (writerLock);
            writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (w, thread, 1 << 17);
        }
        wavFile = f;
        wavOn = true;
        msg = "Grabando la salida en " + f.getFileName() + "  (pulsa otra vez para parar)";
        return true;
    }
    void stopWav()
    {
        wavOn = false;
        const juce::ScopedLock l (writerLock);
        writer.reset();
    }
    bool wavActive() const { return wavOn.load(); }
    juce::File lastWav() const { return wavFile; }

    void startMidi()
    {
        drain();
        seq.clear();
        midiStart = clock.load();
        midiOn = true;
    }
    bool stopMidi (const juce::File& f, juce::String& msg)
    {
        midiOn = false;
        drain();
        if (seq.getNumEvents() == 0) { msg = "No sono nada mientras grababa: no hay MIDI que guardar"; return false; }
        juce::MidiMessageSequence track;
        auto meta = juce::MidiMessage::tempoMetaEvent (500000);   // 120 BPM: 1 segundo = 1920 ticks
        meta.setTimeStamp (0);
        track.addEvent (meta);
        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            auto m = seq.getEventPointer (i)->message;
            m.setTimeStamp (m.getTimeStamp() * 1920.0);
            track.addEvent (m);
        }
        track.updateMatchedPairs();
        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (960);
        mf.addTrack (track);
        f.deleteFile();
        juce::FileOutputStream out (f);
        if (! out.openedOk() || ! mf.writeTo (out)) { msg = "No pude guardar " + f.getFullPathName(); return false; }
        msg = juce::String (seq.getNumEvents() / 2) + " notas guardadas en " + f.getFileName();
        return true;
    }
    bool midiActive() const { return midiOn.load(); }
    int midiNotes() const { return seq.getNumEvents() / 2; }

    // pasa las notas del hilo de audio a la secuencia (lo llama la barra con su temporizador)
    void drain()
    {
        const auto scope = fifo.read (fifo.getNumReady());
        auto take = [this] (const Ev& e)
        {
            const double sec = (double) (e.pos - midiStart) / rate;
            if (sec < 0) return;
            seq.addEvent (juce::MidiMessage::noteOn (10, e.note, (juce::uint8) juce::jlimit (1, 127, (int) e.vel)).withTimeStamp (sec));
            seq.addEvent (juce::MidiMessage::noteOff (10, e.note).withTimeStamp (sec + 0.1));
        };
        for (int i = 0; i < scope.blockSize1; ++i) take (events[(size_t) (scope.startIndex1 + i)]);
        for (int i = 0; i < scope.blockSize2; ++i) take (events[(size_t) (scope.startIndex2 + i)]);
    }

private:
    struct Ev { juce::int64 pos = 0; uint8_t note = 0, vel = 0; };
    double rate = 44100.0;
    std::atomic<juce::int64> clock { 0 };
    juce::int64 midiStart = 0;
    std::atomic<bool> wavOn { false }, midiOn { false };
    juce::TimeSliceThread thread { "XStudio WAV" };
    juce::CriticalSection writerLock;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
    juce::File wavFile;
    juce::AbstractFifo fifo { 4096 };
    std::array<Ev, 4096> events {};
    juce::MidiMessageSequence seq;
};

//==============================================================================
// Boton de encendido redondo con piloto (verde = encendida, rojo = apagada)
class PowerButton final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<bool()> isOn;
    std::function<void()> onClick;
    void paint (juce::Graphics& g) override
    {
        const bool on = isOn && isOn();
        auto r = getLocalBounds().toFloat();
        auto knob = r.withSizeKeepingCentre (r.getHeight() - 6, r.getHeight() - 6).withX (4);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (knob.translated (0, 1.5f));
        juce::ColourGradient grad (juce::Colour (0xff4a4d52), knob.getX(), knob.getY(), juce::Colour (0xff1b1c1f), knob.getX(), knob.getBottom(), false);
        g.setGradientFill (grad);
        g.fillEllipse (knob);
        const auto led = on ? juce::Colour (0xff35f06a) : juce::Colour (0xffff3a2c);
        g.setColour (led.withAlpha (down ? 0.5f : 0.9f));
        g.drawEllipse (knob.reduced (2.0f), 2.2f);
        // simbolo de encendido
        auto c = knob.getCentre();
        const float rr = knob.getWidth() * 0.23f;
        juce::Path p;
        p.addCentredArc (c.x, c.y, rr, rr, 0.0f, juce::MathConstants<float>::pi * 0.22f, juce::MathConstants<float>::pi * 1.78f, true);
        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.drawLine (c.x, c.y - rr * 1.25f, c.x, c.y - rr * 0.2f, 2.0f);
        g.setColour (on ? juce::Colour (0xff8dffb0) : juce::Colour (0xffff8a80));
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (on ? "ENCENDIDA" : "APAGADA", r.withTrimmedLeft (knob.getRight() + 6), juce::Justification::centredLeft, false);
    }
    void mouseDown (const juce::MouseEvent&) override { down = true; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override { down = false; repaint(); if (contains (e.getPosition()) && onClick) onClick(); }
private:
    bool down = false;
};

//==============================================================================
class StudioBridgeBar final : public juce::Component, private juce::Timer
{
public:
    static constexpr int kHeight = 62;
    struct Item
    {
        juce::String label, tip;
        std::function<void (juce::Component& button)> click;
        std::function<bool()> lit;   // encendido en rojo (grabando, etc.)
    };

    StudioBridgeBar (const juce::String& machineName, juce::Colour accentColour)
        : machine (machineName), accent (accentColour)
    {
        addAndMakeVisible (power);
        power.setTooltip ("Enciende o apaga la maquina (al apagar se guarda su memoria)");
        power.isOn = [this] { return isOn ? isOn() : true; };
        power.onClick = [this] { if (setOn) setOn (! (isOn ? isOn() : true)); refresh(); };
        status.setColour (juce::Label::textColourId, juce::Colour (0xffc9ccd2));
        status.setFont (juce::FontOptions (12.5f));
        status.setMinimumHorizontalScale (0.6f);
        addAndMakeVisible (status);
        startTimerHz (8);
    }

    std::function<bool()> isOn;
    std::function<void (bool)> setOn;
    std::function<juce::String()> statusText;
    BridgeRecorder* recorder = nullptr;      // si lo hay, la barra va pasando sus notas
    std::function<void()> afterClick;        // p. ej. devolver el teclado al panel

    void add (Item it)
    {
        auto b = std::make_unique<juce::TextButton> (it.label);
        b->setTooltip (it.tip);
        b->setWantsKeyboardFocus (false);
        b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff34373c));
        b->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe6e7ea));
        auto* raw = b.get();
        const auto click = it.click;
        b->onClick = [this, raw, click] { if (click) click (*raw); refresh(); if (afterClick) afterClick(); };
        addAndMakeVisible (*b);
        buttons.push_back ({ std::move (b), it.lit });
        resized();
    }
    void say (const juce::String& s) { message = s; messageUntil = juce::Time::getMillisecondCounter() + 8000; refresh(); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        juce::ColourGradient bg (juce::Colour (0xff25272b), 0, 0, juce::Colour (0xff131416), 0, r.getHeight(), false);
        g.setGradientFill (bg);
        g.fillRect (r);
        g.setColour (accent);
        g.fillRect (r.removeFromBottom (2.0f));
        g.setColour (juce::Colour (0xff8b8f97));
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText ("STUDIO BRIDGE", 12, 7, 150, 14, juce::Justification::centredLeft);
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (19.0f, juce::Font::bold));
        g.drawText (machine, 12, 22, 150, 26, juce::Justification::centredLeft);
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.drawVerticalLine (kTitleW + kPowerW + 8, 8.0f, (float) getHeight() - 10.0f);
    }

    void resized() override
    {
        power.setBounds (kTitleW, 10, kPowerW, 40);
        const int x0 = kTitleW + kPowerW + 16, avail = juce::jmax (50, getWidth() - x0 - 8);
        // anchos segun el texto; si no caben, se encogen por igual
        std::vector<int> ws;
        int total = 0;
        for (auto& b : buttons)
        {
            const int w = juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (14.0f)), b.button->getButtonText()) + 22;
            ws.push_back (w);
            total += w + 4;
        }
        const float k = total > avail ? (float) avail / (float) total : 1.0f;
        int x = x0;
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const int w = (int) (ws[i] * k);
            buttons[i].button->setBounds (x, 8, w, 26);
            x += w + (int) (4 * k);
        }
        status.setBounds (x0, 37, avail, 20);
    }

    void refresh()
    {
        for (auto& b : buttons)
        {
            const bool on = b.lit && b.lit();
            b.button->setColour (juce::TextButton::buttonColourId, on ? juce::Colour (0xffb3261e) : juce::Colour (0xff34373c));
        }
        juce::String s;
        if (messageUntil != 0 && juce::Time::getMillisecondCounter() < messageUntil) s = message;
        else if (statusText) s = statusText();
        if (recorder != nullptr)
        {
            if (recorder->wavActive()) s = "REC WAV  -  " + s;
            if (recorder->midiActive()) s = "REC MIDI (" + juce::String (recorder->midiNotes()) + " notas)  -  " + s;
        }
        status.setText (s, juce::dontSendNotification);
        power.repaint();
    }

private:
    static constexpr int kTitleW = 160, kPowerW = 118;
    void timerCallback() override { if (recorder != nullptr) recorder->drain(); refresh(); }
    juce::String machine;
    juce::Colour accent;
    PowerButton power;
    juce::Label status;
    struct Btn { std::unique_ptr<juce::TextButton> button; std::function<bool()> lit; };
    std::vector<Btn> buttons;
    juce::String message;
    juce::uint32 messageUntil = 0;
};

//==============================================================================
// Editor = barra Studio Bridge arriba + el panel de la maquina debajo (con su proporcion).
class BridgedEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    BridgedEditor (juce::AudioProcessor& p, juce::AudioProcessorEditor* panel, float panelAspect,
                   const juce::String& machineName, juce::Colour accentColour)
        : juce::AudioProcessorEditor (p), inner (panel), aspect (panelAspect), bar (machineName, accentColour)
    {
        inner->setResizable (false, false);
        addAndMakeVisible (*inner);
        addAndMakeVisible (bar);
        bar.afterClick = [this] { inner->grabKeyboardFocus(); };
        // mismo alto total que tenia el panel solo
        const int h = juce::jmax (300, inner->getHeight());
        const int w = (int) std::lround ((h - StudioBridgeBar::kHeight) * aspect);
        setResizable (true, true);
        setResizeLimits (640, 420, 4000, 3000);
        setSize (juce::jmax (w, 900), h);
        // pruebas: BRIDGE_SNAPSHOT=archivo.png:segundos guarda una captura de todo (barra + panel)
        if (juce::SystemStats::getEnvironmentVariable ("BRIDGE_SNAPSHOT", {}).isNotEmpty()) startTimer (250);
    }
    void timerCallback() override
    {
        const auto snap = juce::SystemStats::getEnvironmentVariable ("BRIDGE_SNAPSHOT", {});
        if ((double) (++snapTicks) * 0.25 < snap.fromLastOccurrenceOf (":", false, false).getDoubleValue()) return;
        stopTimer();
        juce::FileOutputStream out (juce::File (snap.upToLastOccurrenceOf (":", false, false)));
        if (out.openedOk()) { out.setPosition (0); out.truncate(); juce::PNGImageFormat().writeImageToStream (createComponentSnapshot (getLocalBounds()), out); }
    }
    int snapTicks = 0;
    ~BridgedEditor() override { inner = nullptr; }

    StudioBridgeBar& getBar() { return bar; }
    juce::AudioProcessorEditor* getPanel() const { return inner.get(); }

    // alto total para un ancho de panel dado (para las salas de XStudio)
    static int heightFor (int panelWidth, float aspect) { return (int) std::lround (panelWidth / aspect) + StudioBridgeBar::kHeight; }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff101113)); }
    void resized() override
    {
        bar.setBounds (0, 0, getWidth(), StudioBridgeBar::kHeight);
        auto rest = getLocalBounds().withTrimmedTop (StudioBridgeBar::kHeight);
        int w = rest.getWidth(), h = (int) std::lround (w / aspect);
        if (h > rest.getHeight()) { h = rest.getHeight(); w = (int) std::lround (h * aspect); }
        inner->setBounds (rest.getX() + (rest.getWidth() - w) / 2, rest.getY() + (rest.getHeight() - h) / 2, w, h);
    }

private:
    std::unique_ptr<juce::AudioProcessorEditor> inner;
    float aspect;
    StudioBridgeBar bar;
};

// Guardar / abrir el estado completo de un procesador (memoria, faders, sonidos...) en un archivo
inline bool saveProject (juce::AudioProcessor& p, const juce::File& f, juce::String& msg)
{
    juce::MemoryBlock mb;
    p.getStateInformation (mb);
    if (mb.getSize() == 0) { msg = "La maquina esta apagada o sin sistema: no hay nada que guardar"; return false; }
    if (! f.replaceWithData (mb.getData(), mb.getSize())) { msg = "No pude guardar " + f.getFullPathName(); return false; }
    msg = "Proyecto guardado: " + f.getFileName();
    return true;
}
inline bool loadProject (juce::AudioProcessor& p, const juce::File& f, juce::String& msg)
{
    juce::MemoryBlock mb;
    if (! f.loadFileAsData (mb) || mb.getSize() == 0) { msg = "No pude leer " + f.getFullPathName(); return false; }
    p.setStateInformation (mb.getData(), (int) mb.getSize());
    msg = "Proyecto abierto: " + f.getFileName();
    return true;
}
// Menu de controladores MIDI. dm = el AudioDeviceManager de la version independiente (nullptr dentro de
// XStudio o de un DAW: ahi las entradas MIDI las elige el anfitrion).
inline void midiDevicesMenu (juce::Component& target, juce::AudioDeviceManager* dm, const juce::String& hostNote)
{
    juce::PopupMenu m;
    if (dm == nullptr)
    {
        m.addItem (-1, hostNote, false);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
        return;
    }
    const auto devs = juce::MidiInput::getAvailableDevices();
    if (devs.isEmpty()) m.addItem (-1, "Ningun controlador MIDI conectado", false);
    for (int i = 0; i < devs.size(); ++i)
        m.addItem (i + 1, devs[i].name, true, dm->isMidiInputDeviceEnabled (devs[i].identifier));
    m.addSeparator();
    m.addItem (-2, "Los pads de la MPK mini tocan los pads; sus perillas mueven los faders", false);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target), [dm, devs] (int r)
    {
        if (r > 0 && r <= devs.size())
            dm->setMidiInputDeviceEnabled (devs[r - 1].identifier, ! dm->isMidiInputDeviceEnabled (devs[r - 1].identifier));
    });
}

// Elegir un archivo o carpeta sin preocuparse de la vida del FileChooser
inline void chooseFile (const juce::String& title, const juce::File& start, const juce::String& patterns, int flags,
                        std::function<void (const juce::File&)> done)
{
    auto fc = std::make_shared<juce::FileChooser> (title, start, patterns);
    fc->launchAsync (flags, [fc, done] (const juce::FileChooser& c) { if (c.getResult() != juce::File()) done (c.getResult()); });
}
inline juce::File bridgeFolder (const juce::String& machine)
{
    auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("XStudio").getChildFile (machine);
    d.createDirectory();
    return d;
}
inline juce::String stamp() { return juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M"); }

// Botones comunes: WAV, MIDI y proyecto
inline void addCommonItems (StudioBridgeBar& bar, juce::AudioProcessor& proc, BridgeRecorder& rec, const juce::String& machine, const juce::String& projExt)
{
    bar.recorder = &rec;
    auto* barPtr = &bar;
    bar.add ({ "Grabar WAV", "Graba en WAV lo que suena por la salida (pulsa otra vez para parar)", [barPtr, &rec, machine] (juce::Component&)
    {
        if (rec.wavActive()) { rec.stopWav(); barPtr->say ("WAV guardado: " + rec.lastWav().getFullPathName()); return; }
        juce::String msg;
        rec.startWav (bridgeFolder (machine).getChildFile (machine + " " + stamp() + ".wav"), msg);
        barPtr->say (msg);
    }, [&rec] { return rec.wavActive(); } });
    bar.add ({ "Grabar MIDI", "Graba en un .mid cada golpe que suena (lo que tocas y el secuenciador). Pulsa otra vez para guardar.", [barPtr, &rec, machine] (juce::Component&)
    {
        if (! rec.midiActive()) { rec.startMidi(); barPtr->say ("Grabando en MIDI lo que suena..."); return; }
        juce::String msg;
        rec.stopMidi (bridgeFolder (machine).getChildFile (machine + " " + stamp() + ".mid"), msg);
        barPtr->say (msg + "  (en Documentos\\XStudio\\" + machine + ")");
    }, [&rec] { return rec.midiActive(); } });
    bar.add ({ "Proyecto...", "Guarda o abre todo el estado de la maquina (memoria, secuencias, faders, sonidos)", [barPtr, &proc, machine, projExt] (juce::Component& b)
    {
        juce::PopupMenu m;
        m.addItem ("Guardar proyecto...", [barPtr, &proc, machine, projExt]
        {
            chooseFile ("Guardar proyecto", bridgeFolder (machine).getChildFile (machine + " " + stamp() + projExt), "*" + projExt,
                        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                        [barPtr, &proc, projExt] (const juce::File& f) { juce::String msg; saveProject (proc, f.withFileExtension (projExt), msg); barPtr->say (msg); });
        });
        m.addItem ("Abrir proyecto...", [barPtr, &proc, machine, projExt]
        {
            chooseFile ("Abrir proyecto", bridgeFolder (machine), "*" + projExt,
                        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                        [barPtr, &proc] (const juce::File& f) { juce::String msg; loadProject (proc, f, msg); barPtr->say (msg); });
        });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&b));
    }, {} });
}

} // namespace xstudio
