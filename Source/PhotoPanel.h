// Panel hecho con la foto de la maquina, sin retocarla: encima viven sus teclas, luces, deslizadores, perillas, pantalla y teclado.
// Coordenadas = pixeles de la foto. Las funciones que la foto no tiene van en una franja aparte, debajo.
#pragma once
#include "PadLibrary.h"
#include "MachineFiles.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <deque>
#include <functional>
#include <set>

namespace xstudio
{
class PhotoPanel : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    using Rect = juce::Rectangle<float>;
    struct Key { Rect r; std::function<void (bool)> press; std::function<bool()> lit; juce::Colour led; Rect ledAt; juce::String text, tip; int code = 0; enum Mode { Normal, UntilNext, Hold } mode = Normal; std::function<void (const juce::File&)> drop; std::function<juce::String()> padName; std::function<void()> menu; bool down = false, latched = false; float round = 3; std::function<juce::String()> tag; juce::String shownTag; };   // tag: rotulo pequeno en la esquina (la nota del controlador que toca ese pad)
    struct Slide { Rect cap; float y0, y1; std::function<float()> get; std::function<void (float)> set; float slot = 6; int dx = 0, dy = 0; juce::String tip; float pad = 5; float home = -1; bool spring = false, blend = false; std::function<void()> menu; float shown = -9; };   // y0 = centro del mando arriba, y1 = abajo; dx, dy = desplazamiento hasta un trozo limpio de la foto
    struct Turn { float x, y, r; std::function<float()> get; std::function<void (float)> set; float photo = 0.5f; juce::String tip; float home = -1; std::function<void()> menu; float shown = -9; bool drawn = false; };
    struct Light { float x, y, r; juce::Colour c; std::function<bool()> on; bool litInPhoto = false; float ry = 0; int shown = -1; };   // ry > 0: luz rectangular
    struct Screen { Rect r; std::function<void (juce::Graphics&, Rect)> draw; std::function<uint32_t()> version; std::function<void (juce::Point<float>)> click; uint32_t shown = ~0u; };
    struct Wheel { Rect r; bool spring; std::function<void (float)> set; float v = 0; };   // rueda o palanca: 0-1; con muelle, reposo en 0,5

    PhotoPanel (juce::AudioProcessor& p, const juce::Image& picture, juce::Rectangle<int> window, float extra = 0) : AudioProcessorEditor (p), photo (picture), view (window.toFloat()), strip (extra)
    {
        setWantsKeyboardFocus (true); setOpaque (true); const float w = view.getWidth(), h = view.getHeight() + strip; float k = 1.3f;
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) k = juce::jmin ((float) d->userArea.getWidth() * 0.94f / w, (float) d->userArea.getHeight() * 0.86f / h);
        setSize (juce::roundToInt (w * juce::jmax (0.6f, k)), juce::roundToInt (h * juce::jmax (0.6f, k)));
    }
    float aspect() const { return view.getWidth() / (view.getHeight() + strip); }
    static Rect box (float cx, float cy, float w, float h) { return { cx - w / 2, cy - h / 2, w, h }; }
    // la franja de abajo empieza aqui (en pixeles de la foto)
    float stripY() const { return view.getBottom(); } Rect window() const { return view; }

    Key& key (Rect r, std::function<void (bool)> press, const juce::String& tip = {}, int code = 0) { keys.push_back ({}); auto& k = keys.back(); k.r = r; k.press = std::move (press); k.tip = tip; k.code = code; return k; }
    Key& button (Rect r, const juce::String& text, std::function<void (bool)> press, const juce::String& tip = {}, int code = 0) { auto& k = key (r, std::move (press), tip, code); k.text = text; return k; }   // dibujada (para la franja)
    void light (float x, float y, float r, juce::Colour c, std::function<bool()> on, bool litInPhoto = false, float ry = 0) { lights.push_back ({ x, y, r, c, std::move (on), litInPhoto, ry }); }
    Slide& slide (Rect cap, float y0, float y1, std::function<float()> get, std::function<void (float)> set, const juce::String& tip = {}, float slot = 6, int dx = 0, int dy = 0) { slides.push_back ({ cap, y0, y1, std::move (get), std::move (set), slot, dx, dy, tip }); return slides.back(); }
    Turn& turn (float x, float y, float r, float inPhoto, std::function<float()> get, std::function<void (float)> set, const juce::String& tip = {}) { turns.push_back ({ x, y, r, std::move (get), std::move (set), inPhoto, tip }); return turns.back(); }
    // perilla dibujada, con su rotulo (para la franja)
    Turn& dial (float x, float y, float r, const juce::String& name, std::function<float()> get, std::function<void (float)> set, const juce::String& tip = {}) { turns.push_back ({ x, y, r, std::move (get), std::move (set), 0.5f, tip.isEmpty() ? name : tip }); turns.back().drawn = true; label ({ x - r * 2.2f, y + r + 2, r * 4.4f, 11 }, name, 7.5f); return turns.back(); }
    // el nombre del preset en la barra de la foto: se lee el de verdad y al pulsarlo sale la lista
    void title (Rect r, std::function<juce::String()> text, std::function<void()> menu, juce::Colour back = juce::Colour (0xff232425))
    {
        screen (r, [text] { return (uint32_t) text().hashCode(); }, [text, back] (juce::Graphics& g, Rect b) { g.setColour (back); g.fillRoundedRectangle (b, 3); g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (b.getHeight() * 0.72f)); const float h = b.getHeight(); g.drawFittedText (text(), b.reduced (h * 0.4f, 0).withTrimmedRight (h).toNearestInt(), juce::Justification::centredLeft, 1, 0.6f); juce::Path p; const auto c = juce::Point<float> (b.getRight() - h * 0.8f, b.getCentreY()); p.startNewSubPath (c.x - h * 0.2f, c.y - h * 0.1f); p.lineTo (c.x, c.y + h * 0.12f); p.lineTo (c.x + h * 0.2f, c.y - h * 0.1f); g.strokePath (p, juce::PathStrokeType (h * 0.09f)); }, [menu] (juce::Point<float>) { menu(); });
    }
    juce::PopupMenu::Options menuAt (Rect r) { return juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (S (r).toNearestInt())); }
    void screen (Rect r, std::function<uint32_t()> version, std::function<void (juce::Graphics&, Rect)> draw, std::function<void (juce::Point<float>)> click = {}) { screens.push_back ({ r, std::move (draw), std::move (version), std::move (click) }); }
    void wheel (Rect r, bool spring, std::function<void (float)> set) { wheels.push_back ({ r, spring, std::move (set), spring ? 0.5f : 0.0f }); }
    void label (Rect r, const juce::String& t, float size = 9, juce::Colour c = juce::Colour (0xffd9d9d6)) { labels.push_back ({ r, t, size, c }); }
    // teclado de la foto: de x0 a x1 caben 'whites' teclas blancas desde la nota 'first' (tiene que ser blanca)
    void piano (float x0, float x1, float top, float blackBottom, float bottom, int first, int whites, std::function<void (int, float)> on, std::function<void (int)> off, std::function<bool (int)> isOn = {})
    {
        pn = { x0, x1, top, blackBottom, bottom, first, whites, std::move (on), std::move (off), std::move (isOn) }; hasPiano = true;
    }
    std::function<void()> tick;                                  // 30 veces por segundo
    std::function<bool (int, bool)> computerKey;                 // (codigo, abajo): teclas del ordenador que no son de ningun boton
    std::function<juce::String()> warning;                       // si no esta vacio, se escribe sobre la pantalla
    void say (const juce::String& s) { message = s; until = juce::Time::getMillisecondCounter() + 4000; repaint(); }
    void ready (int hz = 30) { prepareCaps(); setOpaque (true); startTimerHz (hz); }
    void letGo() { for (auto& k : keys) if (k.down && (k.latched)) release (k); }
    bool isHeld (const Key& k) const { return k.down; }
    std::deque<Key>& allKeys() { return keys; }

    ~PhotoPanel() override { stopTimer(); if (mouseNote >= 0) pn.off (mouseNote); for (auto& k : keys) if (k.down && k.press) k.press (false); for (int c : typed) if (computerKey) computerKey (c, false); }

    //--- dibujo
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1b1c1e)); const float s = scale(); const auto at = [this] (float k) { return juce::AffineTransform::scale (k).translated (-view.getX() * k, -view.getY() * k); };
        // la foto se guarda al tamano real de la pantalla (con el escalado de Windows); bajo la lupa se dibuja directa, con todo su detalle
        const float px = g.getInternalContext().getPhysicalPixelScaleFactor(), mine = getPeer() != nullptr ? (float) getPeer()->getPlatformScaleFactor() : 1.0f; g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        if (px > mine * 1.2f) { juce::Graphics::ScopedSaveState st (g); g.reduceClipRegion (S (view).toNearestInt()); g.drawImageTransformed (clean, at (s)); }
        else
        {
            const int w = juce::jmax (1, juce::roundToInt ((float) getWidth() * mine));
            if (scaled.getWidth() != w) { scaled = juce::Image (juce::Image::RGB, w, juce::jmax (1, juce::roundToInt (view.getHeight() * s * mine)), false); juce::Graphics h (scaled); h.setImageResamplingQuality (juce::Graphics::highResamplingQuality); h.drawImageTransformed (clean, at (s * mine)); }
            if (mine == 1.0f) g.drawImageAt (scaled, 0, 0); else g.drawImageTransformed (scaled, juce::AffineTransform::scale (1.0f / mine));
        }
        if (strip > 0) { const auto r = S ({ view.getX(), view.getBottom(), view.getWidth(), strip }); g.setGradientFill (juce::ColourGradient (juce::Colour (0xff303236), 0, r.getY(), juce::Colour (0xff1c1d20), 0, r.getBottom(), false)); g.fillRect (r); g.setColour (juce::Colours::black); g.fillRect (r.withHeight (1.5f)); }
        const auto clip = g.getClipBounds().toFloat();
        for (auto& l : labels) { const auto r = S (l.r); if (! clip.intersects (r)) continue; g.setColour (l.c); g.setFont (juce::FontOptions (l.size * s * 1.25f, juce::Font::bold)); g.drawFittedText (l.t, r.toNearestInt(), juce::Justification::centred, 2, 0.6f); }
        for (auto& w : screens) { const auto r = S (w.r); if (! clip.intersects (r)) continue; juce::Graphics::ScopedSaveState st (g); g.reduceClipRegion (r.toNearestInt()); w.draw (g, r); }
        for (auto& w : slides) if (clip.intersects (S (track (w)))) drawSlide (g, w, s);
        for (auto& w : turns) if (clip.intersects (S (box (w.x, w.y, w.r * 2.6f, w.r * 2.6f)))) drawTurn (g, w, s);
        for (auto& k : keys) if (clip.intersects (S (k.r).expanded (3))) drawKey (g, k, s);
        for (auto& l : lights) { const auto r = S (box (l.x, l.y, l.r * 6, l.r * 6)); if (! clip.intersects (r)) continue; lamp (g, l, l.on(), s); }
        for (auto& w : wheels) { const float p = w.spring ? 0.5f : 0.0f; if (std::abs (w.v - p) < 0.004f) continue; const auto r = S (w.r); g.setColour (juce::Colours::white.withAlpha (0.55f)); g.fillRect (r.getX(), r.getBottom() - w.v * r.getHeight() - s, r.getWidth(), 2 * s); }
        if (hasPiano) drawPiano (g, s);
        const auto warn = warning ? warning() : juce::String(); const auto text = juce::Time::getMillisecondCounter() < until ? message : warn;
        if (text.isNotEmpty()) { const auto r = S ({ view.getCentreX() - view.getWidth() * 0.36f, view.getBottom() - 34, view.getWidth() * 0.72f, 26 }); g.setColour (juce::Colours::black.withAlpha (0.78f)); g.fillRoundedRectangle (r, 5 * s); g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (13 * s)); g.drawFittedText (text, r.reduced (8 * s, 0).toNearestInt(), juce::Justification::centred, 2, 0.6f); }
    }
    void resized() override { scaled = {}; }

    //--- raton
    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus(); const auto p = P (e.position); held = nullptr; slideAt = nullptr; turnAt = nullptr; wheelAt = nullptr;
        for (auto& k : keys) if (k.r.expanded (1).contains (p)) { if (e.mods.isPopupMenu()) { if (k.menu) k.menu(); else { if (k.down) release (k); else { k.latched = true; push (k); } } return; } click (k); return; }
        for (auto& w : turns) if (p.getDistanceFrom ({ w.x, w.y }) <= w.r * 1.15f) { if (e.mods.isPopupMenu() && w.menu) { w.menu(); return; } turnAt = &w; start = w.get(); tell (w); return; }
        for (auto& w : slides) if (track (w).expanded (3, 4).contains (p)) { if (e.mods.isPopupMenu() && w.menu) { w.menu(); return; } slideAt = &w; if (! w.cap.withCentre ({ w.cap.getCentreX(), capY (w) }).expanded (2).contains (p)) put (w, (w.y1 - p.y) / (w.y1 - w.y0)); start = w.get(); tell (w); return; }
        for (auto& w : wheels) if (w.r.contains (p)) { wheelAt = &w; start = w.v; return; }
        for (auto& w : screens) if (w.click && w.r.contains (p)) { w.click ({ (p.x - w.r.getX()) / w.r.getWidth(), (p.y - w.r.getY()) / w.r.getHeight() }); return; }
        if (hasPiano) if (const int n = noteAt (p); n >= 0) { mouseNote = n; pn.on (n, velocity (n, p)); repaint(); return; }
        if (auto* v = findParentComponentOfClass<juce::Viewport>(); v != nullptr && (v->canScrollHorizontally() || v->canScrollVertically())) { panning = true; panFrom = v->getViewPosition(); panMouse = e.getScreenPosition(); setMouseCursor (juce::MouseCursor::DraggingHandCursor); }      // agrandada: arrastrar el fondo la mueve
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (panning) { if (auto* v = findParentComponentOfClass<juce::Viewport>()) v->setViewPosition (panFrom - (e.getScreenPosition() - panMouse)); return; }
        const float d = (float) -e.getDistanceFromDragStartY() / scale();
        if (slideAt != nullptr) put (*slideAt, start + d / (slideAt->y1 - slideAt->y0)); else if (turnAt != nullptr) { turnAt->set (juce::jlimit (0.0f, 1.0f, start + d / (e.mods.isShiftDown() ? 500.0f : 110.0f))); tell (*turnAt); }
        else if (wheelAt != nullptr) { wheelAt->v = juce::jlimit (0.0f, 1.0f, start + d / wheelAt->r.getHeight()); wheelAt->set (wheelAt->v); repaint (S (wheelAt->r).toNearestInt().expanded (2)); }
        else if (mouseNote >= 0) { const auto p = P (e.position); if (const int n = noteAt (p); n >= 0 && n != mouseNote) { pn.off (mouseNote); mouseNote = n; pn.on (n, velocity (n, p)); repaint(); } }
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (panning) { panning = false; setMouseCursor (juce::MouseCursor::NormalCursor); return; }
        if (held != nullptr) { auto* k = held; held = nullptr; if (! k->latched) { release (*k); for (auto& o : keys) if (o.down && o.latched && o.mode == Key::UntilNext && &o != k) release (o); } }
        if (slideAt != nullptr && slideAt->spring) put (*slideAt, slideAt->home); if (wheelAt != nullptr && wheelAt->spring) { wheelAt->v = 0.5f; wheelAt->set (0.5f); repaint (S (wheelAt->r).toNearestInt().expanded (2)); }
        slideAt = nullptr; turnAt = nullptr; wheelAt = nullptr; if (mouseNote >= 0) { pn.off (mouseNote); mouseNote = -1; repaint(); }
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override { const auto p = P (e.position); for (auto& w : turns) if (w.home >= 0 && p.getDistanceFrom ({ w.x, w.y }) <= w.r * 1.15f) { w.set (w.home); tell (w); } for (auto& w : slides) if (w.home >= 0 && ! w.spring && track (w).contains (p)) put (w, w.home); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& d) override
    {
        if (e.mods.isCtrlDown() || e.mods.isCommandDown()) return;      // zoom: lo lleva quien contiene el panel
        const auto p = P (e.position); for (auto& w : turns) if (p.getDistanceFrom ({ w.x, w.y }) <= w.r * 1.3f) { w.set (juce::jlimit (0.0f, 1.0f, w.get() + d.deltaY * 0.12f)); tell (w); return; }
        for (auto& w : slides) if (! w.spring && track (w).expanded (3).contains (p)) { put (w, w.get() + d.deltaY * 0.12f); tell (w); return; }
        juce::AudioProcessorEditor::mouseWheelMove (e, d);      // sobre el fondo, desplaza la vista
    }
    void mouseMove (const juce::MouseEvent& e) override { const auto p = P (e.position); bool hand = false; for (auto& k : keys) hand = hand || k.r.contains (p); for (auto& w : turns) hand = hand || p.getDistanceFrom ({ w.x, w.y }) <= w.r; for (auto& w : slides) hand = hand || track (w).contains (p); setMouseCursor (hand ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }

    //--- teclado del ordenador
    bool keyPressed (const juce::KeyPress& k) override
    {
        int c = k.getKeyCode(); if (c >= 'a' && c <= 'z') c -= 32; if (k.getModifiers().isCommandDown() || k.getModifiers().isCtrlDown()) return false; if (typed.count (c) != 0) return true;
        for (auto& b : keys) if (b.code == c && c != 0) { typed.insert (c); push (b); return true; } if (computerKey && computerKey (c, true)) { typed.insert (c); return true; } return false;
    }
    bool keyStateChanged (bool) override
    {
        for (auto it = typed.begin(); it != typed.end();) { const int c = *it; if (juce::KeyPress::isKeyCurrentlyDown (c)) { ++it; continue; } it = typed.erase (it); bool mine = false; for (auto& b : keys) if (b.code == c) { release (b); mine = true; } if (! mine && computerKey) computerKey (c, false); }
        return false;
    }
    //--- arrastrar sonidos a una tecla
    static bool sound (const juce::String& f) { return juce::File (f).hasFileExtension ("wav;mp3;aif;aiff;flac;ogg"); }
    bool isInterestedInFileDrag (const juce::StringArray& f) override { bool any = false; for (auto& k : keys) any = any || k.drop != nullptr; return any && f.size() > 0 && sound (f[0]); }
    void filesDropped (const juce::StringArray& f, int x, int y) override { const auto p = P ({ (float) x, (float) y }); for (auto& k : keys) if (k.drop && k.r.expanded (6).contains (p)) { k.drop (juce::File (f[0])); break; } over = nullptr; repaint(); }
    void fileDragMove (const juce::StringArray&, int x, int y) override { const auto p = P ({ (float) x, (float) y }); const Key* o = nullptr; for (auto& k : keys) if (k.drop && k.r.expanded (6).contains (p)) o = &k; if (o != over) { over = o; repaint(); } }
    void fileDragExit (const juce::StringArray&) override { over = nullptr; repaint(); }
    std::function<void (Key&)> onClick;                          // para reglas propias de cada maquina antes de pulsar (si devuelve con k.down cambiado no se toca)

    float scale() const { return (float) getWidth() / view.getWidth(); }
    Rect S (Rect r) const { const float s = scale(); return { (r.getX() - view.getX()) * s, (r.getY() - view.getY()) * s, r.getWidth() * s, r.getHeight() * s }; }
    void push (Key& k) { if (k.down) return; k.down = true; if (k.press) k.press (true); repaint (S (k.r).expanded (4).toNearestInt()); }
    void release (Key& k) { k.latched = false; if (! k.down) return; k.down = false; if (k.press) k.press (false); repaint (S (k.r).expanded (4).toNearestInt()); }

    // letra de matriz de puntos 5x7 para las pantallas
    static void dots (juce::Graphics& g, Rect r, int columns, int rows, juce::Colour on, juce::Colour off, const std::function<uint8_t (int col, int row, int line)>& bits)
    {
        const float cw = r.getWidth() / (float) columns, ch = r.getHeight() / (float) rows, px = cw / 6, py = ch / 9;
        for (int y = 0; y < rows; ++y) for (int x = 0; x < columns; ++x) for (int l = 0; l < 8; ++l) { const uint8_t b = bits (x, y, l); for (int c = 0; c < 5; ++c) { const bool o = b >> (4 - c) & 1; if (! o && off.isTransparent()) continue; g.setColour (o ? on : off); g.fillRect (r.getX() + (float) x * cw + (float) c * px, r.getY() + (float) y * ch + (float) l * py + py * 0.5f, px * 0.9f, py * 0.9f); } }
    }
private:
    struct Label { Rect r; juce::String t; float size; juce::Colour c; };
    struct Piano { float x0 = 0, x1 = 0, top = 0, mid = 0, bottom = 0; int first = 48, whites = 1; std::function<void (int, float)> on; std::function<void (int)> off; std::function<bool (int)> isOn; } pn;
    juce::Point<float> P (juce::Point<float> p) const { return { p.x / scale() + view.getX(), p.y / scale() + view.getY() }; }
    Rect track (const Slide& w) const { return { w.cap.getX(), w.y0 - w.cap.getHeight() / 2, w.cap.getWidth(), w.y1 - w.y0 + w.cap.getHeight() }; }
    float capY (const Slide& w) const { return w.y1 - juce::jlimit (0.0f, 1.0f, w.get()) * (w.y1 - w.y0); }
    void put (Slide& w, float v) { w.set (juce::jlimit (0.0f, 1.0f, v)); repaint (S (track (w)).expanded (4).toNearestInt()); }
    template <typename W> void tell (const W& w) { if (w.tip.isNotEmpty()) { message = w.tip + "   " + juce::String (juce::roundToInt (w.get() * 100)) + " %"; until = juce::Time::getMillisecondCounter() + 1200; } repaint(); }
    void click (Key& k)
    {
        if (onClick) { const bool was = k.down; onClick (k); if (k.down != was) return; }
        if (k.down) { release (k); return; } if (k.mode != Key::Normal) k.latched = true; held = &k; push (k);
        if (k.drop && k.padName) { PadTarget t; t.owner = this; t.title = k.padName(); t.put = [this, &k] (const juce::File& f) { k.drop (f); }; t.listen = hear; t.status = padStatus; PadLibraryWindow::clicked (std::move (t)); }      // y se abre la libreria para cambiarle el sonido
    }
public:
    // para las pruebas: pulsa y suelta el pad n (los que admiten un sonido) como con el raton
    bool clickPad (int n) { for (auto& k : keys) if (k.drop && k.padName && n-- == 0) { click (k); juce::Timer::callAfterDelay (120, [s = juce::Component::SafePointer<PhotoPanel> (this), &k] { if (s != nullptr) s->release (k); }); return true; } return false; }
    std::function<void (std::vector<float>, double)> hear; std::function<juce::String()> padStatus;
private:
    // quita de la copia de la foto los mandos que se mueven: su fondo sale de un trozo limpio de la misma foto
    void prepareCaps()
    {
        clean = photo.createCopy(); juce::Graphics g (clean);
        for (auto& w : slides)
        {
            const auto c = w.cap.expanded (juce::jmin (3.0f, w.pad), w.pad).toNearestInt(); g.setOpacity (1); if (w.dx != 0 || w.dy != 0) g.drawImage (photo, c.getX(), c.getY(), c.getWidth(), c.getHeight(), c.getX() + w.dx, c.getY() + w.dy, c.getWidth(), c.getHeight());
            // fondo liso con sombras: cada columna va de lo que hay encima del mando a lo que hay debajo (las de la ranura copian la de al lado)
            if (w.blend) for (int x = c.getX(); x < c.getRight(); ++x)
            {
                const float mid = w.cap.getCentreX(), half = w.slot / 2 + 5; const int from = std::abs ((float) x - mid) < half ? juce::roundToInt (mid + (x < mid ? -half : half)) : x; const auto top = photo.getPixelAt (from, c.getY() - 1), low = photo.getPixelAt (from, c.getBottom() + 6);
                for (int y = c.getY(); y < c.getBottom() + 6; ++y) { g.setColour (top.interpolatedWith (low, (float) (y - c.getY()) / (float) (c.getHeight() + 6))); g.fillRect (x, y, 1, 1); }
            }
            if (w.slot > 0) { g.setColour (juce::Colour (0xff0b0b0c)); g.fillRoundedRectangle (box (w.cap.getCentreX(), (w.y0 + w.y1) / 2, w.slot, w.y1 - w.y0 + w.cap.getHeight() * 0.6f), 2); }
        }
    }
    void drawSlide (juce::Graphics& g, Slide& w, float s)
    {
        const float y = capY (w); const auto src = w.cap.toNearestInt(); const auto d = S (w.cap.withCentre ({ w.cap.getCentreX(), y })); g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (d.translated (0, 2.5f * s), 2 * s); g.setOpacity (1);
        g.drawImage (photo, juce::roundToInt (d.getX()), juce::roundToInt (d.getY()), juce::roundToInt (d.getWidth()), juce::roundToInt (d.getHeight()), src.getX(), src.getY(), src.getWidth(), src.getHeight());
    }
    void drawTurn (juce::Graphics& g, Turn& w, float s)
    {
        if (w.drawn)
        {
            const auto b = S (box (w.x, w.y, w.r * 2, w.r * 2)); g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillEllipse (b.translated (0, 2 * s)); g.setGradientFill (juce::ColourGradient (juce::Colour (0xff5b5e63), b.getX(), b.getY(), juce::Colour (0xff18191b), b.getRight(), b.getBottom(), false)); g.fillEllipse (b); g.setColour (juce::Colour (0xff2b2d30)); g.fillEllipse (b.reduced (b.getWidth() * 0.16f));
            const float q = juce::MathConstants<float>::pi * (-0.75f + 1.5f * juce::jlimit (0.0f, 1.0f, w.get())); const auto c = b.getCentre(); g.setColour (juce::Colours::white); g.drawLine (c.x + std::sin (q) * b.getWidth() * 0.12f, c.y - std::cos (q) * b.getWidth() * 0.12f, c.x + std::sin (q) * b.getWidth() * 0.44f, c.y - std::cos (q) * b.getWidth() * 0.44f, 2 * s); return;
        }
        const float a = (juce::jlimit (0.0f, 1.0f, w.get()) - w.photo) * juce::MathConstants<float>::pi * 1.5f; if (std::abs (a) < 0.002f) return;
        juce::Graphics::ScopedSaveState st (g); juce::Path c; c.addEllipse (S (box (w.x, w.y, w.r * 2, w.r * 2))); g.reduceClipRegion (c); g.setOpacity (1); g.drawImageTransformed (photo, juce::AffineTransform::rotation (a, w.x, w.y).translated (-view.getX(), -view.getY()).scaled (s));
    }
    static void glow (juce::Graphics& g, Rect r, juce::Colour c, float s) { g.setGradientFill (juce::ColourGradient (c.withAlpha (0.55f), r.getCentreX(), r.getCentreY(), c.withAlpha (0.0f), r.getCentreX() + r.getWidth() / 2 + 6 * s, r.getCentreY(), true)); g.fillEllipse (r.expanded (6 * s)); }
    void lamp (juce::Graphics& g, const Light& l, bool on, float s)
    {
        const float x = l.x, y = l.y, rx = l.r, ry = l.r; const auto c = l.c; const bool litInPhoto = l.litInPhoto;
        if (l.ry > 0) { const auto b = S (box (x, y, rx * 2, l.ry * 2)); if (on) { glow (g, b, c, s); g.setColour (c); g.fillRoundedRectangle (b, s); g.setColour (juce::Colours::white.withAlpha (0.65f)); g.fillRoundedRectangle (b.reduced (b.getWidth() * 0.22f, b.getHeight() * 0.25f), s); } else if (litInPhoto) { g.setColour (juce::Colour (0xff2a2020)); g.fillRoundedRectangle (b.expanded (s), s); g.setColour (juce::Colour (0xff4a2624)); g.fillRoundedRectangle (b.reduced (s), s); } return; }
        const auto r = S (box (x, y, rx * 2, ry * 2)); if (on) { glow (g, r, c, s); g.setColour (c.brighter (0.5f)); g.fillEllipse (r); g.setColour (juce::Colours::white.withAlpha (0.7f)); g.fillEllipse (r.reduced (r.getWidth() * 0.3f, r.getHeight() * 0.3f)); } else if (litInPhoto) { g.setColour (c.darker (2.4f)); g.fillEllipse (r.expanded (1.5f * s)); }
    }
    void drawKey (juce::Graphics& g, const Key& k, float s)
    {
        const auto r = S (k.r);
        if (k.text.isNotEmpty())
        {
            const bool lit = k.lit && k.lit(); auto b = r.reduced (1); g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (b.translated (0, 2 * s), 3 * s); const auto base = juce::Colour (lit ? 0xffb8472a : 0xff4a4d52); g.setGradientFill (juce::ColourGradient (base.brighter (0.15f), 0, b.getY(), base.darker (0.5f), 0, b.getBottom(), false)); if (k.down) b.translate (0, 1.5f * s); g.fillRoundedRectangle (b, 3 * s);
            g.setColour (juce::Colours::white.withAlpha (k.down ? 0.9f : 0.18f)); g.drawRoundedRectangle (b, 3 * s, k.down ? 1.6f * s : 1.0f); g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (juce::jmin (juce::jmax (11.0f * s, 10.5f), b.getHeight() * 0.5f), juce::Font::bold)); g.drawFittedText (k.text, b.reduced (2 * s, 0).toNearestInt(), juce::Justification::centred, 2, 0.6f); return;
        }
        if (k.down) { g.setColour (juce::Colours::black.withAlpha (0.38f)); g.fillRoundedRectangle (r, k.round * s); g.setColour (juce::Colours::white.withAlpha (k.latched ? 0.9f : 0.35f)); g.drawRoundedRectangle (r.reduced (0.7f), k.round * s, (k.latched ? 2.0f : 1.0f) * s); }
        if (over == &k) { g.setColour (juce::Colour (0xff27b7e8)); g.drawRoundedRectangle (r.expanded (2), k.round * s, 2.5f * s); }
        if (k.lit && k.lit()) { if (k.ledAt.isEmpty()) { g.setColour (k.led.withAlpha (0.45f)); g.fillRoundedRectangle (r, k.round * s); } else { const auto l = S (k.ledAt); glow (g, l, k.led, s); g.setColour (k.led.brighter (0.4f)); g.fillRoundedRectangle (l, 1.5f * s); } }
        if (k.shownTag.isNotEmpty())
        {
            const auto b = juce::Rectangle<float> (r.getRight() - 25 * s, r.getY() + 3 * s, 22 * s, 13 * s); g.setColour (juce::Colours::black.withAlpha (0.72f)); g.fillRoundedRectangle (b, 3 * s);
            g.setColour (juce::Colour (0xff56e0ff)); g.setFont (juce::FontOptions (11 * s, juce::Font::bold)); g.drawText (k.shownTag, b, juce::Justification::centred);
        }
    }
    static bool black (int n) { return ((1 << (n % 12)) & 0x54a) != 0; }
    Rect keyArea (int note) const { int i = 0; for (int n = pn.first; n < note; ++n) i += ! black (n); const float w = (pn.x1 - pn.x0) / (float) pn.whites, x = pn.x0 + (float) i * w; return black (note) ? Rect (x - w * 0.3f, pn.top, w * 0.6f, pn.mid - pn.top) : Rect (x, pn.top, w, pn.bottom - pn.top); }
    int lastNote() const { int n = pn.first, w = 0; for (; w < pn.whites; ++n) w += ! black (n); return n - 1; }
    int noteAt (juce::Point<float> p) const { if (p.y < pn.top || p.y > pn.bottom || p.x < pn.x0 || p.x > pn.x1) return -1; for (int pass = 0; pass < 2; ++pass) for (int n = pn.first; n <= lastNote(); ++n) if (black (n) == (pass == 0) && keyArea (n).contains (p)) return n; return -1; }
    float velocity (int n, juce::Point<float> p) const { const auto r = keyArea (n); return juce::jlimit (0.35f, 1.0f, 0.4f + 0.65f * (p.y - r.getY()) / r.getHeight()); }
    void drawPiano (juce::Graphics& g, float s)
    {
        const auto all = S ({ pn.x0, pn.top, pn.x1 - pn.x0, pn.bottom - pn.top }); if (! g.getClipBounds().toFloat().intersects (all)) return;
        for (int n = pn.first; n <= lastNote(); ++n) { if (! (pn.isOn ? pn.isOn (n) : n == mouseNote)) continue; auto r = S (keyArea (n)); if (black (n)) { g.setColour (juce::Colour (0xff39c5bb).withAlpha (0.55f)); g.fillRoundedRectangle (r.reduced (1.5f * s, 0), 2 * s); } else { juce::Path p; p.addRectangle (r.reduced (1 * s, 0)); juce::Graphics::ScopedSaveState st (g); for (int b : { n - 1, n + 1 }) if (b >= pn.first && b <= lastNote() && black (b)) g.excludeClipRegion (S (keyArea (b)).toNearestInt()); g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.28f), 0, r.getY(), juce::Colour (0xff39c5bb).withAlpha (0.45f), 0, r.getBottom(), false)); g.fillPath (p); } }
    }
    void timerCallback() override
    {
        if (tick) tick(); for (auto& w : screens) if (const auto v = w.version(); v != w.shown) { w.shown = v; repaint (S (w.r).toNearestInt()); }
        for (auto& l : lights) if (const int v = l.on(); v != l.shown) { l.shown = v; repaint (S (box (l.x, l.y, l.r * 8, l.r * 8)).toNearestInt()); }
        for (auto& w : slides) if (const float v = w.get(); std::abs (v - w.shown) > 0.002f) { w.shown = v; repaint (S (track (w)).expanded (5).toNearestInt()); }
        for (auto& w : turns) if (const float v = w.get(); std::abs (v - w.shown) > 0.002f) { w.shown = v; repaint (S (box (w.x, w.y, w.r * 2.4f, w.r * 2.4f)).toNearestInt()); }
        size_t i = 0; lits.resize (keys.size(), false); for (auto& k : keys) { const bool v = k.lit && k.lit(); if (k.tag) if (const auto t = k.tag(); t != k.shownTag) { k.shownTag = t; repaint (S (k.r).expanded (4).toNearestInt()); } if (v != lits[i]) { lits[i] = v; repaint (S (k.r.getUnion (k.ledAt.isEmpty() ? k.r : k.ledAt)).expanded (8).toNearestInt()); } ++i; }
        if (hasPiano && pn.isOn) { juce::BigInteger b; for (int n = pn.first; n <= lastNote(); ++n) if (pn.isOn (n)) b.setBit (n); if (b != shownNotes) { shownNotes = b; repaint (S ({ pn.x0, pn.top, pn.x1 - pn.x0, pn.bottom - pn.top }).toNearestInt().expanded (2)); } }
        if (until != 0 && juce::Time::getMillisecondCounter() > until) { until = 0; repaint(); }
    }
    juce::Image photo, clean, scaled; Rect view; float strip; std::deque<Key> keys; std::deque<Slide> slides; std::deque<Turn> turns; std::deque<Light> lights; std::deque<Screen> screens; std::deque<Wheel> wheels; std::deque<Label> labels; std::vector<bool> lits; bool hasPiano = false;
    bool panning = false; juce::Point<int> panFrom, panMouse; Key* held = nullptr; const Key* over = nullptr; Slide* slideAt = nullptr; Turn* turnAt = nullptr; Wheel* wheelAt = nullptr; float start = 0; int mouseNote = -1; std::set<int> typed; juce::BigInteger shownNotes; juce::String message; juce::uint32 until = 0;
};
}
