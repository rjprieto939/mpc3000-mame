// La MPC3000 con la foto del usuario como panel. Los menus y la pantalla grande son los del MPC3000Editor, que va escondido detras.
#pragma once
#include "PhotoPanel.h"
#include "PluginEditor.h"

namespace mpc3000
{
inline xstudio::PhotoPanel* makeMpcPhoto (MPC3000AudioProcessor& proc, MPC3000Editor*& menus)
{
    using Q = xstudio::PhotoPanel; using KP = juce::KeyPress; using B = Button; const auto im = xstudio::MachineFiles::picture ("mpc3000"); if (! im.isValid()) return nullptr;
    auto* p = new Q (proc, im, { 57, 79, 910, 866 }); auto* c = &proc.controller; auto brain = std::make_shared<std::unique_ptr<MPC3000Editor>> (std::make_unique<MPC3000Editor> (proc)); menus = brain->get(); p->addChildComponent (menus); menus->setBounds (20, 20, 40, 40);
    auto key = [p, c] (B b, float x, float y, float w, float h, const char* tip = "", int code = 0) -> Q::Key& { return p->key (Q::box (x, y, w, h), [c, b] (bool d) { d ? c->buttonDown (b) : c->buttonUp (b); }, tip, code); };
    const B side[5] = { B::PadBank, B::FullLevel, B::SixteenLevels, B::Assign, B::After }; const float sy[5] = { 503, 546, 590, 641, 685 }; for (int i = 0; i < 5; ++i) key (side[i], 140.5f, sy[i], 32, 18);
    for (int i = 0; i < 4; ++i) key ((B) ((int) B::Soft1 + i), 272 + (float) i * 66.3f, 428, 32, 18, "", KP::F1Key + i);
    const B pad[12] = { B::Num7, B::Num8, B::Num9, B::Num4, B::Num5, B::Num6, B::Num1, B::Num2, B::Num3, B::Num0, B::Dot, B::Enter }; for (int i = 0; i < 12; ++i) key (pad[i], 621.5f + (float) (i % 3) * 41.2f, 268 + (float) (i / 3) * 45.6f, 32, 18, "", i == 11 ? KP::returnKey : 0); key (B::Minus, 642, 466, 32, 18, "", '-'); key (B::Plus, 683, 466, 32, 18, "", '+');
    const B cmd[15] = { B::Disk, B::ProgramSounds, B::MixerEffects, B::Midi, B::Song, B::Other, B::SeqEdit, B::StepEdit, B::EditLoop, B::TempoSync, B::Transpose, B::SimulSeq, B::AutoPunch, B::CountIn, B::WaitFor }; for (int i = 0; i < 15; ++i) key (cmd[i], 789 + (float) (i % 3) * 41.3f, 268 + (float) (i / 3) * 45.5f, 32, 18);
    key (B::Up, 830, 505, 32, 18, "", KP::upKey); key (B::Left, 785, 536, 32, 18, "", KP::leftKey); key (B::Right, 874, 536, 32, 18, "", KP::rightKey); key (B::Down, 830, 567, 32, 18, "", KP::downKey);
    const B big[15] = { B::Erase, B::TimingCorrect, B::TapTempo, B::MainScreen, B::Help, B::RewindBar, B::RewindStep, B::Locate, B::ForwardStep, B::ForwardBar, B::Rec, B::Overdub, B::Stop, B::Play, B::PlayStart }; const float by[3] = { 638.5f, 710.5f, 772 };
    for (int i = 0; i < 15; ++i) { auto& k = key (big[i], 649 + (float) (i % 5) * 53.8f, by[i / 5], 46, 32, "", big[i] == B::Play ? KP::spaceKey : big[i] == B::Stop ? KP::escapeKey : 0); if (big[i] == B::Rec || big[i] == B::Overdub) k.mode = Q::Key::UntilNext; if (big[i] == B::Erase) k.mode = Q::Key::Hold; }
    // pads: mas fuerte cuanto mas al centro, como hasta ahora
    static const char pc[] = "ZXCVASDFQWER1234"; const float py[4] = { 768.5f, 690, 611.5f, 533 };
    for (int i = 0; i < 16; ++i) { const auto r = Q::box (253 + (float) (i % 4) * 79, py[i / 4], 67, 67); auto& k = p->key (r, [p, c, i, r] (bool d) { if (! d) { c->padUp (i); return; } const auto b = p->S (r); const auto at = p->getMouseXYRelative().toFloat(); c->padDown (i, b.contains (at) ? juce::jlimit (0.05f, 1.0f, 1 - at.getDistanceFrom (b.getCentre()) / (b.getWidth() * 0.707f) * 0.95f) : 0.8f); }, "", pc[i]); k.lit = [c, i, m = &proc] { return c->padHeld (i) || m->marks.lit (m->padBank(), i); }; k.tag = [i, m = &proc] { return m->marks.tag (m->padBank(), i); }; k.led = juce::Colour (0xffffb060);
        auto at = std::make_shared<int> (i); k.padName = [m = &proc, i, at] { const int b = m->padBank(); *at = b * 16 + i; return "MPC3000  -  pad " + juce::String::charToString (juce::juce_wchar ('A' + b)) + juce::String (i + 1).paddedLeft ('0', 2); }; k.drop = [m = &proc, i, at, p] (const juce::File& f) { m->soundToPad (*at / 16 * 16 + i, f); p->say ("Poniendo el sonido en el pad..."); }; }
    p->hear = [m = &proc] (std::vector<float> d, double r) { m->recorder.listen (std::move (d), r); }; p->padStatus = [m = &proc] { return m->news(); };
    const auto red = juce::Colour (0xffff2b1c), green = juce::Colour (0xff6dff5c); struct L { Led l; float x, y; bool lit; }; const L leds[] = { { Led::BankA, 127, 460, false }, { Led::BankB, 153, 460, false }, { Led::BankC, 127, 472, true }, { Led::BankD, 153, 472, false }, { Led::FullLevel, 140.5f, 532, false }, { Led::SixteenLevels, 140.5f, 575.5f, false }, { Led::After, 140.5f, 670, false }, { Led::EditLoop, 872, 345, false }, { Led::Transpose, 830, 390, false }, { Led::SimulSeq, 872, 390, false }, { Led::AutoPunch, 789, 436, false }, { Led::CountIn, 830, 436, false }, { Led::WaitFor, 872, 436, false }, { Led::Rec, 649, 748, false }, { Led::Overdub, 703, 748, false }, { Led::Play, 810, 748, false } };
    for (const auto& l : leds) p->light (l.x, l.y, 3, l.l == Led::Play ? green : red, [c, i = (int) l.l] { return (c->getLeds() >> i & 1u) != 0; }, l.lit);
    auto rec = std::make_shared<float> (0.5f), con = std::make_shared<float> (0.7f); p->turn (126, 249, 17, 0.64f, [m = &proc] { return juce::jlimit (0.0f, 1.0f, m->masterGain.load()); }, [m = &proc] (float v) { m->masterGain = v; }, "STEREO VOLUME"); p->turn (126, 317, 17, 0.0f, [rec] { return *rec; }, [rec] (float v) { *rec = v; }, "RECORD LEVEL"); p->turn (126, 382, 10, 0.5f, [con] { return *con; }, [con] (float v) { *con = v; }, "DISPLAY CONTRAST");
    p->slide (Q::box (141, 815, 20, 38), 724, 815, [c] { return (float) c->sliderValue() / 127; }, [c] (float v) { c->slider (juce::roundToInt (v * 127)); }, "NOTE VARIATION", 0, 0, -48).pad = 1;
    // DATA ENTRY: gira sin tope; cada 1/48 de vuelta, un paso
    auto w = std::make_shared<float> (0.5f); auto& t = p->turn (663, 538, 34, 0.5f, [w] { return *w; }, [w, c, acc = std::make_shared<float> (0.0f)] (float v) { *acc += (v - *w) * 36; *w = v; if (const int s = (int) *acc; s != 0) { *acc -= (float) s; c->wheel (s); } }, ""); juce::ignoreUnused (t);
    // pantalla: ocupa todo el cristal de la foto, para que se lea; un clic la abre en grande
    auto shown = std::make_shared<LcdFrame>(); auto serial = std::make_shared<uint32_t> (0);
    p->screen ({ 214, 254, 318, 86 }, [m = &proc, shown, serial, con] { LcdFrame f; m->renderScreen (f); if (f.bits != shown->bits) { *shown = f; ++*serial; } return *serial * 101 + (uint32_t) (*con * 100); }, [shown, con] (juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setColour (juce::Colour (30, 80, 225)); g.fillRect (r); g.setColour (juce::Colour (200, 220, 255).interpolatedWith (juce::Colours::white, *con)); const float mx = r.getWidth() / 50, my = r.getHeight() / 26, X = r.getX() + mx, Y = r.getY() + my, w1 = (r.getWidth() - 2 * mx) / kLcdWidth, h1 = (r.getHeight() - 2 * my) / kLcdHeight;
        juce::RectangleList<float> on; for (int y = 0; y < kLcdHeight; ++y) for (int x = 0; x < kLcdWidth; ++x) if (shown->get (x, y)) { const int from = x; while (x < kLcdWidth && shown->get (x, y)) ++x; on.addWithoutMerging ({ X + (float) from * w1, Y + (float) y * h1, (float) (x - from) * w1, h1 }); }
        g.fillRectList (on);
    }, [e = menus] (juce::Point<float>) { e->toggleBigLcd(); });
    p->title ({ 426, 89, 214, 15 }, [m = &proc] { return m->bridge.statusText(); }, [e = menus] { e->showCoreMenu(); });
    p->tick = [brain] {};                                        // el editor escondido vive lo que vive el panel
    p->ready(); return p;
}
}
