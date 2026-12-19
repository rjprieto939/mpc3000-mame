#include "PluginEditor.h"

#include <cmath>

namespace mpc3000
{
namespace
{
    constexpr float kDesignW = 1200.0f, kDesignH = 760.0f;

    // Teclado del ordenador -> pads (filas de arriba abajo, como la rejilla de 4x4)
    struct PadKey { int key; int pad; };
    constexpr PadKey kPadKeys[] = {
        { '1', 12 }, { '2', 13 }, { '3', 14 }, { '4', 15 },
        { 'Q', 8 },  { 'W', 9 },  { 'E', 10 }, { 'R', 11 },
        { 'A', 4 },  { 'S', 5 },  { 'D', 6 },  { 'F', 7 },
        { 'Z', 0 },  { 'X', 1 },  { 'C', 2 },  { 'V', 3 },
    };
}

//==============================================================================
MPC3000LookAndFeel::MPC3000LookAndFeel()
{
    setColour (juce::Slider::thumbColourId, juce::Colour (0xff3a3a3a));
    setColour (juce::Slider::trackColourId, juce::Colour (0xff222222));
    setColour (juce::Slider::backgroundColourId, juce::Colour (0xff222222));
}

//==============================================================================
LcdComponent::LcdComponent (MPC3000AudioProcessor& p) : proc (p)
{
    setOpaque (true);
    startTimerHz (30);
}

void LcdComponent::timerCallback()
{
    proc.renderScreen (frame);
    if (frame.bits != shown.bits)
    {
        shown = frame;
        repaint();
    }
}

void LcdComponent::paint (juce::Graphics& g)
{
    // LC7981 en negativo: fondo azul con retroiluminacion y puntos claros (colores de la MPC3000)
    const auto bg = juce::Colour (26, 84, 196), dot = juce::Colour (228, 240, 253), off = juce::Colour (34, 98, 212);
    g.fillAll (bg);
    const float cw = (float) getWidth() / kLcdWidth, ch = (float) getHeight() / kLcdHeight;
    const float gap = std::max (0.0f, std::min (cw, ch) * 0.07f);
    for (int y = 0; y < kLcdHeight; ++y)
        for (int x = 0; x < kLcdWidth; ++x)
        {
            // los puntos encendidos se tocan (como en el cristal real); asi el video inverso se lee bien
            if (shown.get (x, y)) { g.setColour (dot); g.fillRect (x * cw, y * ch, cw + 0.6f, ch + 0.6f); }
            else                  { g.setColour (off); g.fillRect (x * cw, y * ch, cw - gap, ch - gap); }
        }
}

//==============================================================================
PadComponent::PadComponent (MPC3000PanelController& c, int padIndex) : ctl (c), pad (padIndex)
{
    setRepaintsOnMouseActivity (false);
}

void PadComponent::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (3.0f);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.translated (2.0f, 3.0f), 6.0f);
    juce::ColourGradient grad (MPC3000LookAndFeel::padRubber().brighter (0.25f), r.getX(), r.getY(),
                               MPC3000LookAndFeel::padRubber().darker (0.3f), r.getX(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, 6.0f);
    if (glow > 0.01f)
    {
        g.setColour (juce::Colour (0xffffd27a).withAlpha (glow * 0.7f));
        g.fillRoundedRectangle (r, 6.0f);
    }
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawRoundedRectangle (r, 6.0f, 1.2f);
    g.setColour (juce::Colours::white.withAlpha (0.75f));
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    const char bankChar = char ('A' + ctl.currentBank());
    g.drawText (juce::String::charToString (bankChar) + juce::String (pad + 1).paddedLeft ('0', 2),
                r.reduced (6.0f).toNearestInt(), juce::Justification::bottomLeft);
}

void PadComponent::mouseDown (const juce::MouseEvent& e)
{
    // Velocidad segun donde se golpea: centro = fuerte, borde = suave (radial)
    const auto c = getLocalBounds().toFloat().getCentre();
    const float maxR = std::hypot (getWidth() * 0.5f, getHeight() * 0.5f);
    const float dist = e.position.getDistanceFrom (c) / maxR;
    const float v = juce::jlimit (0.05f, 1.0f, 1.0f - dist * 0.95f);
    downPos = e.position;
    ctl.padDown (pad, v);
    flash (int (v * 127));
}

void PadComponent::mouseDrag (const juce::MouseEvent& e)
{
    // Mantener y arrastrar hacia abajo = presion (aftertouch)
    const float p = juce::jlimit (0.0f, 1.0f, (e.position.y - downPos.y) / (getHeight() * 0.6f));
    ctl.padPressure (pad, p);
}

void PadComponent::mouseUp (const juce::MouseEvent&) { ctl.padUp (pad); }

void PadComponent::flash (int velocity)
{
    glow = juce::jlimit (0.2f, 1.0f, velocity / 127.0f);
    repaint();
}

void PadComponent::decay()
{
    if (glow > 0.01f)
    {
        glow *= ctl.padHeld (pad) ? 0.97f : 0.78f;
        repaint();
    }
}

//==============================================================================
void DataWheelComponent::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (4.0f);
    r.removeFromBottom (16.0f);   // sitio para la etiqueta
    const float d = std::min (r.getWidth(), r.getHeight());
    const auto c = r.getCentre();
    const auto disc = juce::Rectangle<float> (d, d).withCentre (c);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (disc.translated (2.0f, 4.0f));
    juce::ColourGradient grad (juce::Colour (0xff4a4a4a), disc.getX(), disc.getY(), juce::Colour (0xff1c1c1c), disc.getRight(), disc.getBottom(), false);
    g.setGradientFill (grad);
    g.fillEllipse (disc);
    // estrias
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    for (int i = 0; i < 48; ++i)
    {
        const float a = angle + i * kStep;
        g.drawLine (c.x + std::cos (a) * d * 0.40f, c.y + std::sin (a) * d * 0.40f,
                    c.x + std::cos (a) * d * 0.49f, c.y + std::sin (a) * d * 0.49f, 1.0f);
    }
    // hoyuelo para el dedo
    const auto dimple = juce::Point<float> (c.x + std::cos (angle) * d * 0.28f, c.y + std::sin (angle) * d * 0.28f);
    g.setColour (juce::Colour (0xff111111));
    g.fillEllipse (juce::Rectangle<float> (d * 0.16f, d * 0.16f).withCentre (dimple));
    g.setColour (MPC3000LookAndFeel::ink());
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("DATA ENTRY", getLocalBounds().removeFromBottom (14), juce::Justification::centred);
}

void DataWheelComponent::mouseDown (const juce::MouseEvent& e)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    lastMouseAngle = std::atan2 (e.position.y - c.y, e.position.x - c.x);
}

void DataWheelComponent::mouseDrag (const juce::MouseEvent& e)
{
    // Giro circular alrededor del centro; si se arrastra en vertical cerca del centro, tambien vale.
    const auto c = getLocalBounds().toFloat().getCentre();
    const float a = std::atan2 (e.position.y - c.y, e.position.x - c.x);
    float da = a - lastMouseAngle;
    if (da > juce::MathConstants<float>::pi)  da -= juce::MathConstants<float>::twoPi;
    if (da < -juce::MathConstants<float>::pi) da += juce::MathConstants<float>::twoPi;
    lastMouseAngle = a;
    if (e.position.getDistanceFrom (c) < getWidth() * 0.12f)
        da = 0.0f;   // muy cerca del centro el angulo salta: se ignora
    addAngle (da);
}

void DataWheelComponent::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    wheelAccum += w.deltaY * 8.0f;
    const int steps = (int) wheelAccum;
    if (steps != 0)
    {
        wheelAccum -= (float) steps;
        addAngle (steps * kStep);
    }
}

void DataWheelComponent::addAngle (float radians)
{
    angle += radians;
    accum += radians;
    const int steps = (int) (accum / kStep);
    if (steps != 0)
    {
        accum -= steps * kStep;
        ctl.wheel (steps);
    }
    repaint();
}

//==============================================================================
NoteVariationSlider::NoteVariationSlider (MPC3000PanelController& c) : ctl (c)
{
    slider.setRange (0.0, 127.0, 1.0);
    slider.setValue (ctl.sliderValue(), juce::dontSendNotification);
    slider.onValueChange = [this] { ctl.slider ((int) slider.getValue()); };
    addAndMakeVisible (slider);
}

//==============================================================================
PanelButton::PanelButton (MPC3000PanelController& c, Button b, int led, bool big)
    : ctl (c), button (b), ledIndex (led), large (big)
{
}

void PanelButton::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    auto label = r.removeFromTop (r.getHeight() * 0.36f);
    auto cap = r.reduced (r.getWidth() * 0.12f, 2.0f);
    if (down) cap = cap.translated (0.0f, 1.5f);

    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (cap.translated (1.0f, down ? 1.0f : 2.5f), 3.0f);
    g.setColour (large ? juce::Colour (0xff5d5d5a) : juce::Colour (0xff7d7c77));
    g.fillRoundedRectangle (cap, 3.0f);
    g.setColour (juce::Colours::white.withAlpha (0.18f));
    g.drawLine (cap.getX() + 3, cap.getY() + 1, cap.getRight() - 3, cap.getY() + 1, 1.0f);

    if (ledIndex >= 0)
    {
        const auto ledR = juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ cap.getCentreX(), cap.getCentreY() });
        const auto col = button == Button::Play ? MPC3000LookAndFeel::ledGreen() : MPC3000LookAndFeel::ledRed();
        if (ledOn)
        {
            g.setColour (col.withAlpha (0.35f));
            g.fillEllipse (ledR.expanded (4.0f));
        }
        g.setColour (ledOn ? col : col.darker (0.85f).withSaturation (0.4f));
        g.fillEllipse (ledR);
    }

    g.setColour (MPC3000LookAndFeel::ink());
    g.setFont (juce::FontOptions (juce::jmin (11.0f, label.getHeight() * 0.95f), juce::Font::bold));
    g.drawFittedText (juce::String (std::string (info (button).label)), label.toNearestInt(), juce::Justification::centredBottom, 2, 0.7f);
}

void PanelButton::mouseDown (const juce::MouseEvent&) { down = true; ctl.buttonDown (button); repaint(); }
void PanelButton::mouseUp (const juce::MouseEvent&)   { down = false; ctl.buttonUp (button); repaint(); }

//==============================================================================
LEDStateManager::LEDStateManager (MPC3000AudioProcessor& p, std::vector<PanelButton*> b, std::function<void (bool)> beat)
    : proc (p), buttons (std::move (b)), onBeat (std::move (beat))
{
    startTimerHz (30);
}

void LEDStateManager::timerCallback()
{
    const uint16_t leds = proc.controller.getLeds();
    for (auto* b : buttons)
        if (b->led() >= 0)
            b->setLed ((leds >> b->led()) & 1u);
    // piloto del metronomo: encendido el primer octavo de cada negra (96 PPQN)
    const float ph = proc.beatPhase();
    onBeat (ph >= 0.0f && ph < 0.125f);
}

//==============================================================================
MPC3000Editor::MPC3000Editor (MPC3000AudioProcessor& p)
    : AudioProcessorEditor (p), proc (p), lcd (p), wheel (p.controller), variation (p.controller)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (lcd);
    addAndMakeVisible (wheel);
    addAndMakeVisible (variation);

    for (int i = 0; i < kPadsPerBank; ++i)
    {
        pads.push_back (std::make_unique<PadComponent> (p.controller, i));
        addAndMakeVisible (*pads.back());
    }

    auto L = [] (Led l) { return static_cast<int> (l); };
    // pads: modos y bancos
    addButton (Button::FullLevel, L (Led::FullLevel));
    addButton (Button::SixteenLevels, L (Led::SixteenLevels));
    addButton (Button::After, L (Led::After));
    addButton (Button::Assign);
    addButton (Button::PadBank, L (Led::BankA));
    // F1-F4
    for (auto b : { Button::Soft1, Button::Soft2, Button::Soft3, Button::Soft4 }) addButton (b);
    // modos
    for (auto b : { Button::MainScreen, Button::SeqEdit, Button::StepEdit, Button::Song, Button::ProgramSounds,
                    Button::MixerEffects, Button::Disk, Button::Midi, Button::TempoSync, Button::Other,
                    Button::Erase, Button::TimingCorrect, Button::TapTempo, Button::Help })
        addButton (b);
    addButton (Button::EditLoop, L (Led::EditLoop));
    addButton (Button::SimulSeq, L (Led::SimulSeq));
    addButton (Button::Transpose, L (Led::Transpose));
    addButton (Button::AutoPunch, L (Led::AutoPunch));
    addButton (Button::CountIn, L (Led::CountIn));
    addButton (Button::WaitFor, L (Led::WaitFor));
    // teclado numerico y cursores
    for (auto b : { Button::Num7, Button::Num8, Button::Num9, Button::Num4, Button::Num5, Button::Num6,
                    Button::Num1, Button::Num2, Button::Num3, Button::Num0, Button::Dot, Button::Enter,
                    Button::Minus, Button::Plus, Button::Left, Button::Up, Button::Down, Button::Right })
        addButton (b);
    // transporte
    for (auto b : { Button::RewindBar, Button::RewindStep, Button::ForwardStep, Button::ForwardBar, Button::Locate })
        addButton (b, -1, true);
    addButton (Button::Rec, L (Led::Rec), true);
    addButton (Button::Overdub, L (Led::Overdub), true);
    addButton (Button::Stop, -1, true);
    addButton (Button::Play, L (Led::Play), true);
    addButton (Button::PlayStart, -1, true);
    addButton (Button::Shift);

    std::vector<PanelButton*> raw;
    for (auto& b : buttons) raw.push_back (b.get());
    ledManager = std::make_unique<LEDStateManager> (proc, raw, [this] (bool on)
    {
        if (on != beatLedOn) { beatLedOn = on; repaint (scaled (996, 440, 30, 30)); }
    });

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio (kDesignW / kDesignH);
    setResizeLimits (840, 532, 1800, 1140);
    setSize ((int) kDesignW, (int) kDesignH);
    startTimerHz (40);
}

MPC3000Editor::~MPC3000Editor()
{
    ledManager.reset();
    setLookAndFeel (nullptr);
}

PanelButton& MPC3000Editor::addButton (Button b, int led, bool large)
{
    buttons.push_back (std::make_unique<PanelButton> (proc.controller, b, led, large));
    addAndMakeVisible (*buttons.back());
    return *buttons.back();
}

juce::Rectangle<int> MPC3000Editor::scaled (float x, float y, float w, float h) const
{
    const float s = (float) getWidth() / kDesignW;
    return juce::Rectangle<float> (x * s, y * s, w * s, h * s).toNearestInt();
}

void MPC3000Editor::timerCallback()
{
    // destello de los pads tambien cuando el golpe viene del MIDI
    static uint32_t seen = 0;
    const auto serial = proc.hitSerial();
    if (serial != seen)
    {
        seen = serial;
        const int pad = proc.lastHitPad();
        if (pad / kPadsPerBank == proc.controller.currentBank())
            pads[(size_t) (pad % kPadsPerBank)]->flash (proc.lastHitVelocity());
    }
    for (auto& p : pads) p->decay();
    if (proc.controller.currentBank() != lastBank)
    {
        lastBank = proc.controller.currentBank();
        for (auto& p : pads) p->repaint();
        repaint (scaled (720, 440, 260, 30));
    }
}

void MPC3000Editor::paint (juce::Graphics& g)
{
    g.fillAll (MPC3000LookAndFeel::chassis());
    const float s = (float) getWidth() / kDesignW;
    // marco de la pantalla
    g.setColour (juce::Colour (0xff2a2a2a));
    g.fillRoundedRectangle (scaled (22, 22, 616, 176).toFloat(), 8.0f * s);
    // zonas
    g.setColour (MPC3000LookAndFeel::chassisDk().withAlpha (0.45f));
    g.fillRoundedRectangle (scaled (20, 440, 680, 300).toFloat(), 6.0f * s);
    g.fillRoundedRectangle (scaled (712, 440, 470, 300).toFloat(), 6.0f * s);
    // logotipo (marca propia: no se copia la de Akai)
    g.setColour (MPC3000LookAndFeel::ink());
    g.setFont (juce::FontOptions (30.0f * s, juce::Font::bold));
    g.drawText ("MPC3000 STUDIO", scaled (850, 22, 330, 40), juce::Justification::centredRight);
    g.setFont (juce::FontOptions (12.0f * s));
    g.drawText ("MIDI PRODUCTION CENTER  -  PANEL IC602 EMULADO", scaled (790, 60, 390, 18), juce::Justification::centredRight);
    // banco activo
    g.setFont (juce::FontOptions (14.0f * s, juce::Font::bold));
    g.drawText (juce::String ("BANK ") + char ('A' + proc.controller.currentBank()), scaled (720, 440, 260, 30), juce::Justification::centredLeft);
    // piloto del metronomo
    g.setColour (beatLedOn ? MPC3000LookAndFeel::ledRed() : MPC3000LookAndFeel::ledRed().darker (0.85f).withSaturation (0.4f));
    g.fillEllipse (scaled (1004, 448, 12, 12).toFloat());
    g.setColour (MPC3000LookAndFeel::ink());
    g.setFont (juce::FontOptions (10.0f * s, juce::Font::bold));
    g.drawText ("BEAT", scaled (1020, 444, 40, 20), juce::Justification::centredLeft);
    g.drawText ("NOTE VARIATION", scaled (716, 728, 110, 14), juce::Justification::centred);
}

void MPC3000Editor::resized()
{
    lcd.setBounds (scaled (30, 30, 600, 160));
    wheel.setBounds (scaled (660, 90, 170, 170));
    variation.setBounds (scaled (740, 480, 50, 245));

    auto place = [this] (Button b, float x, float y, float w = 74, float h = 46)
    {
        for (auto& pb : buttons)
            if (pb->id() == b) pb->setBounds (scaled (x, y, w, h));
    };

    // F1-F4 bajo la pantalla
    const Button soft[] = { Button::Soft1, Button::Soft2, Button::Soft3, Button::Soft4 };
    for (int i = 0; i < 4; ++i) place (soft[i], 50.0f + i * 150.0f, 204, 110, 40);

    // modos: 5 columnas x 4 filas
    const Button modes[] = { Button::MainScreen, Button::SeqEdit, Button::StepEdit, Button::Song, Button::ProgramSounds,
                             Button::MixerEffects, Button::Disk, Button::Midi, Button::TempoSync, Button::Other,
                             Button::EditLoop, Button::SimulSeq, Button::Transpose, Button::AutoPunch, Button::CountIn,
                             Button::WaitFor, Button::Erase, Button::TimingCorrect, Button::TapTempo, Button::Help };
    for (int i = 0; i < 20; ++i) place (modes[i], 30.0f + (i % 5) * 92.0f, 256.0f + (i / 5) * 45.0f, 88, 44);

    // teclado numerico
    const Button keypad[] = { Button::Num7, Button::Num8, Button::Num9, Button::Num4, Button::Num5, Button::Num6,
                              Button::Num1, Button::Num2, Button::Num3, Button::Num0, Button::Dot, Button::Enter };
    for (int i = 0; i < 12; ++i) place (keypad[i], 870.0f + (i % 3) * 70.0f, 90.0f + (i / 3) * 52.0f, 66, 50);
    place (Button::Minus, 1080, 90, 66, 50);
    place (Button::Plus, 1080, 142, 66, 50);
    // cursores
    place (Button::Up, 552, 262, 66, 46);
    place (Button::Left, 500, 310, 66, 46);
    place (Button::Right, 604, 310, 66, 46);
    place (Button::Down, 552, 358, 66, 46);
    place (Button::Shift, 660, 300, 70, 46);

    // transporte
    const Button tr1[] = { Button::Locate, Button::RewindBar, Button::RewindStep, Button::ForwardStep, Button::ForwardBar };
    for (int i = 0; i < 5; ++i) place (tr1[i], 40.0f + i * 130.0f, 470, 118, 64);
    const Button tr2[] = { Button::Rec, Button::Overdub, Button::Stop, Button::Play, Button::PlayStart };
    for (int i = 0; i < 5; ++i) place (tr2[i], 40.0f + i * 130.0f, 600, 118, 80);

    // modos de pad
    place (Button::FullLevel, 1100, 300, 82, 44);
    place (Button::SixteenLevels, 1010, 300, 82, 44);
    place (Button::After, 920, 300, 82, 44);
    place (Button::Assign, 830, 300, 82, 44);
    place (Button::PadBank, 830, 350, 82, 44);

    // pads 4x4 (pad 0 abajo a la izquierda)
    for (int i = 0; i < kPadsPerBank; ++i)
    {
        const int col = i % 4, row = 3 - i / 4;
        pads[(size_t) i]->setBounds (scaled (820.0f + col * 88.0f, 474.0f + row * 66.0f, 86, 64));
    }
}

//==============================================================================
bool MPC3000Editor::keyPressed (const juce::KeyPress& k)
{
    auto& c = proc.controller;
    int code = k.getKeyCode();
    if (code >= 'a' && code <= 'z')
        code = code - 'a' + 'A';   // isKeyCurrentlyDown usa el codigo en mayusculas
    for (const auto& pk : kPadKeys)
        if (code == pk.key)
        {
            for (auto& h : heldKeys) if (h.first == code) return true;
            heldKeys.push_back ({ code, pk.pad });
            c.padDown (pk.pad, k.getModifiers().isShiftDown() ? 1.0f : 0.8f);
            pads[(size_t) pk.pad]->flash (100);
            return true;
        }

    Button b = Button::Count;
    if (code == juce::KeyPress::spaceKey)          b = Button::Play;
    else if (code == juce::KeyPress::escapeKey)    b = Button::Stop;
    else if (code == juce::KeyPress::returnKey)    b = Button::Enter;
    else if (code == juce::KeyPress::leftKey)      b = Button::Left;
    else if (code == juce::KeyPress::rightKey)     b = Button::Right;
    else if (code == juce::KeyPress::upKey)        b = Button::Up;
    else if (code == juce::KeyPress::downKey)      b = Button::Down;
    else if (code == juce::KeyPress::F1Key)        b = Button::Soft1;
    else if (code == juce::KeyPress::F2Key)        b = Button::Soft2;
    else if (code == juce::KeyPress::F3Key)        b = Button::Soft3;
    else if (code == juce::KeyPress::F4Key)        b = Button::Soft4;
    else if (code == juce::KeyPress::F5Key)        b = Button::Rec;
    else if (code == juce::KeyPress::F6Key)        b = Button::Overdub;
    else if (code == juce::KeyPress::F7Key)        b = Button::TapTempo;
    else if (code == juce::KeyPress::F8Key)        b = Button::MainScreen;
    else if (code == juce::KeyPress::homeKey)      b = Button::PlayStart;
    else if (code == juce::KeyPress::tabKey)       b = Button::PadBank;
    else if (code >= juce::KeyPress::numberPad0 && code <= juce::KeyPress::numberPad9)
    {
        const Button nums[] = { Button::Num0, Button::Num1, Button::Num2, Button::Num3, Button::Num4,
                                Button::Num5, Button::Num6, Button::Num7, Button::Num8, Button::Num9 };
        b = nums[code - juce::KeyPress::numberPad0];
    }
    else if (code == juce::KeyPress::numberPadDecimalPoint) b = Button::Dot;
    else if (code == juce::KeyPress::numberPadAdd)          b = Button::Plus;
    else if (code == juce::KeyPress::numberPadSubtract)     b = Button::Minus;

    if (b == Button::Count)
        return false;
    for (auto& h : heldKeys) if (h.first == code) return true;
    heldKeys.push_back ({ code, 100 + static_cast<int> (b) });
    c.buttonDown (b);
    return true;
}

bool MPC3000Editor::keyStateChanged (bool)
{
    auto& c = proc.controller;
    // SHIFT del teclado = SHIFT virtual (ajuste fino de la rueda)
    const bool shift = juce::ModifierKeys::getCurrentModifiersRealtime().isShiftDown();
    if (shift != c.isShiftHeld())
        shift ? c.buttonDown (Button::Shift) : c.buttonUp (Button::Shift);

    bool handled = false;
    for (auto it = heldKeys.begin(); it != heldKeys.end();)
    {
        if (! juce::KeyPress::isKeyCurrentlyDown (it->first))
        {
            if (it->second >= 100) c.buttonUp (static_cast<Button> (it->second - 100));
            else                   c.padUp (it->second);
            it = heldKeys.erase (it);
            handled = true;
        }
        else
            ++it;
    }
    return handled;
}

} // namespace mpc3000
