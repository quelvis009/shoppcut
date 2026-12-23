#pragma once
#include "Look.h"
#include "PluginProcessor.h"

// EQ: arrastra los puntos (frecuencia y ganancia), rueda = ancho, doble clic = apagar
class EqView : public juce::Component
{
public:
    explicit EqView (ShopProcessor& p) : proc (p) {}

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1);
        g.setColour (colour::panel.withAlpha (0.9f)); g.fillRoundedRectangle (r, 12);
        g.setFont (font (10.0f));
        for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            const float x = xFor (hz);
            g.setColour (colour::violet.withAlpha (0.22f)); g.drawVerticalLine ((int) x, r.getY() + 4, r.getBottom() - 4);
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.drawText (hz >= 1000 ? juce::String ((int) hz / 1000) + "k" : juce::String ((int) hz),
                        juce::Rectangle<float> (x + 3, r.getBottom() - 14, 34, 12), juce::Justification::left);
        }
        g.setColour (colour::violet.withAlpha (0.45f)); g.drawHorizontalLine ((int) yFor (0), r.getX() + 6, r.getRight() - 6);

        const double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 44100.0;
        eq::Coefs c[numBands];
        for (int i = 0; i < numBands; ++i) c[i] = eq::make (i, band (i), sr);
        juce::Path curve;
        for (int x = 6; x <= getWidth() - 6; x += 2)
        {
            float m = 1;
            for (auto& k : c) m *= eq::magnitude (k, hzFor ((float) x), sr);
            const float y = yFor (juce::jlimit (-19.0f, 19.0f, juce::Decibels::gainToDecibels (m, -60.0f)));
            if (x == 6) curve.startNewSubPath ((float) x, y); else curve.lineTo ((float) x, y);
        }
        juce::Path fill = curve;
        fill.lineTo ((float) getWidth() - 6, yFor (0)); fill.lineTo (6, yFor (0)); fill.closeSubPath();
        g.setColour (colour::cyan.withAlpha (0.14f)); g.fillPath (fill);
        glow (g, curve, colour::cyan, 1.6f);

        for (int i = 0; i < numBands; ++i)
        {
            const auto dot = node (i);
            const bool on = band (i).on, sel = i == active;
            const auto col = i % 2 ? colour::magenta : colour::lime;
            if (sel) { g.setColour (col.withAlpha (0.3f)); g.fillEllipse (dot.expanded (5)); }
            g.setColour (on ? col : colour::violet.withAlpha (0.5f)); g.fillEllipse (dot);
            g.setColour (colour::voidC); g.setFont (font (11.0f, true));
            g.drawText (juce::String (i + 1), dot, juce::Justification::centred);
        }
        g.setFont (font (11.0f, true));
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        juce::String info = U ("EQ  ·  arrastra los puntos  ·  rueda = ancho  ·  doble clic = apagar banda");
        if (active >= 0)
        {
            const auto b = band (active);
            info = U (bandDefs[active].name) + U ("  ·  ") + (b.freq >= 1000 ? juce::String (b.freq / 1000, 2) + " kHz" : juce::String ((int) b.freq) + " Hz")
                 + (active == 0 ? juce::String() : U ("  ·  ") + juce::String (b.gain, 1) + " dB")
                 + U ("  ·  Q ") + juce::String (b.q, 2) + (b.on ? "" : "  (apagada)");
        }
        g.drawText (info, getLocalBounds().reduced (10, 4).removeFromTop (16), juce::Justification::right);
    }
    void mouseMove (const juce::MouseEvent& e) override { if (dragging < 0) { active = hit (e.position); repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { if (dragging < 0) { active = -1; repaint(); } }
    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = active = hit (e.position);
        if (dragging >= 0) { gesture ("f", true); gesture ("g", true); }
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging < 0) return;
        proc.set (bandId (dragging, "f"), juce::jlimit (20.0f, 20000.0f, hzFor (e.position.x)));
        if (dragging > 0) proc.set (bandId (dragging, "g"), juce::jlimit (-18.0f, 18.0f, dbFor (e.position.y)));
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging >= 0) { gesture ("f", false); gesture ("g", false); }
        dragging = -1;
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int i = hit (e.position);
        if (i >= 0) proc.set (bandId (i, "on"), band (i).on ? 0.0f : 1.0f);
        repaint();
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const int i = hit (e.position) >= 0 ? hit (e.position) : active;
        if (i >= 0) proc.set (bandId (i, "q"), juce::jlimit (0.2f, 10.0f, band (i).q * std::pow (2.0f, w.deltaY)));
        repaint();
    }
private:
    Band band (int i) const
    {
        return { proc.value (bandId (i, "on")) > 0.5f, proc.value (bandId (i, "f")), proc.value (bandId (i, "g")), proc.value (bandId (i, "q")) };
    }
    void gesture (const char* what, bool begin)
    {
        auto* p = proc.params.getParameter (bandId (dragging, what));
        if (begin) p->beginChangeGesture(); else p->endChangeGesture();
    }
    float xFor (float hz) const { return 6 + (getWidth() - 12) * std::log (hz / 20.0f) / std::log (1000.0f); }
    float hzFor (float x) const { return 20.0f * std::pow (1000.0f, (x - 6) / (float) (getWidth() - 12)); }
    float yFor (float db) const { return getHeight() * 0.55f - db / 18.0f * getHeight() * 0.38f; }
    float dbFor (float y) const { return (getHeight() * 0.55f - y) / (getHeight() * 0.38f) * 18.0f; }
    juce::Rectangle<float> node (int i) const
    {
        const auto b = band (i);
        return juce::Rectangle<float> (16, 16).withCentre ({ xFor (b.freq), yFor (i == 0 ? 0.0f : b.gain) });
    }
    int hit (juce::Point<float> p) const
    {
        for (int i = numBands - 1; i >= 0; --i) if (node (i).expanded (6).contains (p)) return i;
        return -1;
    }
    ShopProcessor& proc;
    int active = -1, dragging = -1;
};

// Caja desde la que se arrastra un archivo hacia FL
class DragBox : public juce::Component
{
public:
    DragBox (juce::String t, juce::Colour c, std::function<juce::File()> m) : text (std::move (t)), col (c), make (std::move (m))
    { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (3);
        juce::Path p; p.addRoundedRectangle (r, 11);
        if (isMouseOver()) { g.setColour (col.withAlpha (0.18f)); g.fillPath (p); }
        glow (g, p, col, 1.0f);
        g.setColour (col); g.setFont (font (12.5f, true));
        g.drawText (text, getLocalBounds(), juce::Justification::centred);
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (busy || e.getDistanceFromDragStart() < 8) return;
        const auto f = make();
        if (! f.existsAsFile()) return;
        busy = true;
        juce::Component::SafePointer<DragBox> safe (this);
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this,
                                                                    [safe] { if (safe != nullptr) safe->busy = false; });
    }
    void mouseUp (const juce::MouseEvent&) override { busy = false; }
private:
    juce::String text; juce::Colour col; std::function<juce::File()> make;
    bool busy = false;
};

// Ventanita para poner nombre a un preset
class SaveBox : public juce::Component
{
public:
    std::function<bool (juce::String)> onSave;
    SaveBox()
    {
        addAndMakeVisible (name); addAndMakeVisible (ok); addAndMakeVisible (cancel);
        name.setFont (font (16.0f));
        ok.onClick = name.onReturnKey = [this] { if (onSave && onSave (name.getText())) setVisible (false); };
        cancel.onClick = name.onEscapeKey = [this] { setVisible (false); };
    }
    void open (const juce::String& suggestion) { name.setText (suggestion, false); setVisible (true); toFront (false); name.grabKeyboardFocus(); name.selectAll(); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (colour::voidC.withAlpha (0.75f));
        auto r = box().toFloat();
        g.setColour (colour::panel); g.fillRoundedRectangle (r, 18);
        juce::Path p; p.addRoundedRectangle (r, 18); glow (g, p, colour::magenta, 1.5f);
        g.setColour (juce::Colours::white); g.setFont (font (16.0f, true));
        g.drawText ("Guardar mi preset", box().removeFromTop (50), juce::Justification::centred);
    }
    void resized() override
    {
        auto r = box().reduced (24).withTrimmedTop (32);
        name.setBounds (r.removeFromTop (34));
        r.removeFromTop (16);
        ok.setBounds (r.removeFromLeft (r.getWidth() / 2).reduced (4, 0).withHeight (36));
        cancel.setBounds (r.reduced (4, 0).withHeight (36));
    }
private:
    juce::Rectangle<int> box() const { return getLocalBounds().withSizeKeepingCentre (380, 180); }
    juce::TextEditor name;
    juce::TextButton ok { "Guardar" }, cancel { "Cancelar" };
};
