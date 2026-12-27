// MPC3000 Studio - interfaz con la distribucion de la caja original: pantalla de 240x64 en su
// marco, 16 pads de goma, rueda Data Entry, slider Note Variation, perillas, botones con LED.
// La marca es propia (no se copian logotipos ni firmas).
#pragma once

#include "PluginProcessor.h"
#include "ProgramMaker.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace mpc3000
{
// Coordenadas de diseno: 850 x 790 puntos (la caja completa, vista desde arriba).
inline constexpr float kDesignW = 850.0f, kDesignH = 790.0f;

//==============================================================================
class LcdComponent final : public juce::Component, private juce::Timer
{
public:
    explicit LcdComponent (MPC3000AudioProcessor& p);
    void paint (juce::Graphics&) override;
    void setContrast (float c) { contrast = c; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override { if (onClick && ! e.mods.isPopupMenu()) onClick(); }
    std::function<void()> onClick;

private:
    void timerCallback() override;
    MPC3000AudioProcessor& proc;
    LcdFrame frame, shown;
    float contrast = 0.6f;
};

//==============================================================================
class PadComponent final : public juce::Component
{
public:
    PadComponent (MPC3000PanelController& c, int padIndex);
    std::function<void (int)> onLibrary;                         // un clic abre la libreria de sonidos
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void flash (int velocity);
    void decay();

private:
    MPC3000PanelController& ctl;
    int pad;
    float glow = 0;
    bool pressed = false;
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
    static constexpr float kStep = juce::MathConstants<float>::twoPi / 48.0f;
};

//==============================================================================
// Slider Note Variation con su capuchon beige y escala 0-10
class NoteVariationSlider final : public juce::Component
{
public:
    explicit NoteVariationSlider (MPC3000PanelController& c) : ctl (c) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    juce::Rectangle<float> track() const;
    MPC3000PanelController& ctl;
};

//==============================================================================
// Perilla giratoria (STEREO VOLUME, RECORD LEVEL, DISPLAY CONTRAST)
class KnobComponent final : public juce::Component
{
public:
    enum class Style { Volume, Record, Contrast };
    KnobComponent (Style s, float initial, std::function<void (float)> onChange);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { startValue = value; }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void set (float v);
    Style style;
    float value, startValue = 0;
    std::function<void (float)> changed;
};

//==============================================================================
class PanelButton final : public juce::Component
{
public:
    enum class Style { Beige, Dark, Red, BeigeLarge };
    PanelButton (MPC3000PanelController& c, Button id, Style s, juce::String faceLabel = {});
    // Con el raton no se pueden pulsar dos teclas a la vez: REC, OVER DUB y ERASE se quedan
    // pulsadas al hacer clic (se ven hundidas) hasta pulsar la siguiente tecla o volver a hacer clic.
    // Asi REC y luego PLAY hace lo mismo que mantener REC y pulsar PLAY en la maquina.
    void setLatchSlot (PanelButton** slot) noexcept { latchSlot = slot; }
    bool isLatchable() const noexcept { return button == Button::Rec || button == Button::Overdub || button == Button::Erase; }
    void releaseLatch();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    Button id() const noexcept { return button; }
    void setVisualDown (bool d) { if (d != down) { down = d; repaint(); } }

private:
    MPC3000PanelController& ctl;
    Button button;
    Style style;
    juce::String face;
    bool down = false;
    PanelButton** latchSlot = nullptr;
};

//==============================================================================
class LedDot final : public juce::Component
{
public:
    explicit LedDot (int ledIndex, bool green = false) : led (ledIndex), isGreen (green) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override;
    void set (bool on) { if (on != lit) { lit = on; repaint(); } }
    const int led;   // -1 = metronomo

private:
    bool isGreen;
    bool lit = false;
};

//==============================================================================
// Lee los LEDs (atomicos del motor) a 30 Hz.
class LEDStateManager final : private juce::Timer
{
public:
    LEDStateManager (MPC3000AudioProcessor& p, std::vector<LedDot*> leds);
    ~LEDStateManager() override { stopTimer(); }

private:
    void timerCallback() override;
    MPC3000AudioProcessor& proc;
    std::vector<LedDot*> leds;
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
    void showCoreMenu();
    void toggleBigLcd();
    bool bigLcdOpen() const { return bigLcd != nullptr; }

private:
    struct Placed { juce::Component* comp; juce::Rectangle<float> r; };

    void timerCallback() override;
    PanelButton& addButton (Button b, PanelButton::Style s, float cx, float cy, float w, float h, juce::String face = {});
    LedDot& addLed (int led, float cx, float cy, bool green = false);
    void place (juce::Component& c, juce::Rectangle<float> designRect);
    void renderArt (juce::Graphics&, float scale);
    juce::Rectangle<int> toScreen (juce::Rectangle<float> r) const;
    float scale() const { return (float) getWidth() / kDesignW; }

    MPC3000AudioProcessor& proc;
    LcdComponent lcd;
    std::unique_ptr<juce::DocumentWindow> bigLcd;
    DataWheelComponent wheel;
    NoteVariationSlider variation;
    std::unique_ptr<KnobComponent> volumeKnob, recordKnob, contrastKnob;
    std::vector<std::unique_ptr<PanelButton>> buttons;
    std::vector<std::unique_ptr<PadComponent>> pads;
    std::vector<std::unique_ptr<LedDot>> leds;
    std::vector<Placed> placed;
    std::unique_ptr<LEDStateManager> ledManager;
    juce::TextButton coreButton;
    PanelButton* latchedButton = nullptr;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<ProgramMakerWindow> programMaker;
    juce::String lastNews; juce::uint32 newsUntil = 0;
    void announce (const juce::String& t) { coreMessage = t; newsUntil = juce::Time::getMillisecondCounter() + 9000; }
    juce::String coreMessage;
    juce::Image artCache;
    int lastBank = -1;
    uint32_t seenHits = 0;
    std::vector<std::pair<int, int>> heldKeys;   // (tecla, pad o 100+boton)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MPC3000Editor)
};

// Panel + barra Studio Bridge (lo que devuelve createEditor)
juce::AudioProcessorEditor* makeMpcEditor (MPC3000AudioProcessor&);
} // namespace mpc3000
