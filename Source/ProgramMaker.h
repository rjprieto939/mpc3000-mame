// MPC3000 Studio - ventana para crear programas de la MPC3000 con archivos WAV, MP3, AIFF, FLAC u OGG.
// Cada pad recibe un archivo (arrastrar y soltar o clic); al crear, los sonidos se convierten a 16 bits
// mono a 44,1 kHz y se escriben con el programa en el disco duro SCSI de la maquina (MpcDisk).
#pragma once

#include "MpcDisk.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

namespace mpc3000
{
// Lee un archivo de audio y lo deja en mono, 44,1 kHz, 16 bits. maxSeconds limita la duracion.
bool loadSoundFile (const juce::File& f, MpcSound& out, bool normalize, double maxSeconds, juce::String& error);

class ProgramMakerComponent final : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    // onWrite: se llama con la imagen a escribir; devuelve el mensaje para la barra de estado.
    using WriteFn = std::function<juce::String (const MpcProgram&, bool startup)>;
    explicit ProgramMakerComponent (WriteFn onWrite);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    class PadSlot;
    void showBank (int b);
    void assign (int pad, const juce::File& f);
    void addMany (const juce::Array<juce::File>& files, int startPad);
    void create();
    void refreshSlots();
    static bool isAudio (const juce::File& f);

    WriteFn writeFn;
    juce::Label title, nameLabel, status, help;
    juce::TextEditor nameEditor;
    std::array<juce::TextButton, 4> bankButtons;
    juce::TextButton addButton { juce::String::fromUTF8 ("Añadir varios archivos...") }, clearButton { "Vaciar" }, createButton { "Crear programa en el disco SCSI" };
    juce::ToggleButton normalizeToggle { "Normalizar volumen" }, startupToggle { "Cargar solo al encender la MPC (STARTUP)" };
    std::vector<std::unique_ptr<PadSlot>> slots;
    std::array<juce::File, 64> files;
    int bank = 0;
    std::unique_ptr<juce::FileChooser> chooser;
};

class ProgramMakerWindow final : public juce::DocumentWindow
{
public:
    explicit ProgramMakerWindow (ProgramMakerComponent::WriteFn onWrite);
    void closeButtonPressed() override { setVisible (false); }
};

} // namespace mpc3000
