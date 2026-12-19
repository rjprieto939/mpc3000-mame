// MPC3000 Studio - interfaz: pantalla de 240x64, 16 pads, rueda Data Entry, slider Note Variation,
// botones con LED y el gestor de LEDs.
#pragma once

#include "PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace mpc3000
{
//==============================================================================
class MPC3000LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    MPC3000LookAndFeel();
    static juce::Colour chassis()   { return juce::Colour (0xffb9b7ae); }
    static juce::Colour chassisDk() { return juce::Colour (0xff8f8d85); }
    static juce::Colour ink()       { return juce::Colour (0xff2b2b2b); }
    static juce::Colour padRubber() { return juce::Colour (0xff6f6f6c); }
    static juce::Colour ledRed()    { return juce::Colour (0xffff3b2e); }
    static juce::Colour ledGreen()  { return juce::Colour (0xff59ff5a); }
};

//==============================================================================
class LcdComponent final : public juce::Component, private juce::Timer
{
public:
    explicit LcdComponent (MPC3000AudioProcessor& p);
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    MPC3000AudioProcessor& proc;
    LcdFrame frame, shown;
};

//==============================================================================
class PadComponent final : public juce::Component
{
public:
    PadComponent (MPC3000PanelController& c, int padIndex);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void flash (int velocity);   // respuesta visual (tambien para MIDI)
    void decay();

private:
    MPC3000PanelController& ctl;
    int pad;
    float glow = 0;
    juce::Point<float> downPos;
};

//==============================================================================
class DataWheelComponent final : public juce::Component
{
public:
    explicit DataWheelComponent (MPC3000PanelController& c) : ctl (c) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void addAngle (float radians);
    MPC3000PanelController& ctl;
    float angle = 0, lastMouseAngle = 0, accum = 0, wheelAccum = 0;
    static constexpr float kStep = juce::MathConstants<float>::twoPi / 48.0f;   // 48 pasos por vuelta
};

//==============================================================================
class NoteVariationSlider final : public juce::Component
{
public:
    explicit NoteVariationSlider (MPC3000PanelController& c);
    void resized() override { slider.setBounds (getLocalBounds()); }

private:
    MPC3000PanelController& ctl;
    juce::Slider slider { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
};

//==============================================================================
class PanelButton final : public juce::Component
{
public:
    PanelButton (MPC3000PanelController& c, Button id, int ledIndex = -1, bool large = false);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void setLed (bool on) { if (on != ledOn) { ledOn = on; repaint(); } }
    int led() const noexcept { return ledIndex; }
    Button id() const noexcept { return button; }

private:
    MPC3000PanelController& ctl;
    Button button;
    int ledIndex;
    bool large, ledOn = false, down = false;
};

//==============================================================================
// Lee los LEDs (atomicos del motor) a 30 Hz y actualiza botones y el piloto del metronomo.
class LEDStateManager final : private juce::Timer
{
public:
    LEDStateManager (MPC3000AudioProcessor& p, std::vector<PanelButton*> buttons, std::function<void (bool)> beatLed);
    ~LEDStateManager() override { stopTimer(); }

private:
    void timerCallback() override;
    MPC3000AudioProcessor& proc;
    std::vector<PanelButton*> buttons;
    std::function<void (bool)> onBeat;
};

//==============================================================================
class MPC3000Editor final : public juce::AudioProcessorEditor,
                            private juce::Timer
{
public:
    explicit MPC3000Editor (MPC3000AudioProcessor&);
    ~MPC3000Editor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

private:
    void timerCallback() override;
    PanelButton& addButton (Button b, int led = -1, bool large = false);
    juce::Rectangle<int> scaled (float x, float y, float w, float h) const;

    MPC3000AudioProcessor& proc;
    MPC3000LookAndFeel lnf;
    LcdComponent lcd;
    DataWheelComponent wheel;
    NoteVariationSlider variation;
    std::vector<std::unique_ptr<PanelButton>> buttons;
    std::vector<std::unique_ptr<PadComponent>> pads;
    std::unique_ptr<LEDStateManager> ledManager;
    bool beatLedOn = false;
    int lastBank = -1;

    // teclas del ordenador pulsadas -> pad / boton (para soltar al levantar la tecla)
    std::vector<std::pair<int, int>> heldKeys;   // (keyCode, pad o 100+boton)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MPC3000Editor)
};

} // namespace mpc3000
