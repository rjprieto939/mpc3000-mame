#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "LcdFont5x7.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace mpc3000
{
namespace
{
    constexpr const char* kTcNames[] = { "OFF", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T" };
    constexpr int kNumTc = 7;
    constexpr const char* kCurveNames[] = { "LINEAR", "LOG", "EXP", "FIXED 127" };
    constexpr const char* kSliderNames[] = { "TUNE", "DECAY", "ATTACK", "FILTER" };
    constexpr const char* kLevelNames[] = { "VELOCITY", "TUNE", "DECAY", "FILTER" };
    enum Field { FTempo, FSwing, FTc, FCountIn, FCurve, FSlider, FLevels, FNumFields };

    juce::String padName (int pad)
    {
        return juce::String::charToString (juce::juce_wchar ('A' + pad / kPadsPerBank))
             + juce::String (pad % kPadsPerBank + 1).paddedLeft ('0', 2);
    }
}

//==============================================================================
void LcdFrame::text (int col, int row, std::string_view s, bool invert) noexcept
{
    for (size_t i = 0; i < s.size() && col + (int) i < kLcdCols; ++i)
    {
        const int c = (unsigned char) s[i];
        const auto& g = kFont5x7[(c >= 32 && c < 127) ? c - 32 : 0];
        const int x0 = (col + (int) i) * 6, y0 = row * 8;
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 6; ++x)
            {
                const bool on = (y < 7 && x < 5) && ((g[y] >> (4 - x)) & 1);
                set (x0 + x, y0 + y, on != invert);
            }
    }
}

//==============================================================================
MPC3000AudioProcessor::MPC3000AudioProcessor()
    : AudioProcessor (BusesProperties().withInput ("Entrada de sampleo", juce::AudioChannelSet::stereo(), juce::JUCEApplicationBase::isStandaloneApp())
                                       .withOutput ("Stereo", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Out 1-2", juce::AudioChannelSet::stereo(), false)
                                       .withOutput ("Out 3-4", juce::AudioChannelSet::stereo(), false)
                                       .withOutput ("Out 5-6", juce::AudioChannelSet::stereo(), false)
                                       .withOutput ("Out 7-8", juce::AudioChannelSet::stereo(), false))
{
    loadCoreSettings();
    firstMpc60Kit();
    mpk.onKnob = [this] (int k, float v) { knob (k, v); }; mpk.onTransport = [this] (int b) { button (b); }; mpk.onProgram = [this] (int p) { chooseBank (p & 3); };
    startTimer (250);
    if (coreEnabled)
    {
        juce::String msg;
        startCore (msg);
    }
}

MPC3000AudioProcessor::~MPC3000AudioProcessor()
{
    stopTimer(); setter.reset(); padLoader.reset();
    bridge.stop();
}

void MPC3000AudioProcessor::setPowered (bool on)
{
    if (on == poweredOn.load()) return;
    if (! on)
    {
        recorder.stopWav();
        poweredOn = false;
        wasCoreOnBeforeOff = coreEnabled || bridge.state() != MameBridge::State::Off;
        bridge.stop();   // el sistema guarda su memoria (nvram) al salir
        return;
    }
    poweredOn = true;
    if (wasCoreOnBeforeOff && coreSettings.mpcSys.existsAsFile())
    {
        juce::String msg;
        startCore (msg);
    }
}

bool MPC3000AudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    for (auto& in : layouts.inputBuses) if (! in.isDisabled() && in != juce::AudioChannelSet::stereo()) return false;
    for (int i = 1; i < layouts.outputBuses.size(); ++i)
        if (! layouts.outputBuses[i].isDisabled() && layouts.outputBuses[i] != juce::AudioChannelSet::stereo())
            return false;
    return true;
}

void MPC3000AudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate > 0 ? sampleRate : 44100.0;
    recorder.prepare (sr);
    for (auto& v : voices)
        v.active = false;
    const auto n = (size_t) std::max (samplesPerBlock, 4096);
    inBuf.setSize (2, (int) n);
    coreBuf.assign (MameBridge::kChannels, std::vector<float> (n));
    corePtrs.clear();
    for (auto& c : coreBuf) corePtrs.push_back (c.data());
}

//==============================================================================
void MPC3000AudioProcessor::loadCoreSettings()
{
    const auto dir = MameBridge::defaultDataDir();
    coreSettings.dataDir = dir;
    if (auto x = juce::parseXML (dir.getChildFile ("settings.xml")))
    {
        coreSettings.mameExe = juce::File (x->getStringAttribute ("mame"));
        coreSettings.mpcSys = juce::File (x->getStringAttribute ("mpcsys"));
        coreSettings.floppy = juce::File (x->getStringAttribute ("floppy"));
        coreSettings.scsiDisk = juce::File (x->getStringAttribute ("scsi"));
        coreEnabled = x->getBoolAttribute ("core", true);
        mpc60Done = x->getIntAttribute ("mpc60kit", 0) >= 2;
    }
    else
        coreEnabled = true;   // primera vez: si hay emulador y MPC.SYS, la maquina real arranca sola
    if (! coreSettings.mameExe.existsAsFile())
        coreSettings.mameExe = MameBridge::findMameNear (dir);
    if (! coreSettings.mpcSys.existsAsFile())
        coreSettings.mpcSys = MameBridge::findMpcSys (dir);
    if (! coreSettings.mameExe.existsAsFile() || ! coreSettings.mpcSys.existsAsFile())
        coreEnabled = false;
}

void MPC3000AudioProcessor::saveCoreSettings() const
{
    juce::XmlElement x ("MPC3000STUDIO");
    x.setAttribute ("mame", coreSettings.mameExe.getFullPathName());
    x.setAttribute ("mpcsys", coreSettings.mpcSys.getFullPathName());
    x.setAttribute ("floppy", coreSettings.floppy.getFullPathName());
    x.setAttribute ("scsi", coreSettings.scsiDisk.getFullPathName());
    x.setAttribute ("core", coreEnabled);
    x.setAttribute ("mpc60kit", mpc60Done ? 2 : 0);      // 2: los sonidos corregidos (los primeros salian casi todos iguales)
    coreSettings.dataDir.createDirectory();
    x.writeTo (coreSettings.dataDir.getChildFile ("settings.xml"));
}

bool MPC3000AudioProcessor::startCore (juce::String& message)
{
    if (! coreSettings.mameExe.existsAsFile())
        coreSettings.mameExe = MameBridge::findMameNear (coreSettings.dataDir);
    const bool ok = bridge.start (coreSettings, message);
    if (ok) { coreEnabled = true; saveCoreSettings(); }
    return ok;
}

juce::String MPC3000AudioProcessor::writeProgramToDisk (const MpcProgram& p, bool startup)
{
    // El emulador tiene el disco abierto: se para, se escribe y se vuelve a arrancar con el disco puesto.
    const bool wasOn = bridge.state() != MameBridge::State::Off;
    if (wasOn) bridge.stop();
    if (! coreSettings.scsiDisk.existsAsFile() && coreSettings.scsiDisk == juce::File())
        coreSettings.scsiDisk = coreSettings.dataDir.getChildFile ("MPC3000-SCSI.hd");
    MpcDisk disk;
    juce::String msg;
    const bool ok = disk.open (coreSettings.scsiDisk, msg) && disk.addProgram (p, startup, msg) && disk.save (msg);
    saveCoreSettings();
    if (wasOn || coreEnabled)
    {
        juce::String m2;
        startCore (m2);
    }
    if (ok && startup) msg += " La MPC lo carga sola al arrancar.";
    else if (ok) msg += " Cargalo con DISK > 7 > " + MpcDisk::cleanName (p.name) + ".PGM.";
    return msg;
}

void MPC3000AudioProcessor::stopCore()
{
    bridge.stop();
    controller.localModel = true;
    controller.setLeds (0);
    coreEnabled = false;
    saveCoreSettings();
}

//==============================================================================
void MPC3000AudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    if (getBusCount (true) > 0 && getBus (true, 0)->isEnabled() && coreRunning())      // la entrada de sampleo
    {
        const auto in = getBusBuffer (buffer, true, 0); const int n = juce::jmin (buffer.getNumSamples(), inBuf.getNumSamples());
        for (int c = 0; c < 2; ++c) inBuf.copyFrom (c, 0, in, juce::jmin (c, in.getNumChannels() - 1), 0, n);
        bridge.writeInput (inBuf.getReadPointer (0), inBuf.getReadPointer (1), n, sr);
    }
    buffer.clear();
    if (! poweredOn.load())
    {
        midi.clear();
        PanelEvent off;
        while (controller.popEvent (off)) {}
        return;
    }
    // Studio Bridge: lo que tocas (MIDI del controlador) va a "Grabar MIDI"
    if (recorder.midiActive())
        for (const auto meta : midi)
            if (meta.numBytes == 3 && (meta.data[0] & 0xf0) == 0x90 && meta.data[2] > 0)
                recorder.note (meta.data[1], meta.data[2], meta.samplePosition);

    if (coreRunning() && ! corePtrs.empty())
    {
        // MPC3000 real: el MIDI entra por su MIDI IN y el sistema decide (pads 37-100, etc.)
        for (const auto meta : midi)
            if (meta.numBytes == 6 && meta.data[0] == 0xf0 && meta.data[1] == 0x7d && meta.data[2] == 0x58)
                { if (meta.data[3] == 6) { lcdWanted = 200; if (meta.data[4] == 1) lcdFresh = true; continue; } hostIsStudio = true; if (meta.data[3] == 1 || meta.data[3] == 2) askedTrack = meta.data[3] == 2 ? -1 - (meta.data[4] & 7) : (int) meta.data[4]; }      // XStudio pide una pista para el canal de una de sus maquinas
            else if (meta.numBytes <= 3)
            {
                // Los pads del controlador (canal 10, con las notas que traiga) son los 16 pads del panel, en el banco elegido con PAD BANK (A-D).
                // Con el banco B, C o D tambien las teclas (canal 1): asi suena siempre lo que hay en ese banco. En el banco A el teclado llega tal cual.
                // Con una pista que toca otra maquina, todo pasa tal cual y no suenan los sonidos de la MPC.
                if (const auto e = meta.getMessage(); mpk.take (e, true, e.isProgramChange() && e.getChannel() == 10)) continue; juce::MidiMessage pad; const auto* raw = meta.data; if (xstudio::MpkMini::padAsCc (meta.getMessage(), pad)) raw = pad.getRawData();
                uint8_t d[3] = { raw[0], meta.numBytes > 1 ? raw[1] : uint8_t (0), meta.numBytes > 2 ? raw[2] : uint8_t (0) };
                const uint8_t st = d[0] & 0xf0, ch = d[0] & 0x0f; const size_t n = d[1] & 127;
                if (st == 0x90 || st == 0x80)
                {
                    if (st == 0x80 || d[2] == 0) marks.off ((int) n);
                    if (padOf[n] > 0) { bridge.pushPanel (0x90, panelPadNumber (padOf[n] - 1), 0); padOf[n] = 0; if (st == 0x80 || d[2] == 0) continue; }
                    if (st == 0x90 && d[2] > 0 && drumTrack.load() && (ch == 9 || (ch == 0 && padBank() > 0)))
                    {
                        const int p = (d[1] - 36) & 15; padOf[n] = (uint8_t) (p + 1); marks.on (padBank(), p, (int) n); bridge.pushPanel (0x90, panelPadNumber (p), d[2]); continue;
                    }
                    if (st == 0x90 && d[2] > 0 && drumTrack.load())
                    {
                        // banco A desde las teclas: el pad que tiene esa nota en el programa
                        static constexpr uint8_t padNote[16] = { 37, 36, 42, 82, 40, 38, 46, 44, 48, 47, 45, 43, 49, 55, 51, 53 };
                        for (int p = 0; p < 16; ++p) if (padNote[p] == n) marks.on (0, p, (int) n);
                    }
                }
                else if (st == 0xa0 && padOf[n] > 0) { bridge.pushPanel (0xa0, panelPadNumber (padOf[n] - 1), d[2]); continue; }
                bridge.pushMidi (d, meta.numBytes);
            }
        midi.clear();
        takeMidiOut (midi, buffer.getNumSamples());
        if (const int t = trackChannel.load(); hostIsStudio.load() && (t != toldChannel || --toldAt < 0)) { toldChannel = t; toldAt = 60; const uint8_t x[6] { 0xf0, 0x7d, 0x58, 3, (uint8_t) t, 0xf7 }; midi.addEvent (x, 6, 0); }      // XStudio sabe asi a donde mandar el teclado
        // XStudio ensena la pantalla de la maquina en su ESTUDIO MIDI: mientras la pide, se le manda entera (7 bits por byte) cada vez que cambia
        if (lcdWanted > 0) { --lcdWanted; lcdClock -= buffer.getNumSamples(); if (lcdClock <= 0) { lcdClock = (int) (getSampleRate() / 15); if (! bridge.copyLcd (lcdNow)) lcdNow.fill (0); if (lcdFresh || lcdNow != lcdSent || controller.getLeds() != lcdLeds) { lcdFresh = false; lcdSent = lcdNow; lcdLeds = controller.getLeds(); packLcd (midi); } } }
        PanelEvent e;
        while (controller.popEvent (e))       // el motor de prueba no suena; los pads del panel van a "Grabar MIDI"
            if (e.type == PanelEvent::Type::PadDown && recorder.midiActive())
            {
                static constexpr uint8_t padNote[16] = { 37, 36, 42, 82, 40, 38, 46, 44, 48, 47, 45, 43, 49, 55, 51, 53 };
                recorder.note (padNote[e.a % 16], juce::jlimit (1, 127, (int) e.b), 0);
            }

        const int n = buffer.getNumSamples();
        for (int done = 0; done < n;)
        {
            const int chunk = std::min (n - done, (int) coreBuf[0].size());
            bridge.readAudio (corePtrs.data(), chunk, sr);
            auto main = getBusBuffer (buffer, false, 0);
            main.addFrom (0, done, coreBuf[0].data(), chunk);
            main.addFrom (1, done, coreBuf[1].data(), chunk);
            // salidas 1-8: a su bus si el host lo activo; si no, al estereo (centradas)
            for (int pair = 0; pair < 4; ++pair)
            {
                const float* a = coreBuf[(size_t) (2 + pair * 2)].data();
                const float* b = coreBuf[(size_t) (3 + pair * 2)].data();
                const int busIdx = 1 + pair;
                if (busIdx < getBusCount (false) && getBus (false, busIdx)->isEnabled())
                {
                    auto aux = getBusBuffer (buffer, false, busIdx);
                    aux.copyFrom (0, done, a, chunk);
                    aux.copyFrom (1, done, b, chunk);
                }
                else
                    for (const float* src : { a, b })
                    {
                        main.addFrom (0, done, src, chunk, 0.7071f);
                        main.addFrom (1, done, src, chunk, 0.7071f);
                    }
            }
            done += chunk;
        }
        const float vol = masterGain.load();
        buffer.applyGain (vol * vol * 1.5f);
        recorder.process (buffer);
        return;
    }

    // MIDI del controlador (MPK mini, etc.)
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn())                 controller.midiNoteOn (m.getNoteNumber(), m.getVelocity());
        else if (m.isNoteOff())           controller.midiNoteOff (m.getNoteNumber());
        else if (m.isAftertouch())        controller.midiPolyPressure (m.getNoteNumber(), m.getAfterTouchValue());
        else if (m.isChannelPressure())   controller.midiChannelPressure (m.getChannelPressureValue());
        else if (m.isController())        controller.midiController (m.getControllerNumber(), m.getControllerValue());
    }
    midi.clear();

    PanelEvent e;
    while (controller.popEvent (e))
        handleEvent (e);

    // Sin nucleo emulado todavia: los bytes del protocolo del panel se descartan aqui.
    uint8_t b;
    while (controller.popPanelByte (b)) {}

    const int n = buffer.getNumSamples();
    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : l;
    renderVoices (l, r, n);
    advanceTransport (n);

    // metronomo
    if (clickAmp > 0.0001f)
        for (int i = 0; i < n; ++i)
        {
            const float s = std::sin (clickPhase) * clickAmp;
            clickPhase += juce::MathConstants<float>::twoPi * clickFreq / (float) sr;
            clickAmp *= 0.9985f;
            l[i] += s; if (r != l) r[i] += s;
        }

    // STEREO VOLUME: curva casi logaritmica
    const float vol = masterGain.load();
    buffer.applyGain (vol * vol * 1.5f);

    recorder.process (buffer);
    sampleClock += (uint64_t) n;

    controller.setLed (Led::Play, playing.load());
    controller.setLed (Led::Rec, recording.load());
    controller.setLed (Led::Overdub, overdubbing.load());
    controller.setLed (Led::CountIn, countIn.load());
}

void MPC3000AudioProcessor::advanceTransport (int n)
{
    if (! playing.load())
        return;
    const double tempo = tempo10.load() / 10.0;
    const double ticksPerSample = tempo * kPpqn / 60.0 / sr;
    const int64_t before = tickPos.load();
    tickFrac += ticksPerSample * n;
    const auto whole = (int64_t) tickFrac;
    tickFrac -= (double) whole;
    const int64_t after = before + whole;
    tickPos.store (after);
    beatPhaseValue.store (float ((after % kPpqn) + tickFrac) / (float) kPpqn);
    if (after / kPpqn != before / kPpqn)
    {
        const bool downbeat = (after / kPpqn) % 4 == 0;
        clickFreq = downbeat ? 1600.0f : 1000.0f;
        clickAmp = downbeat ? 0.35f : 0.22f;
        clickPhase = 0;
    }
}

//==============================================================================
void MPC3000AudioProcessor::handleEvent (const PanelEvent& e)
{
    using T = PanelEvent::Type;
    switch (e.type)
    {
        case T::PadDown:
            lastPad.store (e.a);
            lastVel.store (e.b);
            hits.fetch_add (1);
            if (recorder.midiActive()) recorder.note (36 + e.a % 16, juce::jlimit (1, 127, (int) e.b), 0);
            startVoice (e.a, e.b, e.level);
            break;
        case T::PadUp:
        case T::PadPressure:
            break;
        case T::Wheel:
            editField (e.b);
            break;
        case T::Slider:
            sliderNow.store (e.b);
            break;
        case T::ButtonUp:
            break;
        case T::ButtonDown:
        {
            const auto b = static_cast<Button> (e.a);
            switch (b)
            {
                case Button::Play:
                case Button::PlayStart:
                    if (b == Button::PlayStart) { tickPos.store (0); tickFrac = 0; }
                    recording.store (controller.buttonHeld (Button::Rec));
                    overdubbing.store (controller.buttonHeld (Button::Overdub));
                    playing.store (true);
                    break;
                case Button::Stop:
                    playing.store (false); recording.store (false); overdubbing.store (false);
                    break;
                case Button::Rec:     if (playing.load()) recording.store (! recording.load()); break;
                case Button::Overdub: if (playing.load()) overdubbing.store (! overdubbing.load()); break;
                case Button::CountIn: countIn.store (! countIn.load()); break;
                case Button::TapTempo: tapTempo(); break;
                case Button::RewindBar:   tickPos.store (std::max<int64_t> (0, (tickPos.load() / (kPpqn * 4) - 1) * kPpqn * 4)); break;
                case Button::ForwardBar:  tickPos.store ((tickPos.load() / (kPpqn * 4) + 1) * kPpqn * 4); break;
                case Button::RewindStep:  tickPos.store (std::max<int64_t> (0, tickPos.load() - kPpqn)); break;
                case Button::ForwardStep: tickPos.store (tickPos.load() + kPpqn); break;
                case Button::Locate:      tickPos.store (0); break;
                case Button::Left:  case Button::Up:    moveCursor (-1); break;
                case Button::Right: case Button::Down:  moveCursor (+1); break;
                case Button::Plus:  editField (+1); break;
                case Button::Minus: editField (-1); break;
                case Button::Soft1: cursorField.store (FTempo); break;
                case Button::Soft2: cursorField.store (FSwing); break;
                case Button::Soft3: cursorField.store (FTc); break;
                case Button::Soft4: cursorField.store (FCurve); break;
                default: break;
            }
            break;
        }
    }
}

void MPC3000AudioProcessor::moveCursor (int delta)
{
    cursorField.store ((cursorField.load() + delta + FNumFields) % FNumFields);
}

void MPC3000AudioProcessor::editField (int delta)
{
    switch (cursorField.load())
    {
        case FTempo:   tempo10.store (juce::jlimit (300, 3000, tempo10.load() + delta * (controller.isShiftHeld() ? 1 : 10))); break;
        case FSwing:   swing.store (juce::jlimit (50, 75, swing.load() + delta)); break;
        case FTc:      timingCorrect.store (juce::jlimit (0, kNumTc - 1, timingCorrect.load() + delta)); break;
        case FCountIn: countIn.store (delta > 0); break;
        case FCurve:   controller.velocityCurve.store (static_cast<VelocityCurve> (juce::jlimit (0, 3, (int) controller.velocityCurve.load() + delta))); break;
        case FSlider:  controller.sliderTarget.store (static_cast<SliderTarget> (juce::jlimit (0, 3, (int) controller.sliderTarget.load() + delta))); break;
        case FLevels:  controller.sixteenLevelsParam.store (static_cast<SixteenLevelsParam> (juce::jlimit (0, 3, (int) controller.sixteenLevelsParam.load() + delta))); break;
        default: break;
    }
}

void MPC3000AudioProcessor::tapTempo()
{
    const auto now = (int64_t) sampleClock;
    if (lastTapSample >= 0)
    {
        const double secs = double (now - lastTapSample) / sr;
        if (secs > 0.2 && secs < 2.0)
            tempo10.store (juce::jlimit (300, 3000, (int) std::lround (600.0 / secs)));
    }
    lastTapSample = now;
}

//==============================================================================
// Motor de pruebas: una bateria sencilla para oir los pads mientras se conecta el nucleo emulado.
void MPC3000AudioProcessor::startVoice (int pad, int velocity, int level)
{
    Voice* v = &voices[0];
    for (auto& cand : voices)
        if (! cand.active) { v = &cand; break; }

    const int kind = pad % kPadsPerBank;
    const float vel = juce::jlimit (0.0f, 1.0f, velocity / 127.0f);
    v->active = true;
    v->pad = pad;
    v->amp = 0.55f * vel;
    v->phase = 0;
    v->hp = 0;
    v->pan = 0.5f + 0.35f * float ((kind % 4) - 1.5f) / 1.5f;
    v->seed = 22222u + (uint32_t) pad * 7919u;

    // familias: 0-1 bombo, 2-3 caja, 4-7 charles/platos, 8-15 toms y percusion
    float base = 0, decaySec = 0.3f;
    if (kind < 2)       { base = 55.0f + kind * 10; v->freqEnd = 42; decaySec = 0.45f; v->noiseMix = 0.05f; v->toneMix = 1; }
    else if (kind < 4)  { base = 190.0f + kind * 15; v->freqEnd = base * 0.8f; decaySec = 0.22f; v->noiseMix = 0.75f; v->toneMix = 0.5f; }
    else if (kind < 8)  { base = 8000.0f; v->freqEnd = base; decaySec = (kind == 5 ? 0.45f : kind > 5 ? 0.9f : 0.07f); v->noiseMix = 1; v->toneMix = 0; }
    else                { base = 90.0f + (kind - 8) * 28.0f; v->freqEnd = base * 0.7f; decaySec = 0.35f; v->noiseMix = 0.1f; v->toneMix = 1; }

    // Slider Note Variation y 16 LEVELS
    float semis = 0, decayMul = 1;
    const int sl = sliderNow.load();
    if (controller.isSixteenLevels())
    {
        const auto p = controller.sixteenLevelsParam.load();
        if (p == SixteenLevelsParam::Tune)  semis = float (level - 8);
        if (p == SixteenLevelsParam::Decay) decayMul = 0.25f + level / 8.0f;
    }
    else
    {
        const auto t = controller.sliderTarget.load();
        if (t == SliderTarget::Tune)  semis = (sl - 64) * 12.0f / 64.0f;
        if (t == SliderTarget::Decay) decayMul = 0.25f + sl / 64.0f;
    }
    const float ratio = std::pow (2.0f, semis / 12.0f);
    v->freq = base * ratio;
    v->freqEnd *= ratio;
    v->decay = std::exp (-1.0f / float (decaySec * decayMul * sr));
    v->sweep = std::exp (std::log (v->freqEnd / std::max (1.0f, v->freq)) / float (0.05 * sr));
}

void MPC3000AudioProcessor::renderVoices (float* l, float* r, int n)
{
    for (auto& v : voices)
    {
        if (! v.active)
            continue;
        for (int i = 0; i < n; ++i)
        {
            v.seed = v.seed * 1664525u + 1013904223u;
            const float noise = float ((int32_t) v.seed) / 2147483648.0f;
            const float hpNoise = noise - v.lastNoise;   // ruido brillante para platos
            v.lastNoise = noise;
            const float tone = std::sin (v.phase);
            v.phase += juce::MathConstants<float>::twoPi * v.freq / (float) sr;
            if (v.phase > juce::MathConstants<float>::twoPi) v.phase -= juce::MathConstants<float>::twoPi;
            if (v.freq > v.freqEnd) v.freq *= v.sweep;
            const float s = (tone * v.toneMix + (v.toneMix > 0 ? noise : hpNoise) * v.noiseMix) * v.amp;
            l[i] += s * (1.0f - v.pan);
            if (r != l) r[i] += s * v.pan;
            v.amp *= v.decay;
        }
        if (v.amp < 0.0005f)
            v.active = false;
    }
}

//==============================================================================
void MPC3000AudioProcessor::packLcd (juce::MidiBuffer& midi)
{
    std::array<uint8_t, 4 + (kLcdWidth * kLcdHeight + 6) / 7 + 320 + 3 + 1> x {}; constexpr size_t T = 4 + (kLcdWidth * kLcdHeight + 6) / 7; x[0] = 0xf0; x[1] = 0x7d; x[2] = 0x58; x[3] = 5;
    for (int i = 0; i < kLcdWidth * kLcdHeight; ++i) if (lcdSent[(size_t) (i >> 3)] >> (7 - (i & 7)) & 1) x[(size_t) (4 + i / 7)] |= (uint8_t) (1 << (i % 7));
    if (! bridge.copyText (x.data() + T)) std::fill_n (x.begin() + (long) T, 320, (uint8_t) 32); for (size_t i = T; i < T + 320; ++i) if (x[i] < 32 || x[i] > 126) x[i] = 32;
    const auto leds = controller.getLeds(); x[T + 320] = leds & 127; x[T + 321] = (leds >> 7) & 127; x[T + 322] = (leds >> 14) & 3;
    x.back() = 0xf7; midi.addEvent (x.data(), (int) x.size(), 0);
}
void MPC3000AudioProcessor::renderScreen (LcdFrame& f) const
{
    if (! poweredOn.load()) { f.clear(); return; }
    if (bridge.state() != MameBridge::State::Off && bridge.copyLcd (f.bits))
        return;   // la pantalla del sistema real
    f.clear();
    if (bridge.state() == MameBridge::State::Starting || bridge.state() == MameBridge::State::Failed)
    {
        f.text (0, 3, bridge.statusText().substring (0, kLcdCols).toStdString());
        return;
    }
    char buf[64];
    const int field = cursorField.load();
    auto fieldText = [&] (int col, int row, const char* label, const juce::String& value, int id)
    {
        f.text (col, row, label);
        f.text (col + (int) std::strlen (label), row, value.toStdString(), field == id);
    };

    const int64_t t = tickPos.load();
    const int bar = int (t / (kPpqn * 4)) + 1, beat = int ((t / kPpqn) % 4) + 1, tick = int (t % kPpqn);
    std::snprintf (buf, sizeof buf, "Seq: 1-(unused)          Now:%03d.%02d.%02d", bar, beat, tick);
    f.text (0, 0, buf);

    const int tp = tempo10.load();
    fieldText (0, 1, "Tempo:", juce::String (tp / 10) + "." + juce::String (tp % 10), FTempo);
    fieldText (13, 1, "Swing:", juce::String (swing.load()) + "%", FSwing);
    fieldText (25, 1, "Tc:", kTcNames[timingCorrect.load()], FTc);

    const char* status = recording.load() ? "RECORDING" : overdubbing.load() ? "OVER DUB" : playing.load() ? "PLAYING" : "STOPPED";
    std::snprintf (buf, sizeof buf, "Trk: 1-Pad bank %c   Status:%s", 'A' + controller.currentBank(), status);
    f.text (0, 2, buf);
    fieldText (0, 3, "Count in:", countIn.load() ? "ON " : "OFF", FCountIn);

    const int lp = lastPad.load();
    std::snprintf (buf, sizeof buf, "Pad:%s  Vel:%3d  Slider:%3d",
                   padName (lp).toRawUTF8(), lastVel.load(), controller.sliderValue());
    f.text (0, 4, buf);
    fieldText (0, 5, "Curve:", kCurveNames[(int) controller.velocityCurve.load()], FCurve);
    fieldText (18, 5, "Slider->", kSliderNames[(int) controller.sliderTarget.load()], FSlider);
    fieldText (0, 6, "16 Levels:", kLevelNames[(int) controller.sixteenLevelsParam.load()], FLevels);
    f.text (21, 6, controller.isFullLevel() ? "FULL LEVEL" : controller.isSixteenLevels() ? "16 LEVELS" : "");

    // etiquetas de las teclas F1-F4 (fila inferior, en inverso)
    const char* soft[] = { " TEMPO  ", " SWING  ", " T.CORR ", " CURVE  " };
    for (int i = 0; i < 4; ++i)
        f.text (1 + i * 10, 7, soft[i], true);
}

//==============================================================================
void MPC3000AudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree s ("MPC3000Studio");
    s.setProperty ("tempo10", tempo10.load(), nullptr);
    s.setProperty ("swing", swing.load(), nullptr);
    s.setProperty ("tc", timingCorrect.load(), nullptr);
    s.setProperty ("countIn", countIn.load(), nullptr);
    s.setProperty ("curve", (int) controller.velocityCurve.load(), nullptr);
    s.setProperty ("sliderTarget", (int) controller.sliderTarget.load(), nullptr);
    s.setProperty ("levels", (int) controller.sixteenLevelsParam.load(), nullptr);
    // la maquina entera va dentro, asi el proyecto del DAW la recupera; sonando no se toca, vale la ultima
    if (! (controller.getLeds() & ledBit (Led::Play)) && bridge.booted()) { juce::MemoryBlock m; if (bridge.saveMachine (m)) cached = m; }
    if (cached.getSize() > 0) s.setProperty ("maquina", juce::var (cached), nullptr);
    juce::MemoryOutputStream out (destData, false);
    s.writeToStream (out);
}

void MPC3000AudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto s = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (! s.isValid())
        return;
    if (auto* m = s.getProperty ("maquina").getBinaryData()) putMachine (*m);
    tempo10.store (juce::jlimit (300, 3000, (int) s.getProperty ("tempo10", 900)));
    swing.store (juce::jlimit (50, 75, (int) s.getProperty ("swing", 50)));
    timingCorrect.store (juce::jlimit (0, kNumTc - 1, (int) s.getProperty ("tc", 3)));
    countIn.store ((bool) s.getProperty ("countIn", true));
    controller.velocityCurve.store (static_cast<VelocityCurve> (juce::jlimit (0, 3, (int) s.getProperty ("curve", 0))));
    controller.sliderTarget.store (static_cast<SliderTarget> (juce::jlimit (0, 3, (int) s.getProperty ("sliderTarget", 0))));
    controller.sixteenLevelsParam.store (static_cast<SixteenLevelsParam> (juce::jlimit (0, 3, (int) s.getProperty ("levels", 0))));
}

juce::AudioProcessorEditor* MPC3000AudioProcessor::createEditor()
{
    return makeMpcEditor (*this);
}

} // namespace mpc3000

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new mpc3000::MPC3000AudioProcessor();
}
