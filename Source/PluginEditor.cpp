#include "PluginEditor.h"
#include "MpcPhoto.h"
#if JucePlugin_Build_Standalone
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

#include <cmath>

namespace mpc3000
{
namespace
{
    // Las medidas se toman de una foto de la caja (1024 px): se restan estos origenes.
    constexpr float kOx = 88.0f, kOy = 120.0f;
    juce::Rectangle<float> R (float cx, float cy, float w, float h) { return { cx - kOx - w * 0.5f, cy - kOy - h * 0.5f, w, h }; }
    juce::Rectangle<float> Rtl (float x0, float y0, float x1, float y1) { return { x0 - kOx, y0 - kOy, x1 - x0, y1 - y0 }; }

    const juce::Colour kBody     (0xffd5d3cc);
    const juce::Colour kBodyDk   (0xffb4b1a9);
    const juce::Colour kInk      (0xff2a2a2a);
    const juce::Colour kBeige    (0xffeadfbf);
    const juce::Colour kDarkKey  (0xff56636a);
    const juce::Colour kRedKey   (0xffb8322a);
    const juce::Colour kPadBlock (0xff8f8f8d);
    const juce::Colour kPlayRec  (0xffaaa9a4);

    struct PadKey { int key; int pad; };
    constexpr PadKey kPadKeys[] = {
        { '1', 12 }, { '2', 13 }, { '3', 14 }, { '4', 15 },
        { 'Q', 8 },  { 'W', 9 },  { 'E', 10 }, { 'R', 11 },
        { 'A', 4 },  { 'S', 5 },  { 'D', 6 },  { 'F', 7 },
        { 'Z', 0 },  { 'X', 1 },  { 'C', 2 },  { 'V', 3 },
    };

    const char* kPadNames[16] = { "SIDE STICK", "BASS", "HIHAT CLOSED", "HIHAT LOOSE",
                                  "ALT SNARE", "SNARE", "HIHAT OPEN", "HIHAT PEDAL",
                                  "HIGH TOM", "MID TOM", "LOW TOM", "FLOOR TOM",
                                  "CRASH", "CRASH 2", "RIDE CYMBAL", "RIDE BELL" };

    juce::Font labelFont (float size, bool bold = true)
    {
        return juce::Font (juce::FontOptions ("Arial", size, bold ? juce::Font::bold : juce::Font::plain));
    }

    void drawKeyCap (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour base, bool down)
    {
        const float s = r.getHeight() / 16.0f;
        if (down) r = r.translated (0.0f, 1.2f * s);
        g.setColour (juce::Colours::black.withAlpha (0.28f));
        g.fillRoundedRectangle (r.expanded (1.2f * s).translated (0.6f * s, down ? 0.6f * s : 1.6f * s), 2.5f * s);
        g.setColour (base.darker (0.45f));
        g.fillRoundedRectangle (r, 2.0f * s);
        auto face = r.reduced (1.3f * s).withTrimmedBottom (down ? 0.0f : 1.0f * s);
        juce::ColourGradient grad (base.brighter (0.18f), face.getX(), face.getY(), base.darker (0.12f), face.getX(), face.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (face, 1.6f * s);
        g.setColour (juce::Colours::white.withAlpha (0.25f));
        g.drawLine (face.getX() + 2 * s, face.getY() + 0.7f * s, face.getRight() - 2 * s, face.getY() + 0.7f * s, 0.8f * s);
    }

    void label (juce::Graphics& g, const juce::String& t, float cx, float cy, float size, float sc, juce::Colour c = kInk, bool bold = true)
    {
        g.setColour (c);
        g.setFont (labelFont (size * 1.18f * sc, bold));
        const float w = 160.0f * sc, h = size * 1.9f * sc;
        g.drawText (t, juce::Rectangle<float> ((cx - kOx) * sc - w / 2, (cy - kOy) * sc - h / 2, w, h), juce::Justification::centred, false);
    }

    void ledShape (juce::Graphics& g, juce::Rectangle<float> r, bool lit, bool green)
    {
        const auto on = green ? juce::Colour (0xff6dff5c) : juce::Colour (0xffff2b1c);
        if (lit)
        {
            g.setColour (on.withAlpha (0.35f));
            g.fillEllipse (r.expanded (r.getWidth() * 0.9f));
            g.setColour (on);
        }
        else
            g.setColour (juce::Colour (0xff1d1a18));
        g.fillEllipse (r);
        if (lit)
        {
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            g.fillEllipse (r.reduced (r.getWidth() * 0.32f).translated (-r.getWidth() * 0.1f, -r.getWidth() * 0.1f));
        }
    }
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
    // LC7981 en negativo con retroiluminacion azul. Cada punto ocupa pixeles enteros de pantalla
    // (sin bordes borrosos), asi el texto se lee igual a cualquier tamano.
    const float k = juce::jlimit (0.0f, 1.0f, contrast);
    const auto bg  = juce::Colour (18, 38, 150);
    const auto off = bg.brighter (0.04f + 0.18f * (1.0f - k));
    const auto dot = juce::Colour (225, 235, 255).interpolatedWith (juce::Colours::white, k);
    g.fillAll (bg);
    const int W = getWidth(), H = getHeight();
    const int mx = juce::jmax (2, W / 60), my = juce::jmax (2, H / 30);
    auto xs = [&] (int x) { return mx + (int) std::floor ((double) x * (W - 2 * mx) / kLcdWidth); };
    auto ys = [&] (int y) { return my + (int) std::floor ((double) y * (H - 2 * my) / kLcdHeight); };
    const bool big = (W - 2 * mx) >= kLcdWidth * 3;
    for (int y = 0; y < kLcdHeight; ++y)
    {
        const int y0 = ys (y), y1 = ys (y + 1);
        for (int x = 0; x < kLcdWidth; ++x)
        {
            const int x0 = xs (x), x1 = xs (x + 1);
            const bool on = shown.get (x, y);
            if (! on && ! big) continue;
            g.setColour (on ? dot : off);
            const int gap = big ? 1 : 0;
            g.fillRect (x0, y0, juce::jmax (1, x1 - x0 - gap), juce::jmax (1, y1 - y0 - gap));
        }
    }
    juce::ColourGradient glass (juce::Colours::white.withAlpha (0.07f), 0, 0, juce::Colours::transparentWhite, 0, (float) H * 0.5f, false);
    g.setGradientFill (glass);
    g.fillRect (getLocalBounds());
}

//==============================================================================
PadComponent::PadComponent (MPC3000PanelController& c, int padIndex) : ctl (c), pad (padIndex) {}

void PadComponent::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const float s = r.getWidth() / 62.0f;
    if (pressed) r = r.reduced (0.8f * s);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (getLocalBounds().toFloat().translated (1.0f * s, 2.0f * s), 3.0f * s);
    g.setColour (juce::Colour (0xff4f4f4e));
    g.fillRoundedRectangle (r, 3.0f * s);
    auto face = r.reduced (2.2f * s);
    juce::ColourGradient grad (juce::Colour (0xff7a7a79), face.getX(), face.getY(), juce::Colour (0xff666665), face.getRight(), face.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (face, 2.0f * s);
    g.setColour (juce::Colours::white.withAlpha (0.09f));
    g.drawRoundedRectangle (face.reduced (0.6f * s), 2.0f * s, 0.8f * s);
    if (glow > 0.01f)
    {
        g.setColour (juce::Colour (0xffffe3a3).withAlpha (glow * 0.45f));
        g.fillRoundedRectangle (face, 2.0f * s);
    }
}

void PadComponent::mouseDown (const juce::MouseEvent& e)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    const float maxR = std::hypot (getWidth() * 0.5f, getHeight() * 0.5f);
    const float v = juce::jlimit (0.05f, 1.0f, 1.0f - e.position.getDistanceFrom (c) / maxR * 0.95f);
    downPos = e.position;
    pressed = true;
    ctl.padDown (pad, v);
    flash (int (v * 127));
    if (onLibrary && ! e.mods.isPopupMenu()) onLibrary (pad);
}

void PadComponent::mouseDrag (const juce::MouseEvent& e)
{
    ctl.padPressure (pad, juce::jlimit (0.0f, 1.0f, (e.position.y - downPos.y) / (getHeight() * 0.6f)));
}

void PadComponent::mouseUp (const juce::MouseEvent&) { pressed = false; ctl.padUp (pad); repaint(); }

void PadComponent::flash (int velocity) { glow = juce::jlimit (0.2f, 1.0f, velocity / 127.0f); repaint(); }

void PadComponent::decay()
{
    if (glow > 0.01f)
    {
        glow *= ctl.padHeld (pad) ? 0.97f : 0.75f;
        repaint();
    }
}

//==============================================================================
void DataWheelComponent::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (2.0f);
    const float d = std::min (b.getWidth(), b.getHeight());
    const auto c = b.getCentre();
    const auto outer = juce::Rectangle<float> (d, d).withCentre (c);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (outer.translated (1.5f, 3.0f));
    g.setColour (juce::Colour (0xff151515));
    g.fillEllipse (outer);
    const auto cap = outer.reduced (d * 0.09f);
    juce::ColourGradient grad (juce::Colour (0xffeeeeee), cap.getX(), cap.getY(), juce::Colour (0xff8d8d8d), cap.getRight(), cap.getBottom(), false);
    grad.addColour (0.5, juce::Colour (0xffc9c9c9));
    g.setGradientFill (grad);
    g.fillEllipse (cap);
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    for (float rr = 0.15f; rr < 0.5f; rr += 0.06f)
        g.drawEllipse (juce::Rectangle<float> (cap.getWidth() * rr * 2, cap.getWidth() * rr * 2).withCentre (c), 0.6f);
    const auto hl = juce::Point<float> (c.x + std::cos (angle - 2.3f) * cap.getWidth() * 0.28f, c.y + std::sin (angle - 2.3f) * cap.getWidth() * 0.28f);
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.fillEllipse (juce::Rectangle<float> (cap.getWidth() * 0.22f, cap.getWidth() * 0.22f).withCentre (hl));
}

void DataWheelComponent::mouseDown (const juce::MouseEvent& e)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    lastMouseAngle = std::atan2 (e.position.y - c.y, e.position.x - c.x);
}

void DataWheelComponent::mouseDrag (const juce::MouseEvent& e)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    const float a = std::atan2 (e.position.y - c.y, e.position.x - c.x);
    float da = a - lastMouseAngle;
    if (da > juce::MathConstants<float>::pi)  da -= juce::MathConstants<float>::twoPi;
    if (da < -juce::MathConstants<float>::pi) da += juce::MathConstants<float>::twoPi;
    lastMouseAngle = a;
    if (e.position.getDistanceFrom (c) < getWidth() * 0.12f)
        da = 0.0f;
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
juce::Rectangle<float> NoteVariationSlider::track() const
{
    const auto b = getLocalBounds().toFloat();
    return { b.getCentreX() - b.getWidth() * 0.08f, b.getY() + b.getHeight() * 0.05f, b.getWidth() * 0.16f, b.getHeight() * 0.90f };
}

void NoteVariationSlider::paint (juce::Graphics& g)
{
    const auto t = track();
    const float s = getWidth() / 40.0f;
    g.setColour (juce::Colour (0xff0e0e0e));
    g.fillRect (t);
    g.setColour (juce::Colours::white.withAlpha (0.15f));
    g.drawRect (t, 0.6f);
    g.setColour (kInk);
    for (int i = 0; i <= 10; ++i)
    {
        const float y = t.getY() + t.getHeight() * (float) i / 10.0f;
        const float len = (i % 5 == 0) ? 6.0f * s : 3.5f * s;
        g.drawLine (t.getX() - 2 * s - len, y, t.getX() - 2 * s, y, 0.7f * s);
        g.drawLine (t.getRight() + 2 * s, y, t.getRight() + 2 * s + len, y, 0.7f * s);
    }
    const float v = ctl.sliderValue() / 127.0f;
    const float y = t.getBottom() - v * t.getHeight();
    const auto cap = juce::Rectangle<float> (getWidth() * 0.42f, 18.0f * s).withCentre ({ t.getCentreX(), y });
    drawKeyCap (g, cap, kBeige, false);
    g.setColour (kInk.withAlpha (0.5f));
    for (int i = -1; i <= 1; ++i)
        g.drawLine (cap.getX() + 2 * s, cap.getCentreY() + i * 3 * s, cap.getRight() - 2 * s, cap.getCentreY() + i * 3 * s, 0.6f * s);
}

void NoteVariationSlider::mouseDrag (const juce::MouseEvent& e)
{
    const auto t = track();
    ctl.slider (juce::jlimit (0, 127, (int) std::lround ((t.getBottom() - e.position.y) / t.getHeight() * 127.0f)));
    repaint();
}

void NoteVariationSlider::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    ctl.slider (juce::jlimit (0, 127, ctl.sliderValue() + (w.deltaY > 0 ? 4 : -4)));
    repaint();
}

//==============================================================================
KnobComponent::KnobComponent (Style s, float initial, std::function<void (float)> onChange)
    : style (s), value (initial), changed (std::move (onChange)) {}

void KnobComponent::set (float v)
{
    value = juce::jlimit (0.0f, 1.0f, v);
    if (changed) changed (value);
    repaint();
}

void KnobComponent::mouseDrag (const juce::MouseEvent& e) { set (startValue - (float) e.getDistanceFromDragStartY() / 150.0f); }
void KnobComponent::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) { set (value + w.deltaY * 0.1f); }

void KnobComponent::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const float d = std::min (b.getWidth(), b.getHeight()) * 0.8f;
    const auto c = b.getCentre();
    const auto knob = juce::Rectangle<float> (d, d).withCentre (c);
    if (style != Style::Contrast)
    {
        g.setColour (kInk);
        for (int i = 0; i <= 10; ++i)
        {
            const float a = juce::degreesToRadians (-135.0f + 27.0f * i) - juce::MathConstants<float>::halfPi;
            g.fillEllipse (juce::Rectangle<float> (1.6f, 1.6f).withCentre ({ c.x + std::cos (a) * d * 0.62f, c.y + std::sin (a) * d * 0.62f }));
        }
    }
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (knob.translated (1.0f, 2.0f));
    g.setColour (juce::Colour (0xff1a1a1a));
    g.fillEllipse (knob);
    const auto top = knob.reduced (d * 0.12f);
    const juce::Colour capCol = style == Style::Record ? juce::Colour (0xffd96a4a) : juce::Colour (0xffd9cfb0);
    juce::ColourGradient grad (capCol.brighter (0.3f), top.getX(), top.getY(), capCol.darker (0.25f), top.getRight(), top.getBottom(), false);
    g.setGradientFill (grad);
    g.fillEllipse (top);
    const float a = juce::degreesToRadians (-135.0f + 270.0f * value) - juce::MathConstants<float>::halfPi;
    g.setColour (kInk);
    g.drawLine (c.x + std::cos (a) * d * 0.08f, c.y + std::sin (a) * d * 0.08f, c.x + std::cos (a) * d * 0.36f, c.y + std::sin (a) * d * 0.36f, std::max (1.0f, d * 0.07f));
}

//==============================================================================
PanelButton::PanelButton (MPC3000PanelController& c, Button b, Style s, juce::String faceLabel)
    : ctl (c), button (b), style (s), face (std::move (faceLabel)) {}

void PanelButton::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (getHeight() * 0.06f);
    const juce::Colour base = style == Style::Dark ? kDarkKey : style == Style::Red ? kRedKey : kBeige;
    drawKeyCap (g, r, base, down);
    if (face.isNotEmpty())
    {
        auto t = r.reduced (2.0f);
        if (down) t = t.translated (0.0f, 1.0f);
        g.setColour (style == Style::Red ? juce::Colours::white.withAlpha (0.9f) : kInk);
        g.setFont (labelFont (std::min (r.getHeight() * 0.30f, r.getWidth() * 0.19f)));
        g.drawFittedText (face, t.toNearestInt(), juce::Justification::centred, 2, 0.6f);
    }
}

void PanelButton::releaseLatch()
{
    if (latchSlot != nullptr && *latchSlot == this)
        *latchSlot = nullptr;
    down = false;
    ctl.buttonUp (button);
    repaint();
}

void PanelButton::mouseDown (const juce::MouseEvent&)
{
    if (latchSlot != nullptr && isLatchable())
    {
        if (*latchSlot == this) { releaseLatch(); return; }     // segundo clic: se suelta
        if (*latchSlot != nullptr) (*latchSlot)->releaseLatch();
        *latchSlot = this;
        down = true;
        ctl.buttonDown (button);
        repaint();
        return;
    }
    down = true;
    ctl.buttonDown (button);
    repaint();
}

void PanelButton::mouseUp (const juce::MouseEvent&)
{
    if (latchSlot != nullptr && isLatchable())
        return;   // sigue pulsada
    down = false;
    ctl.buttonUp (button);
    repaint();
    // REC / OVER DUB se sueltan despues de la tecla que las acompana (PLAY, PLAY START...).
    // ERASE se queda hasta otro clic, para poder borrar varios pads mientras suena.
    if (latchSlot != nullptr && *latchSlot != nullptr && (*latchSlot)->button != Button::Erase)
        (*latchSlot)->releaseLatch();
}

//==============================================================================
void LedDot::paint (juce::Graphics& g) { ledShape (g, getLocalBounds().toFloat().reduced (getWidth() * 0.25f), lit, isGreen); }

LEDStateManager::LEDStateManager (MPC3000AudioProcessor& p, std::vector<LedDot*> l)
    : proc (p), leds (std::move (l))
{
    startTimerHz (30);
}

void LEDStateManager::timerCallback()
{
    const uint16_t bits = proc.controller.getLeds();
    const float ph = proc.beatPhase();
    for (auto* l : leds)
        l->set (l->led >= 0 ? ((bits >> l->led) & 1u) != 0 : (ph >= 0.0f && ph < 0.125f));
}

//==============================================================================
MPC3000Editor::MPC3000Editor (MPC3000AudioProcessor& p)
    : AudioProcessorEditor (p), proc (p), lcd (p), wheel (p.controller), variation (p.controller)
{
    using S = PanelButton::Style;
    auto L = [] (Led l) { return static_cast<int> (l); };

    addAndMakeVisible (lcd);
    place (lcd, Rtl (209, 253, 551, 344));
    lcd.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    lcd.onClick = [this] { toggleBigLcd(); };
    addAndMakeVisible (wheel);
    place (wheel, R (652, 520, 72, 72));
    addAndMakeVisible (variation);
    place (variation, Rtl (144, 682, 184, 796));

    volumeKnob = std::make_unique<KnobComponent> (KnobComponent::Style::Volume, proc.masterGain.load(), [this] (float v) { proc.masterGain.store (v); });
    recordKnob = std::make_unique<KnobComponent> (KnobComponent::Style::Record, 0.5f, nullptr);
    contrastKnob = std::make_unique<KnobComponent> (KnobComponent::Style::Contrast, 0.6f, [this] (float v) { lcd.setContrast (v); });
    addAndMakeVisible (*volumeKnob);   place (*volumeKnob, R (150, 249, 46, 46));
    addAndMakeVisible (*recordKnob);   place (*recordKnob, R (150, 315, 46, 46));
    addAndMakeVisible (*contrastKnob); place (*contrastKnob, R (150, 376, 24, 24));

    const float padX[4] = { 238, 312, 386, 460 }, padY[4] = { 703, 630, 557, 484 };
    for (int i = 0; i < kPadsPerBank; ++i)
    {
        pads.push_back (std::make_unique<PadComponent> (p.controller, i));
        pads.back()->onLibrary = [this] (int pad)
        {
            const int at = proc.padBank() * 16 + pad; xstudio::PadTarget t; t.owner = this; t.title = "MPC3000  -  pad " + juce::String::charToString (juce::juce_wchar ('A' + at / 16)) + juce::String (at % 16 + 1).paddedLeft ('0', 2);
            t.put = [this, at] (const juce::File& f) { proc.soundToPad (at, f); }; t.listen = [this] (std::vector<float> d, double r) { proc.recorder.listen (std::move (d), r); }; t.status = [this] { return proc.news(); }; xstudio::PadLibraryWindow::clicked (std::move (t));
        };
        addAndMakeVisible (*pads.back());
        place (*pads.back(), Rtl (padX[i % 4], padY[i / 4], padX[i % 4] + 62, padY[i / 4] + 62));
    }

    addButton (Button::PadBank, S::Beige, 164, 488, 28, 16);
    addButton (Button::FullLevel, S::Beige, 164, 528, 28, 16);
    addButton (Button::SixteenLevels, S::Beige, 164, 568, 28, 16);
    addButton (Button::Assign, S::Beige, 164, 617, 28, 16);
    addButton (Button::After, S::Beige, 164, 657, 28, 16);
    addLed (L (Led::BankA), 155, 447);
    addLed (L (Led::BankB), 173, 447);
    addLed (L (Led::BankC), 155, 459);
    addLed (L (Led::BankD), 173, 459);
    addLed (L (Led::FullLevel), 164, 517);
    addLed (L (Led::SixteenLevels), 164, 557);
    addLed (L (Led::After), 164, 646);

    const Button soft[] = { Button::Soft1, Button::Soft2, Button::Soft3, Button::Soft4 };
    for (int i = 0; i < 4; ++i) addButton (soft[i], S::Beige, 288.0f + i * 62.0f, 418, 28, 16);

    const Button keypad[] = { Button::Num7, Button::Num8, Button::Num9, Button::Num4, Button::Num5, Button::Num6,
                              Button::Num1, Button::Num2, Button::Num3, Button::Num0, Button::Dot, Button::Enter };
    for (int i = 0; i < 12; ++i) addButton (keypad[i], S::Dark, 614.0f + (i % 3) * 38.0f, 268.0f + (i / 3) * 42.5f, 28, 16);
    addButton (Button::Minus, S::Beige, 632, 453, 28, 16);
    addButton (Button::Plus, S::Beige, 670, 453, 28, 16);

    const Button cmds[] = { Button::Disk, Button::ProgramSounds, Button::MixerEffects, Button::Midi, Button::Song, Button::Other,
                            Button::SeqEdit, Button::StepEdit, Button::EditLoop, Button::TempoSync, Button::Transpose, Button::SimulSeq,
                            Button::AutoPunch, Button::CountIn, Button::WaitFor };
    for (int i = 0; i < 15; ++i) addButton (cmds[i], S::Beige, 771.0f + (i % 3) * 38.5f, 268.0f + (i / 3) * 42.75f, 28, 16);
    addLed (L (Led::EditLoop), 853, 340);
    addLed (L (Led::Transpose), 815, 383);
    addLed (L (Led::SimulSeq), 853, 383);
    addLed (L (Led::AutoPunch), 776, 426);
    addLed (L (Led::CountIn), 815, 426);
    addLed (L (Led::WaitFor), 853, 426);

    addButton (Button::Up, S::Dark, 808, 490, 28, 16);
    addButton (Button::Left, S::Dark, 767, 519, 28, 16);
    addButton (Button::Right, S::Dark, 849, 519, 28, 16);
    addButton (Button::Down, S::Dark, 808, 548, 28, 16);

    addButton (Button::Erase, S::BeigeLarge, 639, 614, 40, 28, "ERASE");
    addButton (Button::TimingCorrect, S::BeigeLarge, 690, 614, 40, 28, "TIMING\nCORRECT");
    addButton (Button::TapTempo, S::BeigeLarge, 740, 614, 40, 28, "TAP\nTEMPO");
    addButton (Button::MainScreen, S::BeigeLarge, 790, 614, 40, 28, "MAIN\nSCREEN");
    addButton (Button::Help, S::BeigeLarge, 840, 614, 40, 28, "HELP");

    addButton (Button::RewindBar, S::BeigeLarge, 639, 681, 40, 28, "<<");
    addButton (Button::RewindStep, S::BeigeLarge, 690, 681, 40, 28, "<");
    addButton (Button::Locate, S::BeigeLarge, 740, 681, 40, 28, "LOCATE");
    addButton (Button::ForwardStep, S::BeigeLarge, 790, 681, 40, 28, ">");
    addButton (Button::ForwardBar, S::BeigeLarge, 840, 681, 40, 28, ">>");
    addButton (Button::Rec, S::Red, 639, 739, 40, 28, "REC");
    addButton (Button::Overdub, S::Red, 690, 739, 40, 28, "OVER DUB");
    addButton (Button::Stop, S::BeigeLarge, 740, 739, 40, 28, "STOP");
    addButton (Button::Play, S::BeigeLarge, 790, 739, 40, 28, "PLAY");
    addButton (Button::PlayStart, S::BeigeLarge, 840, 739, 40, 28, "PLAY\nSTART");
    addLed (L (Led::Rec), 646, 717);
    addLed (L (Led::Overdub), 697, 717);
    addLed (L (Led::Play), 797, 717, true);
    addLed (-1, 697, 478);   // metronomo, junto a DATA ENTRY

    // selector de motor: la MPC3000 real (emulador + MPC.SYS) o el motor de prueba
    coreButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff3a3d40));
    coreButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe8e4da));
    coreButton.setTooltip ("Elige el motor: la MPC3000 real (sistema 3.11 desde tu MPC.SYS) o el motor de prueba");
    coreButton.onClick = [this] { showCoreMenu(); };
    addAndMakeVisible (coreButton);
    place (coreButton, Rtl (398, 194, 598, 210));

    std::vector<LedDot*> raw;
    for (auto& l : leds) raw.push_back (l.get());
    ledManager = std::make_unique<LEDStateManager> (proc, raw);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio (kDesignW / kDesignH);
    setResizeLimits (600, (int) (600 * kDesignH / kDesignW), 2600, (int) (2600 * kDesignH / kDesignW));
    {   // grande desde el principio: 90 % del alto de la pantalla
        float h = kDesignH * 1.2f;
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            h = juce::jlimit (kDesignH * 0.8f, kDesignH * 2.5f, (float) d->userArea.getHeight() * 0.9f);
        setSize ((int) (h * kDesignW / kDesignH), (int) h);
    }
    startTimerHz (40);
}

MPC3000Editor::~MPC3000Editor()
{
    ledManager.reset();
}

PanelButton& MPC3000Editor::addButton (Button b, PanelButton::Style s, float cx, float cy, float w, float h, juce::String face)
{
    buttons.push_back (std::make_unique<PanelButton> (proc.controller, b, s, std::move (face)));
    buttons.back()->setLatchSlot (&latchedButton);
    addAndMakeVisible (*buttons.back());
    place (*buttons.back(), R (cx, cy, w, h));
    return *buttons.back();
}

LedDot& MPC3000Editor::addLed (int led, float cx, float cy, bool green)
{
    leds.push_back (std::make_unique<LedDot> (led, green));
    addAndMakeVisible (*leds.back());
    place (*leds.back(), R (cx, cy, 9, 9));
    return *leds.back();
}

void MPC3000Editor::place (juce::Component& c, juce::Rectangle<float> r) { placed.push_back ({ &c, r }); }

juce::Rectangle<int> MPC3000Editor::toScreen (juce::Rectangle<float> r) const
{
    const float s = scale();
    return juce::Rectangle<float> (r.getX() * s, r.getY() * s, r.getWidth() * s, r.getHeight() * s).toNearestInt();
}

void MPC3000Editor::resized()
{
    for (auto& p : placed)
        p.comp->setBounds (toScreen (p.r));
    artCache = {};
}

namespace
{
    // Ventana aparte con la pantalla en grande (clic en la pantalla del panel). Las teclas siguen tocando la MPC.
    struct BigLcdContent final : juce::Component
    {
        BigLcdContent (MPC3000AudioProcessor& p, MPC3000Editor& e) : lcd (p), ed (e)
        {
            addAndMakeVisible (lcd);
            lcd.setContrast (0.8f);
            setWantsKeyboardFocus (true);
            setSize (kLcdWidth * 4 + 24, kLcdHeight * 4 + 24);
        }
        void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff0b0b0c)); }
        void resized() override { lcd.setBounds (getLocalBounds().reduced (12)); }
        bool keyPressed (const juce::KeyPress& k) override { return ed.keyPressed (k); }
        bool keyStateChanged (bool d) override { return ed.keyStateChanged (d); }
        LcdComponent lcd;
        MPC3000Editor& ed;
    };
    struct BigLcdWindow final : juce::DocumentWindow
    {
        explicit BigLcdWindow (std::function<void()> close)
            : juce::DocumentWindow ("MPC3000 - pantalla grande", juce::Colour (0xff2b2b2b), juce::DocumentWindow::closeButton), onClose (std::move (close)) {}
        void closeButtonPressed() override { if (onClose) onClose(); }
        std::function<void()> onClose;
    };
}

void MPC3000Editor::toggleBigLcd()
{
    if (bigLcd != nullptr) { bigLcd = nullptr; return; }
    auto w = std::make_unique<BigLcdWindow> ([this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<MPC3000Editor> (this)] { if (sp) sp->bigLcd = nullptr; }); });
    w->setUsingNativeTitleBar (true);
    w->setContentOwned (new BigLcdContent (proc, *this), true);
    w->setResizable (true, true);
    w->getConstrainer()->setFixedAspectRatio ((kLcdWidth * 4 + 24.0) / (kLcdHeight * 4 + 24.0));
    w->setResizeLimits (kLcdWidth * 2, kLcdHeight * 2, kLcdWidth * 8, kLcdHeight * 8);
    w->centreAroundComponent (this, w->getWidth(), w->getHeight());
    w->setAlwaysOnTop (true);
    w->setVisible (true);
    bigLcd = std::move (w);
}

void MPC3000Editor::showCoreMenu()
{
    auto& cs = proc.coreSettings;
    const bool on = proc.bridge.state() != MameBridge::State::Off;
    juce::PopupMenu m;
    m.addSectionHeader (proc.bridge.statusText());
    m.addItem (1, "Usar la MPC3000 real (sistema 3.11)", cs.mpcSys.existsAsFile(), on);
    m.addItem (2, "Usar el motor de prueba", true, ! on);
    m.addSeparator();
    m.addItem (3, "Elegir MPC.SYS..." + (cs.mpcSys.existsAsFile() ? "  (" + cs.mpcSys.getFileName() + ")" : juce::String()));
    m.addItem (4, "Elegir el emulador mpc3000..." + (cs.mameExe.existsAsFile() ? "  (encontrado)" : juce::String ("  (no encontrado)")));
    m.addSeparator();
    m.addItem (5, "Meter disquete... (reinicia la maquina)");
    m.addItem (6, "Sacar disquete" + (cs.floppy.existsAsFile() ? "  (" + cs.floppy.getFileName() + ")" : juce::String()), cs.floppy != juce::File());
    m.addSeparator();
    m.addItem (12, "Guardar proyecto...  (secuencias, sonidos y ajustes)", proc.coreRunning());
    m.addItem (13, "Abrir proyecto...");
    m.addSeparator();
    m.addItem (14, "Cargar los sonidos de la MPC60  (reinicia la maquina)");
    m.addItem (8, "Crear programa con WAV / MP3...");
    m.addItem (9, "Disco SCSI: elegir imagen..." + (cs.scsiDisk.existsAsFile() ? "  (" + cs.scsiDisk.getFileName() + ")" : juce::String()));
    m.addItem (10, "Quitar el disco SCSI", cs.scsiDisk != juce::File());
    m.addItem (11, "Pantalla grande (ventana aparte)", true, bigLcd != nullptr);
    m.addItem (7, "Abrir la carpeta de datos");

    auto restartIfOn = [this, on]
    {
        if (on) { proc.startCore (coreMessage); }
        else proc.saveCoreSettings();
    };
    auto pick = [this] (const juce::String& title, const juce::String& patterns, std::function<void (const juce::File&)> done)
    {
        chooser = std::make_unique<juce::FileChooser> (title, juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), patterns);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [done] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) done (fc.getResult()); });
    };

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (coreButton),
                     [this, pick, restartIfOn] (int r)
    {
        auto& c = proc.coreSettings;
        switch (r)
        {
            case 1: proc.startCore (coreMessage); break;
            case 2: proc.stopCore(); coreMessage = {}; break;
            case 3: pick ("MPC.SYS del sistema 3.11", "*.SYS;*.sys", [this] (const juce::File& f)
                         { proc.coreSettings.mpcSys = f; proc.startCore (coreMessage); }); break;
            case 4: pick ("Emulador mpc3000", "mpc3000*", [this, restartIfOn] (const juce::File& f)
                         { proc.coreSettings.mameExe = f; restartIfOn(); }); break;
            case 5: pick ("Imagen de disquete", "*.img;*.hfe;*.dsk;*.mfi;*.td0;*.imd;*.dfi", [this, restartIfOn] (const juce::File& f)
                         { proc.coreSettings.floppy = f; restartIfOn(); }); break;
            case 6: c.floppy = juce::File(); restartIfOn(); break;
            case 7: c.dataDir.createDirectory(); c.dataDir.startAsProcess(); break;
            case 8:
                if (programMaker == nullptr)
                    programMaker = std::make_unique<ProgramMakerWindow> ([this] (const MpcProgram& p, bool startup)
                                                                         { return proc.writeProgramToDisk (p, startup); });
                programMaker->setVisible (true);
                programMaker->toFront (true);
                break;
            case 9: pick ("Imagen de disco SCSI de la MPC3000", "*.hd", [this, restartIfOn] (const juce::File& f)
                         { proc.coreSettings.scsiDisk = f; restartIfOn(); }); break;
            case 10: c.scsiDisk = juce::File(); restartIfOn(); break;
            case 11: toggleBigLcd(); break;
            case 12:
                chooser = std::make_unique<juce::FileChooser> ("Guardar el proyecto de la MPC3000", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Proyecto.mpc3000"), "*.mpc3000");
                chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                                      [this] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) announce (proc.saveProject (fc.getResult().withFileExtension ("mpc3000"))); });
                break;
            case 13: pick ("Abrir un proyecto de la MPC3000", "*.mpc3000", [this] (const juce::File& f) { announce (proc.openProject (f)); }); break;
            case 14: announce (proc.addMpc60Kit()); break;
            default: break;
        }
    });
}

void MPC3000Editor::timerCallback()
{
    // Para pruebas: MPC3000_SNAPSHOT=archivo.png[:segundos] guarda una captura de la interfaz.
    static const auto snap = juce::SystemStats::getEnvironmentVariable ("MPC3000_SNAPSHOT", {});
    static const auto snapAt = juce::Time::getMillisecondCounter() + (uint32_t) (1000 * juce::jmax (1, snap.fromLastOccurrenceOf (":", false, false).getIntValue()));
    static bool snapped = false;
    if (snap.isNotEmpty() && ! snapped && juce::Time::getMillisecondCounter() > snapAt)
    {
        snapped = true;
        juce::FileOutputStream out (juce::File (snap.upToLastOccurrenceOf (":", false, false)));
        if (out.openedOk()) { out.setPosition (0); out.truncate(); juce::PNGImageFormat().writeImageToStream (createComponentSnapshot (getLocalBounds()), out); }
        if (bigLcd != nullptr && bigLcd->getContentComponent() != nullptr)
        {
            auto* c = bigLcd->getContentComponent();
            juce::FileOutputStream o3 (juce::File (snap.upToLastOccurrenceOf (":", false, false) + "-lcd.png"));
            if (o3.openedOk()) { o3.setPosition (0); o3.truncate(); juce::PNGImageFormat().writeImageToStream (c->createComponentSnapshot (c->getLocalBounds()), o3); }
        }
        if (programMaker != nullptr && programMaker->getContentComponent() != nullptr)
        {
            auto* c = programMaker->getContentComponent();
            juce::FileOutputStream o2 (juce::File (snap.upToLastOccurrenceOf (":", false, false) + "-crear.png"));
            if (o2.openedOk()) { o2.setPosition (0); o2.truncate(); juce::PNGImageFormat().writeImageToStream (c->createComponentSnapshot (c->getLocalBounds()), o2); }
        }
    }
    if (snap.isNotEmpty() && ! snapped && bigLcd == nullptr && juce::SystemStats::getEnvironmentVariable ("MPC3000_SHOW_BIGLCD", {}).isNotEmpty())
        toggleBigLcd();
    if (snap.isNotEmpty() && programMaker == nullptr && juce::SystemStats::getEnvironmentVariable ("MPC3000_SHOW_MAKER", {}).isNotEmpty())
    {
        programMaker = std::make_unique<ProgramMakerWindow> ([this] (const MpcProgram& p, bool st) { return proc.writeProgramToDisk (p, st); });
        programMaker->setVisible (true);
    }

    {
        auto t = proc.bridge.statusText();
        if (const auto n = proc.news(); n != lastNews) { lastNews = n; announce (n); }
        if ((proc.bridge.state() == MameBridge::State::Off || juce::Time::getMillisecondCounter() < newsUntil) && coreMessage.isNotEmpty())
            t = coreMessage;
        else if (proc.bridge.state() == MameBridge::State::Off && ! proc.coreSettings.mpcSys.existsAsFile())
            t = "Toca aqui y elige MPC.SYS";
        t += juce::String (juce::CharPointer_UTF8 ("  \xe2\x96\xbe"));
        if (coreButton.getButtonText() != t)
            coreButton.setButtonText (t);
    }
    const auto serial = proc.hitSerial();
    if (serial != seenHits)
    {
        seenHits = serial;
        const int pad = proc.lastHitPad();
        if (pad / kPadsPerBank == proc.controller.currentBank())
            pads[(size_t) (pad % kPadsPerBank)]->flash (proc.lastHitVelocity());
    }
    for (auto& p : pads) p->decay();
}

//==============================================================================
void MPC3000Editor::paint (juce::Graphics& g)
{
    if (artCache.isNull() || artCache.getWidth() != getWidth() || artCache.getHeight() != getHeight())
    {
        artCache = juce::Image (juce::Image::RGB, std::max (1, getWidth()), std::max (1, getHeight()), true);
        juce::Graphics ig (artCache);
        renderArt (ig, scale());
    }
    g.drawImageAt (artCache, 0, 0);
}

// Todo lo que no se mueve: caja, serigrafia, marcos, rejillas. Se dibuja una vez por tamano.
void MPC3000Editor::renderArt (juce::Graphics& g, float s)
{
    auto S = [s] (juce::Rectangle<float> r) { return juce::Rectangle<float> (r.getX() * s, r.getY() * s, r.getWidth() * s, r.getHeight() * s); };
    auto line = [&] (float x0, float y0, float x1, float y1, float w = 0.8f)
    {
        g.drawLine ((x0 - kOx) * s, (y0 - kOy) * s, (x1 - kOx) * s, (y1 - kOy) * s, w * s);
    };

    g.fillAll (juce::Colour (0xff2b2b2b));
    {
        juce::ColourGradient side (kBodyDk.darker (0.1f), 0, 0, kBodyDk.brighter (0.1f), 0, kDesignH * s, false);
        g.setGradientFill (side);
        g.fillRect (S (Rtl (90, 128, 935, 905)));
        juce::ColourGradient lip (juce::Colour (0xffc2bfb5), 0, (812 - kOy) * s, juce::Colour (0xff9e9b92), 0, (905 - kOy) * s, false);
        g.setGradientFill (lip);
        g.fillRect (S (Rtl (110, 812, 912, 905)));
    }
    {
        const auto top = S (Rtl (110, 128, 912, 812));
        juce::ColourGradient grad (kBody.brighter (0.05f), top.getX(), top.getY(), kBody.darker (0.06f), top.getRight(), top.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRect (top);
        juce::Random rnd (3000);
        for (int i = 0; i < (int) (top.getWidth() * top.getHeight() / 45.0f); ++i)
        {
            g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.025f));
            g.fillRect (top.getX() + rnd.nextFloat() * top.getWidth(), top.getY() + rnd.nextFloat() * top.getHeight(), 1.0f, 1.0f);
        }
        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.drawLine (top.getX(), top.getY() + 0.5f, top.getRight(), top.getY() + 0.5f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.25f));
        g.drawRect (top, 1.0f);
    }

    // marca propia (no se copia el logotipo ni la firma originales)
    g.setColour (juce::Colour (0xffa8231d));
    g.setFont (juce::Font (juce::FontOptions ("Arial", 25.0f * s, juce::Font::bold)));
    g.drawText ("XSTUDIO", S (Rtl (132, 152, 290, 182)), juce::Justification::centredLeft);
    g.setColour (kInk.withAlpha (0.75f));
    g.setFont (labelFont (9.0f * s, false));
    g.drawText ("RHYTHM SERIES  X3000", S (Rtl (133, 181, 300, 194)), juce::Justification::centredLeft);
    label (g, "INTEGRATED RHYTHM MACHINE", 470, 174, 7.5f, s, kInk, false);
    label (g, "16 BIT DRUM SAMPLER / MIDI SEQUENCER", 470, 185, 7.5f, s, kInk, false);

    for (int b = 0; b < 4; ++b)
    {
        const float x0 = 600.0f + b * 74.0f;
        for (int k = 0; k < 9; ++k)
        {
            const float y = 156.0f + k * 5.6f;
            g.setColour (juce::Colour (0xff1e1e1e));
            g.fillRect (S (Rtl (x0, y, x0 + 60, y + 3.0f)));
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.fillRect (S (Rtl (x0, y + 3.0f, x0 + 60, y + 3.8f)));
        }
    }

    label (g, "STEREO VOLUME", 150, 224, 6.5f, s);
    label (g, "RECORD LEVEL", 150, 289, 6.5f, s);
    label (g, "DISPLAY", 150, 350, 6.5f, s);
    label (g, "CONTRAST", 150, 358, 6.5f, s);

    {
        const auto bez = S (Rtl (192, 221, 568, 384));
        g.setColour (juce::Colours::black.withAlpha (0.3f));
        g.fillRoundedRectangle (bez.translated (1.5f * s, 2.5f * s), 3.0f * s);
        juce::ColourGradient grad (juce::Colour (0xffe9e8e3), bez.getX(), bez.getY(), juce::Colour (0xffbdbcb6), bez.getX(), bez.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (bez, 3.0f * s);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.drawRoundedRectangle (bez, 3.0f * s, 1.0f * s);
        label (g, "MIDI PRODUCTION CENTER", 320, 244, 6.0f, s);
        g.setColour (kInk);
        g.setFont (juce::Font (juce::FontOptions ("Arial", 17.0f * s, juce::Font::plain)));
        g.drawText ("X3000", S (Rtl (440, 230, 552, 252)), juce::Justification::centredRight);
        const auto win = S (Rtl (205, 249, 555, 360));
        g.setColour (juce::Colour (0xff0b0b0c));
        g.fillRect (win);
        g.setColour (juce::Colours::black);
        g.drawRect (win, 1.5f * s);
        for (int i = 0; i < 4; ++i)
            label (g, juce::String ("F") + juce::String (i + 1), 287.0f + i * 62.0f, 352, 6.0f, s, juce::Colours::white.withAlpha (0.75f));
    }
    for (int i = 0; i < 4; ++i)
        label (g, juce::String ("SOFT KEY ") + juce::String (i + 1), 288.0f + i * 62.0f, 403, 6.3f, s);

    g.setColour (kInk);
    line (213, 443, 505, 443, 0.7f);
    line (532, 443, 548, 443, 0.7f);
    label (g, "DRUMS", 518, 443, 6.5f, s);
    {
        const auto blk = S (Rtl (213, 460, 548, 800));
        g.setColour (juce::Colours::black.withAlpha (0.25f));
        g.fillRect (blk.translated (0, 1.0f * s));
        g.setColour (kPadBlock);
        g.fillRect (blk);
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.drawLine (blk.getX(), blk.getY(), blk.getRight(), blk.getY(), 1.0f * s);
        const float padX[4] = { 238, 312, 386, 460 }, padY[4] = { 703, 630, 557, 484 };
        for (int i = 0; i < 16; ++i)
        {
            const float x = padX[i % 4], y = padY[i / 4];
            g.setColour (kInk);
            g.setFont (labelFont (6.2f * s));
            g.drawText (kPadNames[i], S (Rtl (x + 3, y - 12, x + 50, y - 3)), juce::Justification::centredLeft, false);
            g.drawText (juce::String (i + 1), S (Rtl (x + 40, y - 12, x + 62, y - 3)), juce::Justification::centredRight, false);
        }
    }

    label (g, "A", 143, 447, 6.5f, s); label (g, "B", 184, 447, 6.5f, s);
    label (g, "C", 143, 459, 6.5f, s); label (g, "D", 184, 459, 6.5f, s);
    label (g, "PAD BANK", 164, 474, 6.5f, s);
    label (g, "FULL LEVEL", 164, 507, 6.5f, s);
    label (g, "16 LEVELS", 164, 547, 6.5f, s);
    g.setColour (kInk.withAlpha (0.6f));
    g.drawRect (S (Rtl (128, 589, 203, 800)), 0.8f * s);
    g.setColour (kBody);
    g.fillRect (S (Rtl (134, 584, 196, 594)));
    label (g, "NOTE VARIATION", 164, 589, 6.5f, s);
    label (g, "ASSIGN", 164, 598, 6.5f, s);
    label (g, "AFTER", 164, 637, 6.5f, s);
    label (g, "10", 136, 690, 6.0f, s, kInk, false); label (g, "10", 192, 690, 6.0f, s, kInk, false);
    label (g, "0", 136, 788, 6.0f, s, kInk, false);  label (g, "0", 192, 788, 6.0f, s, kInk, false);

    g.setColour (kInk);
    line (598, 226, 625, 226, 0.7f); line (678, 226, 705, 226, 0.7f);
    label (g, "DATA ENTRY", 652, 226, 6.5f, s);
    const char* kp[] = { "7", "8", "9", "4", "5", "6", "1", "2", "3", "0", ".", "ENTER" };
    for (int i = 0; i < 12; ++i)
        label (g, kp[i], 614.0f + (i % 3) * 38.0f, 252.0f + (i / 3) * 42.5f, 7.0f, s);
    label (g, "-", 632, 435, 9.0f, s); label (g, "+", 670, 435, 9.0f, s);
    label (g, "DATA ENTRY", 652, 478, 6.5f, s);

    line (757, 226, 790, 226, 0.7f); line (830, 226, 862, 226, 0.7f);
    label (g, "COMMANDS", 810, 226, 6.5f, s);
    struct Cmd { const char* l1; const char* l2; const char* letter; };
    const Cmd cmd[] = { { "", "DISK", "a" }, { "PROGRAM/", "SOUNDS", "b" }, { "MIXER/", "EFFECTS", "c" },
                        { "", "MIDI", "d" }, { "", "SONG", "e" }, { "", "OTHER", "f" },
                        { "SEQ", "EDIT", "g" }, { "STEP", "EDIT", "h" }, { "EDIT", "LOOP", "i" },
                        { "TEMPO/", "SYNC", "j" }, { "TRANS-", "POSE", "k" }, { "SIMUL", "SEQ", "l" },
                        { "AUTO", "PUNCH", "m" }, { "COUNT", "IN", "n" }, { "WAIT FOR", "KEY", "o" } };
    for (int i = 0; i < 15; ++i)
    {
        const float cx = 771.0f + (i % 3) * 38.5f, cy = 268.0f + (i / 3) * 42.75f;
        if (cmd[i].l1[0]) label (g, cmd[i].l1, cx, cy - 27, 6.2f, s);
        label (g, cmd[i].l2, cx, cy - 20, 6.2f, s);
        label (g, cmd[i].letter, cx - 6, cy - 13, 5.0f, s, kInk, false);
    }

    line (742, 461, 792, 461, 0.7f); line (825, 461, 876, 461, 0.7f);
    label (g, "CURSOR", 808, 461, 6.5f, s);
    {
        g.setColour (kInk);
        juce::Path chev;
        auto P2 = [s] (float x, float y) { return juce::Point<float> ((x - kOx) * s, (y - kOy) * s); };
        chev.startNewSubPath (P2 (802, 477)); chev.lineTo (P2 (808, 472)); chev.lineTo (P2 (814, 477));
        chev.startNewSubPath (P2 (802, 562)); chev.lineTo (P2 (808, 567)); chev.lineTo (P2 (814, 562));
        chev.startNewSubPath (P2 (747, 514)); chev.lineTo (P2 (743, 519)); chev.lineTo (P2 (747, 524));
        chev.startNewSubPath (P2 (869, 514)); chev.lineTo (P2 (873, 519)); chev.lineTo (P2 (869, 524));
        g.strokePath (chev, juce::PathStrokeType (0.9f * s));
        label (g, "p", 797, 479, 5.0f, s, kInk, false);
        label (g, "q", 797, 537, 5.0f, s, kInk, false);
    }

    line (620, 582, 667, 582, 0.7f); line (713, 582, 760, 582, 0.7f);
    label (g, "REAL TIME", 690, 582, 6.5f, s);
    const char* rtLetters[] = { "r", "s", "t" };
    for (int i = 0; i < 3; ++i)
        label (g, rtLetters[i], 625.0f + i * 50.5f, 597, 5.0f, s, kInk, false);

    {
        const auto box = S (Rtl (590, 640, 888, 783));
        g.setColour (kPlayRec);
        g.fillRect (box);
        g.setColour (juce::Colours::black.withAlpha (0.2f));
        g.drawRect (box, 0.8f * s);
        g.setColour (kInk);
        line (604, 650, 714, 650, 0.7f); line (765, 650, 875, 650, 0.7f);
        label (g, "PLAY/REC", 739, 650, 6.5f, s);
        const char* l1[] = { "u", "v", "w", "x", "y" };
        const char* l2[] = { "z", "#", "&", "space", "A/a" };
        for (int i = 0; i < 5; ++i)
        {
            label (g, l1[i], 625.0f + i * 50.5f, 664, 5.0f, s, kInk, false);
            label (g, l2[i], 627.0f + i * 50.5f, 721, 5.0f, s, kInk, false);
        }
    }
}

//==============================================================================
bool MPC3000Editor::keyPressed (const juce::KeyPress& k)
{
    auto& c = proc.controller;
    int code = k.getKeyCode();
    if (code >= 'a' && code <= 'z')
        code = code - 'a' + 'A';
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
    for (auto& pb : buttons) if (pb->id() == b) pb->setVisualDown (true);
    return true;
}

bool MPC3000Editor::keyStateChanged (bool)
{
    auto& c = proc.controller;
    const bool shift = juce::ModifierKeys::getCurrentModifiersRealtime().isShiftDown();
    if (shift != c.isShiftHeld())
        shift ? c.buttonDown (Button::Shift) : c.buttonUp (Button::Shift);

    bool handled = false;
    for (auto it = heldKeys.begin(); it != heldKeys.end();)
    {
        if (! juce::KeyPress::isKeyCurrentlyDown (it->first))
        {
            if (it->second >= 100)
            {
                const auto b = static_cast<Button> (it->second - 100);
                c.buttonUp (b);
                for (auto& pb : buttons) if (pb->id() == b) pb->setVisualDown (false);
            }
            else
                c.padUp (it->second);
            it = heldKeys.erase (it);
            handled = true;
        }
        else
            ++it;
    }
    return handled;
}

//==============================================================================
juce::AudioProcessorEditor* makeMpcEditor (MPC3000AudioProcessor& proc)
{
    // con la foto del usuario si esta; si no, el panel dibujado
    MPC3000Editor* panel = nullptr; auto* photo = makeMpcPhoto (proc, panel); if (photo == nullptr) panel = new MPC3000Editor (proc);
    auto* ed = new xstudio::BridgedEditor (proc, photo != nullptr ? (juce::AudioProcessorEditor*) photo : panel, photo != nullptr ? photo->aspect() : kDesignW / kDesignH, "MPC3000", juce::Colour (0xffc8302a));
    auto& bar = ed->getBar();
    auto* procPtr = &proc;
    bar.isOn = [procPtr] { return procPtr->powered(); };
    bar.setOn = [procPtr, panel] (bool on) { procPtr->setPowered (on); panel->repaint(); };
    bar.statusText = [procPtr] { return procPtr->powered() ? procPtr->bridge.statusText() : juce::String ("Apagada: pulsa el boton de encendido"); };
    bar.add ({ "Sistema y discos...", "MPC.SYS, motor, disquete, disco SCSI y programas con WAV/MP3", [panel] (juce::Component&) { panel->showCoreMenu(); }, {} });
    bar.add ({ "Pantalla grande", "Abre la pantalla de la MPC en grande en otra ventana (o haz clic en la pantalla)", [panel] (juce::Component&) { panel->toggleBigLcd(); },
               [panel] { return panel->bigLcdOpen(); } });
    xstudio::addCommonItems (bar, proc, proc.recorder, "MPC3000", ".mpc3k");
    bar.add ({ "MIDI...", "Controladores MIDI (los pads de la MPK mini tocan los pads 1-16)",
        [] (juce::Component& b)
        {
            juce::AudioDeviceManager* dm = nullptr;
           #if JucePlugin_Build_Standalone
            if (auto* holder = juce::StandalonePluginHolder::getInstance()) dm = &holder->deviceManager;
           #endif
            xstudio::midiDevicesMenu (b, dm, "Dentro de XStudio o de un DAW, el MIDI lo reparte el anfitrion");
        }, {} });
    bar.refresh();
    return ed;
}
} // namespace mpc3000
