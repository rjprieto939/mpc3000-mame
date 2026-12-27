// MPC3000 Studio - lo que la une al resto del estudio: MIDI OUT, pistas para otras maquinas, proyectos y los sonidos de la MPC60.
#include "PluginProcessor.h"
#include "ProgramMaker.h"

namespace mpc3000
{
// MIDI OUT 1 del sistema -> MIDI de salida del plugin
void MPC3000AudioProcessor::takeMidiOut (juce::MidiBuffer& out, int)
{
    uint8_t b;
    while (bridge.popMidiOut (b))
    {
        if (b >= 0xf8) { if (b != 0xfe) out.addEvent (&b, 1, 0); continue; }
        if (b & 0x80) { outSysex = b == 0xf0; outMsg[0] = b; outLen = 1; continue; }
        if (outSysex || outLen == 0) continue;
        outMsg[outLen++] = b;
        const int need = (outMsg[0] & 0xe0) == 0xc0 || outMsg[0] == 0xf1 || outMsg[0] == 0xf3 ? 2 : 3;
        if (outLen >= need) { out.addEvent (outMsg, need, 0); outLen = outMsg[0] < 0xf0 ? 1 : 0; }
    }
}

void MPC3000AudioProcessor::tapKey (Button b, int after)
{
    juce::Timer::callAfterDelay (juce::jmax (1, after), [w = juce::WeakReference<MPC3000AudioProcessor> (this), b] { if (w == nullptr) return; w->controller.buttonDown (b); juce::Timer::callAfterDelay (70, [w, b] { if (w != nullptr) w->controller.buttonUp (b); }); });
}
void MPC3000AudioProcessor::chooseBank (int want) { const int n = (want - padBank() + 4) & 3; for (int i = 0; i < n; ++i) tapKey (Button::PadBank, 1 + i * 180); }
// MPK mini: volumen, rueda, NOTE VARIATION, compas, paso, cursor a los lados, cursor arriba y abajo, banco de pads
void MPC3000AudioProcessor::knob (int k, float v)
{
    auto arrows = [this, k, v] (Button less, Button more, int range) { const int n = mpk.nudge (k, v, range); for (int i = 0; i < juce::jmin (4, std::abs (n)); ++i) tapKey (n < 0 ? less : more, 1 + i * 150); };
    switch (k) { case 0: masterGain = v; break; case 1: if (const int n = mpk.nudge (1, v, 64); n != 0) controller.wheel (n); break; case 2: controller.slider (juce::roundToInt (v * 127)); break; case 3: arrows (Button::RewindBar, Button::ForwardBar, 32); break; case 4: arrows (Button::RewindStep, Button::ForwardStep, 32); break; case 5: arrows (Button::Left, Button::Right, 24); break; case 6: arrows (Button::Up, Button::Down, 16); break; default: chooseBank (juce::jmin (3, (int) (v * 4))); }
}
void MPC3000AudioProcessor::button (int b)
{
    using K = xstudio::MpkMini; if (b == K::Rewind || b == K::Forward) { tapKey (b == K::Rewind ? Button::RewindBar : Button::ForwardBar); return; }
    prepareTrack (b == K::Stop || (b == K::Play && (controller.getLeds() & ledBit (Led::Play)) != 0) ? xstudio::TrackSetter::Stop : b == K::Play ? xstudio::TrackSetter::Play : xstudio::TrackSetter::Overdub);
}

void MPC3000AudioProcessor::prepareTrack (int channel)
{
    if (channel < xstudio::TrackSetter::Drums || channel > 16 || (setter != nullptr && setter->busy())) return;
    if (channel > 0 && (controller.getLeds() & ledBit (Led::Play)) != 0) { const juce::ScopedLock l (newsLock); lastNews = "Para la secuencia (STOP) antes de preparar una pista"; return; }
    setter.reset();
    xstudio::SequencerPanel p; p.mpc3000 = true;
    p.text = [this] (int l) { return bridge.text (l); };
    p.key = [this] (int k, bool d) { controller.rawPanel (0x90, (uint8_t) k, d ? 0x7f : 0); };
    p.ready = [this] { return bridge.booted(); };
    p.wheel = [this] (int n) { controller.rawPanel (0xe0, n > 0 ? 0 : 0x7f, n > 0 ? 0 : 0x7f); };
    setter = std::make_unique<xstudio::TrackSetter> (p, channel, [this] (juce::String s) { const juce::ScopedLock l (newsLock); lastNews = s; });
}

void MPC3000AudioProcessor::soundToPad (int pad, const juce::File& f)
{
    auto say = [this] (juce::String s) { const juce::ScopedLock l (newsLock); lastNews = s; };
    if (padLoader != nullptr && padLoader->busy()) { say ("Espera: la MPC aun esta poniendo el sonido anterior"); return; } if (! coreRunning()) { say ("Enciende la MPC3000 primero"); return; }
    if (controller.getLeds() & ledBit (Led::Play)) { say ("Para la secuencia (STOP) antes de cambiar un sonido"); return; } if (! coreSettings.scsiDisk.existsAsFile()) { say ("La MPC no tiene su disco SCSI puesto: elige uno en su menu"); return; }
    MpcSound s; juce::String msg; if (! loadSoundFile (f, s, true, 20, msg)) { say (msg); return; } s.name = MpcDisk::cleanName (f.getFileNameWithoutExtension()); padLoader.reset();
    PadLoaderMachine m; m.disk = coreSettings.scsiDisk; m.text = [this] (int l) { return bridge.text (l); }; m.key = [this] (int k, bool d) { controller.rawPanel (0x90, (uint8_t) k, d ? 0x7f : 0); }; m.wheel = [this] (int n) { controller.rawPanel (0xe0, n > 0 ? 0 : 0x7f, n > 0 ? 0 : 0x7f); };
    m.pad = [this] (int p, int v) { controller.rawPanel (0x90, panelPadNumber (p), (uint8_t) v); }; m.bank = [this] { return padBank(); }; m.ready = [this] { return bridge.state() == MameBridge::State::Running && bridge.text (0).trim().isNotEmpty(); }; m.writeDisk = [this] (const auto& v) { bridge.writeDisk (v); };
    padLoader = std::make_unique<PadLoader> (std::move (m), pad, std::move (s), say);
}

void MPC3000AudioProcessor::timerCallback()
{
    if (const auto a = bridge.text (0); a.contains ("Play/Record")) { drumTrack = ! bridge.text (4).contains ("Type:MIDI"); trackChannel = drumTrack.load() ? 0 : juce::jlimit (0, 16, bridge.text (5).substring (4, 7).trim().getIntValue()); }
    if (const int c = askedTrack.exchange (0); c != 0) prepareTrack (c > 0 ? c : c + 1);      // un canal, o el transporte (STOP, PLAY, REC, OVER DUB)
    if (waiting.getSize() > 0 && bridge.booted()) { bridge.loadMachine (waiting.getData(), waiting.getSize()); waiting.reset(); }
}

//============================================================================== proyectos: la maquina entera en un archivo
void MPC3000AudioProcessor::putMachine (const juce::MemoryBlock& m)
{
    if (m.getSize() < 1000) return;
    waiting = m; cached = m;      // se pone en cuanto termina de arrancar
    if (bridge.state() == MameBridge::State::Off || bridge.state() == MameBridge::State::Failed) { juce::String msg; startCore (msg); }
}
static const char* const kProject = "MPC3000 proyecto 1";
juce::String MPC3000AudioProcessor::saveProject (const juce::File& f)
{
    if (! coreRunning()) return "Enciende la MPC3000 real para guardar el proyecto";
    juce::MemoryBlock m; if (! bridge.saveMachine (m)) return "La maquina no pudo guardar su estado";
    juce::MemoryOutputStream o; o.writeString (kProject); o.write (m.getData(), m.getSize());
    if (! f.replaceWithData (o.getData(), o.getDataSize())) return "No pude escribir " + f.getFullPathName();
    cached = m; return "Proyecto guardado: " + f.getFileName();
}
juce::String MPC3000AudioProcessor::openProject (const juce::File& f)
{
    juce::MemoryBlock d, m; if (! f.loadFileAsData (d)) return "No pude leer " + f.getFileName();
    juce::MemoryInputStream i (d, false); if (i.readString() != kProject) return f.getFileName() + " no es un proyecto de la MPC3000";
    i.readIntoMemoryBlock (m); putMachine (m); return "Proyecto abierto: " + f.getFileName();
}

//============================================================================== los 34 sonidos de la MPC60
juce::File MPC3000AudioProcessor::mpc60Folder() { return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("XStudio").getChildFile ("Sonidos MPC60"); }
bool MPC3000AudioProcessor::mpc60Program (MpcProgram& p, juce::String& msg) const
{
    p.name = "MPC60"; auto files = mpc60Folder().findChildFiles (juce::File::findFiles, false, "*.wav"); files.sort();
    for (auto& f : files)      // "01 Nombre.wav": el numero es el pad
    {
        const int pad = f.getFileName().getIntValue() - 1; MpcSound s; if (pad < 0 || pad > 63 || ! loadSoundFile (f, s, false, 20, msg)) continue;
        s.name = MpcDisk::cleanName (f.getFileNameWithoutExtension().fromFirstOccurrenceOf (" ", false, false)); p.pads.push_back ({ pad, (int) p.sounds.size() }); p.sounds.push_back (std::move (s));
    }
    if (p.sounds.empty()) { msg = "Abre una vez la MPC60 en XStudio: deja sus sonidos en " + mpc60Folder().getFullPathName(); return false; }
    return true;
}
// la primera vez entran solos en el disco, antes de encender
void MPC3000AudioProcessor::firstMpc60Kit()
{
    MpcProgram p; juce::String m; MpcDisk disk; if (mpc60Done || ! mpc60Folder().isDirectory() || ! mpc60Program (p, m)) return;
    if (coreSettings.scsiDisk == juce::File()) coreSettings.scsiDisk = coreSettings.dataDir.getChildFile ("MPC3000-SCSI.hd");
    coreSettings.dataDir.createDirectory(); mpc60Done = disk.open (coreSettings.scsiDisk, m) && disk.addProgram (p, true, m) && disk.save (m); saveCoreSettings();
}
juce::String MPC3000AudioProcessor::addMpc60Kit()
{
    MpcProgram p; juce::String m; if (! mpc60Program (p, m)) return m; mpc60Done = true; return writeProgramToDisk (p, true);
}
}
