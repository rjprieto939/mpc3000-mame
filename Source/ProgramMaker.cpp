#include "ProgramMaker.h"

#include <cmath>

namespace mpc3000
{
//==============================================================================
bool loadSoundFile (const juce::File& f, MpcSound& out, bool normalize, double maxSeconds, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr || r->sampleRate <= 0)
    {
        error = "No pude leer " + f.getFileName() + " (usa WAV, MP3, AIFF, FLAC u OGG).";
        return false;
    }
    const auto maxIn = (juce::int64) (r->sampleRate * maxSeconds);
    const int nIn = (int) std::min (r->lengthInSamples, maxIn);
    if (nIn <= 0) { error = f.getFileName() + " esta vacio."; return false; }

    juce::AudioBuffer<float> buf ((int) std::max (1u, r->numChannels), nIn);
    r->read (&buf, 0, nIn, 0, true, true);

    // a mono
    std::vector<float> mono ((size_t) nIn, 0.0f);
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
    {
        const float* src = buf.getReadPointer (ch);
        for (int i = 0; i < nIn; ++i) mono[(size_t) i] += src[i] / (float) buf.getNumChannels();
    }

    // a 44,1 kHz
    std::vector<float> rs;
    const double ratio = r->sampleRate / 44100.0;
    if (std::abs (ratio - 1.0) < 1e-6)
        rs = std::move (mono);
    else
    {
        const int nOut = (int) std::floor (nIn / ratio);
        rs.assign ((size_t) std::max (1, nOut), 0.0f);
        mono.resize (mono.size() + 64, 0.0f);   // cola para el interpolador
        juce::WindowedSincInterpolator interp;
        interp.process (ratio, mono.data(), rs.data(), (int) rs.size());
    }

    float peak = 0.0f;
    for (auto v : rs) peak = std::max (peak, std::abs (v));
    const float gain = (normalize && peak > 1e-4f) ? 0.966f / peak : 1.0f;   // -0,3 dB
    out.pcm.resize (rs.size());
    for (size_t i = 0; i < rs.size(); ++i)
        out.pcm[i] = (int16_t) juce::jlimit (-32768, 32767, (int) std::lround (rs[i] * gain * 32767.0f));
    out.name = MpcDisk::cleanName (f.getFileNameWithoutExtension());
    return true;
}

//==============================================================================
class ProgramMakerComponent::PadSlot final : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    PadSlot (ProgramMakerComponent& o, int indexInBank) : owner (o), index (indexInBank) {}

    int pad() const { return owner.bank * 16 + index; }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (3.0f);
        const auto& f = owner.files[(size_t) pad()];
        g.setColour (dragOver ? juce::Colour (0xff6b7f96) : f.existsAsFile() ? juce::Colour (0xff4b5a48) : juce::Colour (0xff3b3e42));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        g.setColour (juce::Colour (0xffe8e4da));
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        const auto label = juce::String::charToString ('A' + owner.bank) + juce::String (index + 1).paddedLeft ('0', 2);
        g.drawText (label + "   nota " + juce::String (MpcDisk::noteForPad (pad())), r.reduced (6, 4).removeFromTop (16), juce::Justification::topLeft);
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (f.existsAsFile() ? juce::Colours::white : juce::Colours::white.withAlpha (0.45f));
        g.drawFittedText (f.existsAsFile() ? MpcDisk::cleanName (f.getFileNameWithoutExtension()) + "\n" + f.getFileName()
                                           : juce::String::fromUTF8 ("arrastra aquí\no haz clic"),
                          r.reduced (6, 6).withTrimmedTop (16).toNearestInt(), juce::Justification::centredLeft, 3);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && owner.files[(size_t) pad()] != juce::File())
        {
            juce::PopupMenu m;
            m.addItem (1, "Quitar el sonido de este pad");
            m.showMenuAsync (juce::PopupMenu::Options(), [this] (int r) { if (r == 1) owner.assign (pad(), {}); });
            return;
        }
        owner.chooser = std::make_unique<juce::FileChooser> ("Sonido para el pad", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                             "*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg");
        owner.chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                    [this] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) owner.assign (pad(), fc.getResult()); });
    }

    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& fs, int, int) override
    {
        dragOver = false;
        juce::Array<juce::File> list;
        for (auto& s : fs) list.add (juce::File (s));
        owner.addMany (list, pad());   // varios archivos: este pad y los siguientes
    }

private:
    ProgramMakerComponent& owner;
    int index;
    bool dragOver = false;
};

//==============================================================================
ProgramMakerComponent::ProgramMakerComponent (WriteFn onWrite) : writeFn (std::move (onWrite))
{
    title.setText ("Crear un programa de la MPC3000 con tus sonidos", juce::dontSendNotification);
    title.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    addAndMakeVisible (title);
    help.setText (juce::String::fromUTF8 ("Arrastra archivos WAV o MP3 a los pads (o haz clic en un pad). Varios archivos a la vez llenan los pads "
                  "siguientes. Al crear, se guardan en el disco duro SCSI de la MPC y la máquina se reinicia con el disco puesto."),
                  juce::dontSendNotification);
    help.setFont (juce::FontOptions (12.5f));
    addAndMakeVisible (help);

    nameLabel.setText ("Nombre del programa:", juce::dontSendNotification);
    addAndMakeVisible (nameLabel);
    nameEditor.setText ("MI_KIT");
    nameEditor.setInputRestrictions (16);
    addAndMakeVisible (nameEditor);

    for (int b = 0; b < 4; ++b)
    {
        auto& bt = bankButtons[(size_t) b];
        bt.setButtonText ("Banco " + juce::String::charToString ('A' + b));
        bt.setClickingTogglesState (true);
        bt.setRadioGroupId (77);
        bt.onClick = [this, b] { showBank (b); };
        addAndMakeVisible (bt);
    }
    bankButtons[0].setToggleState (true, juce::dontSendNotification);

    for (int i = 0; i < 16; ++i)
    {
        slots.push_back (std::make_unique<PadSlot> (*this, i));
        addAndMakeVisible (*slots.back());
    }

    addButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Sonidos para los pads", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                       "*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                              [this] (const juce::FileChooser& fc) { addMany (fc.getResults(), bank * 16); });
    };
    clearButton.onClick = [this] { for (auto& f : files) f = juce::File(); refreshSlots(); };
    createButton.onClick = [this] { create(); };
    normalizeToggle.setToggleState (true, juce::dontSendNotification);
    startupToggle.setToggleState (true, juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*> { &addButton, &clearButton, &createButton, &normalizeToggle, &startupToggle, &status })
        addAndMakeVisible (c);
    status.setFont (juce::FontOptions (13.0f));
    setSize (640, 640);
}

bool ProgramMakerComponent::isAudio (const juce::File& f)
{
    return f.hasFileExtension ("wav;mp3;aif;aiff;flac;ogg");
}

void ProgramMakerComponent::showBank (int b) { bank = b; refreshSlots(); }
void ProgramMakerComponent::refreshSlots() { for (auto& s : slots) s->repaint(); }

void ProgramMakerComponent::assign (int pad, const juce::File& f)
{
    files[(size_t) pad] = f;
    refreshSlots();
}

void ProgramMakerComponent::addMany (const juce::Array<juce::File>& in, int startPad)
{
    juce::Array<juce::File> list;
    for (auto& f : in)
    {
        if (f.isDirectory())
        {
            auto children = f.findChildFiles (juce::File::findFiles, false);
            children.sort();
            for (auto& c : children) if (isAudio (c)) list.add (c);
        }
        else if (isAudio (f))
            list.add (f);
    }
    int pad = startPad;
    for (auto& f : list)
    {
        if (pad >= 64) break;
        files[(size_t) pad++] = f;
    }
    if (pad > 0 && (pad - 1) / 16 != bank)
    {
        bank = (pad - 1) / 16;
        bankButtons[(size_t) bank].setToggleState (true, juce::dontSendNotification);
    }
    refreshSlots();
}

void ProgramMakerComponent::filesDropped (const juce::StringArray& fs, int, int)
{
    juce::Array<juce::File> list;
    for (auto& s : fs) list.add (juce::File (s));
    addMany (list, bank * 16);
}

void ProgramMakerComponent::create()
{
    MpcProgram p;
    p.name = MpcDisk::cleanName (nameEditor.getText());
    juce::Array<juce::File> unique;
    for (int pad = 0; pad < 64; ++pad)
    {
        const auto& f = files[(size_t) pad];
        if (! f.existsAsFile()) continue;
        int idx = unique.indexOf (f);
        if (idx < 0)
        {
            MpcSound s;
            juce::String err;
            if (! loadSoundFile (f, s, normalizeToggle.getToggleState(), 60.0, err))
            {
                status.setText (err, juce::dontSendNotification);
                return;
            }
            unique.add (f);
            p.sounds.push_back (std::move (s));
            idx = unique.size() - 1;
        }
        p.pads.push_back ({ pad, idx });
    }
    if (p.sounds.empty())
    {
        status.setText ("Pon al menos un sonido en un pad.", juce::dontSendNotification);
        return;
    }
    status.setText ("Creando...", juce::dontSendNotification);
    status.setText (writeFn (p, startupToggle.getToggleState()), juce::dontSendNotification);
}

void ProgramMakerComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff26282b));
}

void ProgramMakerComponent::resized()
{
    auto r = getLocalBounds().reduced (14);
    title.setBounds (r.removeFromTop (26));
    help.setBounds (r.removeFromTop (44));
    auto row = r.removeFromTop (28);
    nameLabel.setBounds (row.removeFromLeft (150));
    nameEditor.setBounds (row.removeFromLeft (200));
    r.removeFromTop (8);
    row = r.removeFromTop (28);
    for (auto& b : bankButtons) { b.setBounds (row.removeFromLeft (90)); row.removeFromLeft (6); }
    r.removeFromTop (8);

    auto bottom = r.removeFromBottom (110);
    // pads como en la MPC: 13-16 arriba, 1-4 abajo
    const int w = r.getWidth() / 4, h = r.getHeight() / 4;
    for (int i = 0; i < 16; ++i)
    {
        const int col = i % 4, rowIdx = 3 - i / 4;
        slots[(size_t) i]->setBounds (r.getX() + col * w, r.getY() + rowIdx * h, w, h);
    }
    bottom.removeFromTop (8);
    auto b1 = bottom.removeFromTop (28);
    addButton.setBounds (b1.removeFromLeft (190)); b1.removeFromLeft (6);
    clearButton.setBounds (b1.removeFromLeft (80)); b1.removeFromLeft (12);
    normalizeToggle.setBounds (b1.removeFromLeft (170));
    bottom.removeFromTop (4);
    startupToggle.setBounds (bottom.removeFromTop (24));
    auto b2 = bottom.removeFromTop (30);
    createButton.setBounds (b2.removeFromLeft (260));
    b2.removeFromLeft (10);
    status.setBounds (b2);
}

//==============================================================================
ProgramMakerWindow::ProgramMakerWindow (ProgramMakerComponent::WriteFn onWrite)
    : juce::DocumentWindow ("Crear programa (WAV / MP3)", juce::Colour (0xff26282b), juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new ProgramMakerComponent (std::move (onWrite)), true);
    setResizable (true, false);
    centreWithSize (getWidth(), getHeight());
}

} // namespace mpc3000
