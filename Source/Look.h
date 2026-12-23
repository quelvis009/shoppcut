#pragma once
#include <JuceHeader.h>
#include "Model.h"

namespace colour {
const juce::Colour voidC (0xff0c0620), panel (0xff1a0d3d), magenta (0xffff2bd6), cyan (0xff23f0ff),
                   lime (0xffc6ff3d), violet (0xff7b3bff), gold (0xffffc94d);
}
inline juce::Path hexagon (juce::Rectangle<float> r)
{
    juce::Path p;
    p.addPolygon (r.getCentre(), 6, juce::jmin (r.getWidth(), r.getHeight()) * 0.5f, juce::MathConstants<float>::halfPi);
    return p;
}
inline void glow (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width)
{
    g.setColour (c.withMultipliedAlpha (0.12f)); g.strokePath (p, juce::PathStrokeType (width * 5));
    g.setColour (c.withMultipliedAlpha (0.3f));  g.strokePath (p, juce::PathStrokeType (width * 2.5f));
    g.setColour (c);                             g.strokePath (p, juce::PathStrokeType (width));
}
inline juce::Font font (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}
inline void padlock (juce::Graphics& g, juce::Rectangle<float> r, bool closed, juce::Colour c)
{
    const float w = r.getWidth(), h = r.getHeight();
    auto body = juce::Rectangle<float> (r.getX() + w * 0.12f, r.getY() + h * 0.45f, w * 0.76f, h * 0.52f);
    g.setColour (c);
    if (closed) g.fillRoundedRectangle (body, 1.5f); else g.drawRoundedRectangle (body, 1.5f, 1.2f);
    juce::Path arc;
    const float lift = closed ? 0.0f : h * 0.14f;
    arc.startNewSubPath (r.getX() + w * 0.28f, body.getY() - lift);
    arc.lineTo (r.getX() + w * 0.28f, r.getY() + h * 0.26f - lift);
    arc.quadraticTo (r.getCentreX(), r.getY() - h * 0.14f - lift, r.getX() + w * 0.72f, r.getY() + h * 0.26f - lift);
    arc.lineTo (r.getX() + w * 0.72f, closed ? body.getY() : r.getY() + h * 0.34f - lift);
    g.strokePath (arc, juce::PathStrokeType (1.3f));
}

// Perilla: su posición dibujada persigue a la real, y brilla al pasar el ratón
struct Knob : juce::Slider
{
    float shown = -1, hover = 0, pulse = 0;
    bool animate (bool locked)
    {
        const float target = (float) valueToProportionOfLength (getValue());
        const float over = isMouseOverOrDragging() ? 1.0f : 0.0f;
        if (shown < 0) shown = target;
        const bool moving = std::abs (target - shown) > 0.002f || std::abs (over - hover) > 0.02f || pulse > 0.02f || locked;
        shown = isMouseButtonDown() ? target : shown + (target - shown) * 0.3f;
        hover += (over - hover) * 0.3f;
        pulse *= 0.85f;
        return moving;
    }
    void valueChanged() override { pulse = 1.0f; repaint(); }
    bool isLocked = false;
};

struct ShopLook : juce::LookAndFeel_V4
{
    ShopLook()
    {
        setColour (juce::ComboBox::backgroundColourId, colour::panel);
        setColour (juce::ComboBox::outlineColourId, colour::violet);
        setColour (juce::ComboBox::arrowColourId, colour::cyan);
        setColour (juce::PopupMenu::backgroundColourId, colour::panel);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, colour::violet);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        setColour (juce::Slider::trackColourId, colour::violet);
        setColour (juce::Slider::thumbColourId, colour::lime);
        setColour (juce::TextEditor::backgroundColourId, colour::voidC);
        setColour (juce::TextEditor::outlineColourId, colour::violet);
        setColour (juce::TextEditor::focusedOutlineColourId, colour::cyan);
    }
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        auto* k = dynamic_cast<Knob*> (&s);
        const float shown = k != nullptr && k->shown >= 0 ? k->shown : pos;
        const float hover = k != nullptr ? k->hover : 0.0f, pulse = k != nullptr ? k->pulse : 0.0f;
        auto area = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (5);
        const float rad = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f, angle = a0 + shown * (a1 - a0);
        const auto c = area.getCentre();
        const auto col = k != nullptr && k->isLocked ? colour::gold : colour::cyan.interpolatedWith (colour::magenta, shown);
        juce::Path track, value;
        track.addCentredArc (c.x, c.y, rad, rad, 0, a0, a1, true);
        value.addCentredArc (c.x, c.y, rad, rad, 0, a0, angle, true);
        const float halo = juce::jmax (hover, pulse);
        if (halo > 0.02f)
        {
            g.setColour (col.withAlpha (0.16f * halo));
            g.fillEllipse (juce::Rectangle<float> (rad * 2.3f, rad * 2.3f).withCentre (c));
        }
        g.setColour (colour::violet.withAlpha (0.35f)); g.strokePath (track, juce::PathStrokeType (2));
        glow (g, value, col, 2.5f + hover);
        const float size = rad * (1.35f + 0.1f * hover);
        auto core = hexagon (juce::Rectangle<float> (size, size).withCentre (c));
        core.applyTransform (juce::AffineTransform::rotation (angle, c.x, c.y));
        g.setGradientFill ({ colour::panel.brighter (0.4f), c.x, c.y - rad, colour::voidC, c.x, c.y + rad, false });
        g.fillPath (core);
        g.setColour (col.withAlpha (0.75f)); g.strokePath (core, juce::PathStrokeType (1.2f));
        const auto moon = c.getPointOnCircumference (rad, angle);   // satélite en órbita
        const float dot = 7.0f + 3.0f * halo;
        g.setColour (juce::Colours::white); g.fillEllipse (juce::Rectangle<float> (dot, dot).withCentre (moon));
    }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (3);
        const float cut = r.getHeight() * 0.35f;
        juce::Path p;
        p.startNewSubPath (r.getX() + cut, r.getY()); p.lineTo (r.getRight(), r.getY());
        p.lineTo (r.getRight() - cut, r.getBottom()); p.lineTo (r.getX(), r.getBottom()); p.closeSubPath();
        const bool on = b.getToggleState() || down;
        g.setColour (on ? colour::magenta : colour::panel.brighter (over ? 0.35f : 0.0f)); g.fillPath (p);
        glow (g, p, on ? colour::magenta : colour::cyan, over ? 1.8f : 1.2f);
    }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (13.0f, true); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (13.0f); }
};
