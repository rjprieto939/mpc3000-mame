// Ventana de libreria: al hacer clic en un pad (con el raton) se abre y deja elegir que sonido lleva. Lee los sonidos de la Kingston (el paquete .k9p del usuario
// y las grabaciones .k9r que vienen con XStudio), los de la MPC60 y cualquier carpeta con WAV, MP3, AIFF, FLAC u OGG. La usan todas las maquinas con pads.
#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>

namespace xstudio
{
class SoundLibrary
{
public:
    struct Item { juce::String name; juce::File file; bool folder = false, pack = false; juce::int64 at = 0; juce::uint32 bytes = 0; int zones = 0; };
    struct Group { juce::String name; std::vector<Item> items; juce::File folder; };
    std::vector<Group> groups;
    static SoundLibrary& get() { static SoundLibrary s; return s; }

    // sonido en mono, a su frecuencia
    static bool load (const Item& i, std::vector<float>& out, double& rate)
    {
        out.clear(); rate = 44100;
        if (i.pack) return fromPack (i, out, rate);
        if (i.file.hasFileExtension ("k9r")) return fromRecording (i.file, out, rate);
        juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (i.file)); if (r == nullptr || r->sampleRate <= 0) return false;
        const int n = (int) std::min (r->lengthInSamples, (juce::int64) (r->sampleRate * 20)); if (n < 8) return false; juce::AudioBuffer<float> b ((int) juce::jmax (1u, r->numChannels), n); r->read (&b, 0, n, 0, true, true);
        out.assign ((size_t) n, 0.0f); for (int c = 0; c < b.getNumChannels(); ++c) juce::FloatVectorOperations::addWithMultiply (out.data(), b.getReadPointer (c), 1.0f / (float) b.getNumChannels(), n); rate = r->sampleRate; return true;
    }
    static std::vector<Item> list (const juce::File& dir, const juce::String& search)
    {
        std::vector<Item> v; int seen = 0; const bool deep = search.length() > 1;
        for (const auto& e : juce::RangedDirectoryIterator (dir, deep, "*", juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles)) { if (++seen > 30000 || v.size() > 3000) break; const auto f = e.getFile(); if (! e.isDirectory() && ! audio (f)) continue; if (search.isNotEmpty() && ! f.getFileName().containsIgnoreCase (search)) continue; Item i; i.name = f.getFileName(); i.file = f; i.folder = e.isDirectory(); v.push_back (std::move (i)); }
        std::sort (v.begin(), v.end(), [] (const Item& a, const Item& b) { return a.folder != b.folder ? a.folder : a.name.compareNatural (b.name) < 0; }); return v;
    }
    static bool audio (const juce::File& f) { return f.hasFileExtension ("wav;mp3;aif;aiff;flac;ogg"); }
    static juce::File documents() { return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("XStudio"); }
    void refresh() { groups.clear(); scan(); }

private:
    SoundLibrary() { scan(); }
    static juce::File firstOf (const juce::Array<juce::File>& a) { for (auto& f : a) if (f.exists()) return f; return {}; }
    void scan()
    {
        const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory), docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), programs = juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory);
        { Group g; g.name = "MPC60: de serie"; g.items = list (documents().getChildFile ("Sonidos MPC60"), {}); for (auto& i : g.items) i.name = i.file.getFileNameWithoutExtension(); if (! g.items.empty()) groups.push_back (std::move (g)); }
        // las grabaciones que vienen con XStudio
        juce::Array<juce::File> places { documents().getChildFile ("Sonidos reales") }; auto d = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory(); for (int k = 0; k < 6; ++k, d = d.getParentDirectory()) { places.add (d.getChildFile ("Sonidos reales")); places.add (d.getChildFile ("Plugins").getChildFile ("Sonidos reales")); } places.add (programs.getChildFile ("XStudio Suite").getChildFile ("Plugins").getChildFile ("Sonidos reales")); places.add (home.getChildFile ("AppData/Local/Programs/XStudio Suite/Plugins/Sonidos reales"));
        if (const auto f = firstOf (places); f.isDirectory()) { Group g; g.name = "Grabaciones reales"; for (auto& x : f.findChildFiles (juce::File::findFiles, false, "*.k9r")) { Item i; i.name = x.getFileNameWithoutExtension(); i.file = x; g.items.push_back (std::move (i)); } sort (g); if (! g.items.empty()) groups.push_back (std::move (g)); }
        readPack (firstOf ({ documents().getChildFile ("Kingston").getChildFile ("Kingston sonidos.k9p"), docs.getChildFile ("Kingston sonidos.k9p") }));
        // carpetas de sonidos del usuario
        juce::StringArray used; for (const auto& r : { juce::File::getSpecialLocation (juce::File::userDesktopDirectory), home.getChildFile ("OneDrive").getChildFile ("Desktop"), home.getChildFile ("OneDrive").getChildFile ("Escritorio"), docs, juce::File::getSpecialLocation (juce::File::userMusicDirectory) })
            for (const auto& e : juce::RangedDirectoryIterator (r, false, "*", juce::File::findDirectories | juce::File::ignoreHiddenFiles)) { const auto n = e.getFile().getFileName(); bool yes = false; for (auto* w : { "mpc", "sampl", "akai", "kit", "drum", "sonid", "sound", "loop", "asr", "sp12" }) yes = yes || n.containsIgnoreCase (w); if (yes && ! used.contains (e.getFile().getFullPathName(), true)) { used.add (e.getFile().getFullPathName()); Group g; g.name = "Carpeta: " + n; g.folder = e.getFile(); groups.push_back (std::move (g)); } }
        { Group g; g.name = "Mis muestras de XStudio"; g.folder = documents(); groups.push_back (std::move (g)); } { Group g; g.name = "Descargas"; g.folder = home.getChildFile ("Downloads"); groups.push_back (std::move (g)); }
    }
    static void sort (Group& g) { std::sort (g.items.begin(), g.items.end(), [] (const Item& a, const Item& b) { return a.name.compareNatural (b.name) < 0; }); }
    void readPack (const juce::File& f)
    {
        juce::FileInputStream in (f); if (! in.openedOk()) return; char h[5] {}; if (in.read (h, 5) != 5 || std::memcmp (h, "K9P1\n", 5) != 0) return; const int n = in.readInt(); if (n < 1 || n > 20000) return;
        juce::BufferedInputStream s (in, 65536); std::map<juce::String, Group> m;
        for (int k = 0; k < n; ++k)
        {
            const int len = (juce::uint16) s.readShort(); if (len < 1 || len > 1000) return; juce::HeapBlock<char> t ((size_t) len + 1, true); if (s.read (t, len) != len) return; const auto name = juce::String (juce::CharPointer_UTF8 (t.get()));
            Item i; i.pack = true; i.file = f; s.readByte(); i.zones = (juce::uint16) s.readShort(); i.at = s.readInt64(); i.bytes = (juce::uint32) s.readInt(); if (i.at < 0 || i.at + (juce::int64) i.bytes > f.getSize()) return;
            const auto machine = name.upToFirstOccurrenceOf ("/", false, false), rest = name.fromFirstOccurrenceOf ("/", false, false); const bool disc = machine == "AKAI" && rest.containsChar ('/'); const auto group = disc ? "Akai: " + rest.upToFirstOccurrenceOf ("/", false, false) : machine;
            i.name = disc ? rest.fromFirstOccurrenceOf ("/", false, false) : rest; auto& g = m[(disc ? "2" : "1") + group]; g.name = group; g.items.push_back (std::move (i));
        }
        for (auto& [k, g] : m) { sort (g); groups.push_back (std::move (g)); }
    }
    static std::vector<float> ogg (const void* d, size_t n) 
    {
        std::vector<float> v; juce::OggVorbisAudioFormat f; std::unique_ptr<juce::AudioFormatReader> r (f.createReaderFor (new juce::MemoryInputStream (d, n, false), true)); if (r == nullptr || r->lengthInSamples < 8 || r->lengthInSamples > (1 << 27)) return v;
        juce::AudioBuffer<float> b (1, (int) r->lengthInSamples); r->read (&b, 0, b.getNumSamples(), 0, true, false); v.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples()); return v;
    }
    struct Zone { int start = 0, length = 0, loop = -1; float root = 60, rate = 44100; int hi = 127; };
    // la zona mas cercana al Do central, tocada fuerte; si es un sonido en bucle se alarga y se apaga solo
    static bool pick (const std::vector<float>& all, const std::vector<Zone>& zones, std::vector<float>& out, double& rate)
    {
        const Zone* z = nullptr; auto far = [] (const Zone& q) { return std::abs (q.root - 60) + (q.hi < 90 ? 6 : 0); }; for (auto& q : zones) if (q.length >= 8 && q.start >= 0 && (size_t) (q.start + q.length) <= all.size() && (z == nullptr || far (q) < far (*z))) z = &q; if (z == nullptr) return false;
        rate = z->rate; out.assign (all.begin() + z->start, all.begin() + z->start + z->length); const int loop = z->length - z->loop;
        if (z->loop >= 0 && loop > 16 && (double) out.size() < rate * 2.5) { const auto first = out.size(); const auto total = (size_t) (rate * 2.5); while (out.size() < total) out.push_back (out[out.size() - (size_t) loop]); const size_t fade = juce::jmin (total - first / 2, (size_t) (rate * 0.6)); for (size_t i = 0; i < fade; ++i) out[total - 1 - i] *= (float) i / (float) fade; } return true;
    }
    static bool fromPack (const Item& i, std::vector<float>& out, double& rate)
    {
        juce::FileInputStream in (i.file); if (! in.openedOk() || ! in.setPosition (i.at)) return false; juce::MemoryBlock b; if (in.readIntoMemoryBlock (b, (juce::pointer_sized_int) i.bytes) != i.bytes) return false; constexpr size_t kZone = 34; constexpr int gap = 640; const auto head = (size_t) i.zones * kZone; if (b.getSize() <= head) return false;
        const auto* p = static_cast<const char*> (b.getData()); const auto all = ogg (p + head, b.getSize() - head); std::vector<Zone> v; int at = 0;
        for (int k = 0; k < i.zones; ++k) { const auto* q = p + (size_t) k * kZone; Zone z; z.length = juce::ByteOrder::littleEndianInt (q) & 0x7fffffff; std::memcpy (&z.rate, q + 4, 4); std::memcpy (&z.root, q + 8, 4); z.loop = q[12] != 0 ? (int) juce::ByteOrder::littleEndianInt (q + 13) : -1; z.hi = (int) juce::ByteOrder::littleEndianInt (q + 21); z.start = at; at += z.length + gap; if (z.rate > 1000 && z.rate < 200000) v.push_back (z); }
        return pick (all, v, out, rate);
    }
    static bool fromRecording (const juce::File& f, std::vector<float>& out, double& rate)
    {
        juce::MemoryBlock b; if (! f.loadFileAsData (b)) return false; const auto* p = static_cast<const char*> (b.getData()); size_t at = 0; auto line = [&] { const size_t from = at; while (at < b.getSize() && p[at] != '\n') ++at; const juce::String s (p + from, at - from); ++at; return juce::StringArray::fromTokens (s, " ", ""); };
        const auto h = line(); if (h.size() < 3 || h[0] != "K9R1") return false; std::vector<Zone> v; for (int k = h[2].getIntValue(); k > 0 && at < b.getSize(); --k) { const auto t = line(); if (t.size() < 6) return false; Zone z; z.rate = h[1].getFloatValue(); z.root = t[0].getFloatValue(); z.hi = t[2].getIntValue(); z.start = t[3].getIntValue(); z.length = t[4].getIntValue(); z.loop = t[5].getIntValue() > 0 ? t[5].getIntValue() : -1; v.push_back (z); } if (at >= b.getSize()) return false;
        return pick (ogg (p + at, b.getSize() - at), v, out, rate);
    }
};

struct PadTarget
{
    juce::Component::SafePointer<juce::Component> owner;                                              // al cerrarse la maquina, la ventana se cierra
    juce::String title;                                                                               // "MPC60  -  pad 5 (banco 2)"
    std::function<void (const juce::File&)> put;                                                      // el sonido, ya en un WAV
    std::function<void (std::vector<float>, double)> listen;
    std::function<juce::String()> status;                                                             // lo que cuenta la maquina mientras lo carga
};

class PadLibraryWindow final : public juce::DocumentWindow, private juce::Timer, private juce::DeletedAtShutdown
{
public:
    static bool& onClick() { static bool b = true; return b; }
    // un clic en un pad: si la ventana esta permitida, se abre o cambia de pad
    static void clicked (PadTarget t) { if (onClick()) open (std::move (t)); }
    static void open (PadTarget t) { auto*& w = instance(); if (w == nullptr) w = new PadLibraryWindow(); w->body->aim (std::move (t)); w->startTimerHz (4); if (! w->isVisible()) { w->setVisible (true); w->toFront (false); } }
    static PadLibraryWindow* current() { return instance(); }
    void closeButtonPressed() override { setVisible (false); }
    juce::Component& content() { return *body; }
    // para las pruebas
    bool choose (const juce::String& group, const juce::String& name, bool put) { return body->choose (group, name, put); }
private:
    static PadLibraryWindow*& instance() { static PadLibraryWindow* w = nullptr; return w; }
    struct Body;
    Body* body;
    PadLibraryWindow() : DocumentWindow ("SONIDO DEL PAD", juce::Colour (0xff24262c), DocumentWindow::closeButton) { setUsingNativeTitleBar (false); setTitleBarHeight (24); setAlwaysOnTop (true); setWantsKeyboardFocus (false); body = new Body(); setContentOwned (body, true); setResizable (true, false); setResizeLimits (420, 300, 1200, 1200); juce::Rectangle<int> a (0, 0, 1280, 800); if (const auto* s = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) a = s->userBounds.toNearestInt(); setTopLeftPosition (juce::jmax (a.getX(), a.getRight() - getWidth() - 24), juce::jmax (a.getY(), a.getBottom() - getHeight() - 40)); }
    ~PadLibraryWindow() override { stopTimer(); instance() = nullptr; }
    void timerCallback() override { if (body->target.owner == nullptr) { stopTimer(); body->target = {}; delete this; return; } body->tick(); }
    struct Body final : public juce::Component, private juce::ListBoxModel
    {
        struct Names final : juce::ListBoxModel { Body& o; explicit Names (Body& b) : o (b) {} int getNumRows() override { return (int) SoundLibrary::get().groups.size(); } void paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool s) override { row (g, SoundLibrary::get().groups[(size_t) i].name, w, h, s, i); } void selectedRowsChanged (int i) override { if (i >= 0) o.pickGroup (i); } } names { *this };
        PadTarget target; juce::ListBox groups, sounds; juce::TextEditor search; juce::Label title, info; juce::TextButton use { "PONER EN EL PAD" }, listen { "ESCUCHAR" }, up { "SUBIR CARPETA" }, other { "OTRA CARPETA..." }; juce::ToggleButton open { "Abrir al hacer clic en un pad" };
        std::vector<SoundLibrary::Item> shown; int group = 0; juce::File folder; std::unique_ptr<juce::FileChooser> chooser; juce::uint32 saidAt = 0;
        static void row (juce::Graphics& g, const juce::String& t, int w, int h, bool s, int i) { if (s) g.fillAll (juce::Colour (0xff1f6b65)); else if (i % 2) g.fillAll (juce::Colour (0xff17191c)); g.setColour (juce::Colour (0xffe9dcbf)); g.setFont (juce::FontOptions (14.0f)); g.drawText (t, 8, 0, w - 12, h, juce::Justification::centredLeft); }
        Body()
        {
            groups.setModel (&names); sounds.setModel (this); for (auto* l : { &groups, &sounds }) { l->setRowHeight (22); l->setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff101214)); addAndMakeVisible (l); }
            search.setTextToShowWhenEmpty ("Buscar en toda la libreria...", juce::Colour (0xff8a8c90)); search.onTextChange = [this] { fill(); }; addAndMakeVisible (search);
            title.setFont (juce::FontOptions (17.0f, juce::Font::bold)); title.setColour (juce::Label::textColourId, juce::Colour (0xffffb347)); info.setColour (juce::Label::textColourId, juce::Colour (0xffcfd2d6)); info.setFont (juce::FontOptions (13.0f)); info.setMinimumHorizontalScale (0.6f); addAndMakeVisible (title); addAndMakeVisible (info);
            use.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2f7d3a)); use.onClick = [this] { apply (sounds.getSelectedRow(), true); }; listen.onClick = [this] { apply (sounds.getSelectedRow(), false); }; up.onClick = [this] { folder = folder.getParentDirectory(); fill(); }; other.onClick = [this] { chooser = std::make_unique<juce::FileChooser> ("Carpeta con sonidos", folder.isDirectory() ? folder : juce::File::getSpecialLocation (juce::File::userHomeDirectory)); chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [s = SafePointer<Body> (this)] (const juce::FileChooser& c) { if (s != nullptr && c.getResult().isDirectory()) s->addFolder (c.getResult()); }); };
            open.setToggleState (PadLibraryWindow::onClick(), juce::dontSendNotification); open.onClick = [this] { PadLibraryWindow::onClick() = open.getToggleState(); }; for (auto* b : std::initializer_list<juce::Component*> { &use, &listen, &up, &other, &open }) { addAndMakeVisible (b); b->setWantsKeyboardFocus (false); }
            setSize (620, 420); groups.selectRow (0); fill();
        }
        void aim (PadTarget t) { target = std::move (t); title.setText (target.title, juce::dontSendNotification); open.setToggleState (PadLibraryWindow::onClick(), juce::dontSendNotification); say ("Un clic en un sonido: escucharlo. Doble clic: ponerlo en el pad"); }
        void say (const juce::String& s) { info.setText (s, juce::dontSendNotification); saidAt = juce::Time::getMillisecondCounter(); }
        void tick() { if (target.status && juce::Time::getMillisecondCounter() - saidAt < 40000) if (const auto s = target.status(); s.isNotEmpty() && s != info.getText()) info.setText (s, juce::dontSendNotification); }
        void addFolder (const juce::File& f) { auto& g = SoundLibrary::get().groups; for (size_t i = 0; i < g.size(); ++i) if (g[i].folder == f) { groups.selectRow ((int) i); return; } SoundLibrary::Group n; n.name = "Carpeta: " + f.getFileName(); n.folder = f; g.insert (g.begin(), std::move (n)); groups.updateContent(); group = -1; groups.deselectAllRows(); groups.selectRow (0); }
        void pickGroup (int i) { group = i; auto& g = SoundLibrary::get().groups; if (juce::isPositiveAndBelow (i, (int) g.size())) folder = g[(size_t) i].folder; if (search.getText().isNotEmpty() && folder == juce::File()) search.clear(); fill(); }
        void fill()
        {
            const auto q = search.getText().trim(); auto& g = SoundLibrary::get().groups; shown.clear(); const bool files = folder != juce::File();
            if (files) shown = SoundLibrary::list (folder, q); else if (q.isNotEmpty()) { for (auto& x : g) for (auto& i : x.items) if (shown.size() < 3000 && (i.name + " " + x.name).containsIgnoreCase (q)) { shown.push_back (i); shown.back().name << "   (" << x.name << ")"; } } else if (juce::isPositiveAndBelow (group, (int) g.size())) shown = g[(size_t) group].items;
            up.setVisible (files); resized(); sounds.updateContent(); sounds.deselectAllRows(); sounds.scrollToEnsureRowIsOnscreen (0); sounds.repaint(); if (g.empty()) say ("No encuentro la libreria de la Kingston: elige una carpeta con sonidos");
        }
        int getNumRows() override { return (int) shown.size(); }
        void paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool s) override { if (juce::isPositiveAndBelow (i, (int) shown.size())) row (g, (shown[(size_t) i].folder ? "[ ] " : "") + shown[(size_t) i].name, w, h, s, i); }
        void listBoxItemClicked (int i, const juce::MouseEvent& e) override { if (e.getNumberOfClicks() == 1 && juce::isPositiveAndBelow (i, (int) shown.size()) && ! shown[(size_t) i].folder) apply (i, false); }
        void listBoxItemDoubleClicked (int i, const juce::MouseEvent&) override { apply (i, true); }
        void returnKeyPressed (int i) override { apply (i, true); }
        bool apply (int i, bool put)
        {
            if (! juce::isPositiveAndBelow (i, (int) shown.size()) || target.owner == nullptr) { say ("Elige un sonido de la lista"); return false; } const auto it = shown[(size_t) i]; if (it.folder) { folder = it.file; search.clear(); fill(); return true; }
            std::vector<float> d; double rate = 44100; if (! SoundLibrary::load (it, d, rate)) { say ("No pude leer " + it.name); return false; } const auto name = (it.pack || it.file.hasFileExtension ("k9r") ? it.name.upToFirstOccurrenceOf ("   (", false, false) : it.file.getFileNameWithoutExtension());
            if (! put) { say (name + "   " + juce::String ((double) d.size() / rate, 2) + " s"); if (target.listen) target.listen (std::move (d), rate); return true; }
            auto f = it.file; if (it.pack || ! f.hasFileExtension ("wav"))
            {
                const auto dir = SoundLibrary::documents().getChildFile ("Libreria"); dir.createDirectory(); f = dir.getChildFile (juce::File::createLegalFileName (name).trim() + ".wav"); f.deleteFile(); auto o = std::make_unique<juce::FileOutputStream> (f); if (! o->openedOk()) { say ("No pude guardar " + f.getFullPathName()); return false; }
                float top = 0; for (float x : d) top = juce::jmax (top, std::abs (x)); if (top > 1) for (float& x : d) x /= top; juce::WavAudioFormat w; std::unique_ptr<juce::AudioFormatWriter> wr (w.createWriterFor (o.get(), rate, 1, 16, {}, 0)); if (wr == nullptr) return false; o.release(); const float* ch[1] { d.data() }; wr->writeFromFloatArrays (ch, 1, (int) d.size());
            }
            say (name + "  ->  " + target.title); if (target.put) target.put (f); return true;
        }
        bool choose (const juce::String& gname, const juce::String& name, bool put) { auto& g = SoundLibrary::get().groups; for (int i = 0; i < (int) g.size(); ++i) if (g[(size_t) i].name == gname) { groups.selectRow (i); pickGroup (i); for (int k = 0; k < (int) shown.size(); ++k) if (shown[(size_t) k].name == name) { sounds.selectRow (k); return apply (k, put); } } return false; }
        void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff1c1e22)); }
        void resized() override
        {
            auto r = getLocalBounds().reduced (8); auto top = r.removeFromTop (26); search.setBounds (top.removeFromRight (220)); title.setBounds (top); r.removeFromTop (6); auto low = r.removeFromBottom (28); r.removeFromBottom (4); info.setBounds (r.removeFromBottom (22)); r.removeFromBottom (4);
            use.setBounds (low.removeFromRight (150)); low.removeFromRight (6); listen.setBounds (low.removeFromRight (92)); open.setBounds (low.removeFromLeft (220)); auto left = r.removeFromLeft (190); r.removeFromLeft (6); auto b = left.removeFromBottom (24); other.setBounds (b.removeFromRight (up.isVisible() ? 95 : 190)); up.setBounds (left.getX(), b.getY(), 92, 24); left.removeFromBottom (4); groups.setBounds (left); sounds.setBounds (r);
        }
    };
};
}
