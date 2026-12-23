#include "PluginEditor.h"

ShopView::ShopView (ShopProcessor& p)
    : proc (p), eqView (p),
      wavBox (U ("Arrastrar WAV"), colour::lime, [this] { return proc.exportWav(); }),
      midiBox (U ("Arrastrar MIDI"), colour::gold, [this] { return proc.exportMidi (midiMode.getSelectedId() == 2); })
{
    setLookAndFeel (&look);
    for (int i = 0; i < numKnobs; ++i)
    {
        auto& k = knobs[i];
        k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
        addAndMakeVisible (k);
        knobLinks[i] = std::make_unique<SliderLink> (proc.params, knobDefs[i].id, k);
        k.setDoubleClickReturnValue (true, knobDefs[i].def);
    }
    const char* ids[] = { "style", "key", "scale", "dlytime", "slicing", "revtype" };
    juce::ComboBox* boxes[] = { &style, &key, &scale, &dlyTime, &slicing, &revType };
    for (int i = 0; i < 6; ++i)
    {
        boxes[i]->addItemList (proc.params.getParameter (ids[i])->getAllValueStrings(), 1);
        addAndMakeVisible (*boxes[i]);
        boxLinks[i] = std::make_unique<BoxLink> (proc.params, ids[i], *boxes[i]);
    }
    slicing.onChange = [this] { if (slicing.getSelectedId() - 1 != proc.slicingUsed) proc.reslice(); };
    revType.onChange = [this] { if (revType.getSelectedId() - 1 != proc.reverbTypeUsed) proc.applyReverbType (revType.getSelectedId() - 1); };
    midiMode.addItem ("MIDI: cortes", 1); midiMode.addItem (U ("MIDI: melodía"), 2);
    midiMode.setSelectedId (1, juce::dontSendNotification);
    bpm.setSliderStyle (juce::Slider::LinearBar);
    bpm.setTextValueSuffix (" BPM");
    bpmLink = std::make_unique<SliderLink> (proc.params, "bpm", bpm);

    for (auto* c : std::initializer_list<juce::Component*> { &preset, &midiMode, &bpm, &save, &remove, &transfer, &open, &play,
             &generate, &back, &fxRandom, &tape, &unlock, &sync, &eqView, &wavBox, &midiBox })
        addAndMakeVisible (c);
    addChildComponent (saveBox);
    for (auto* b : { &sync, &tape, &fxRandom }) b->setClickingTogglesState (true);
    syncLink = std::make_unique<ButtonLink> (proc.params, "sync", sync);
    tapeLink = std::make_unique<ButtonLink> (proc.params, "tape", tape);
    fxLink = std::make_unique<ButtonLink> (proc.params, "fxrandom", fxRandom);

    for (auto* c : std::initializer_list<juce::Component*> { &follow, &eqTab, &revTab }) addAndMakeVisible (c);
    follow.setClickingTogglesState (true);
    followLink = std::make_unique<ButtonLink> (proc.params, "follow", follow);
    follow.onClick = [this] { proc.held = false; };
    eqTab.onClick = [this] { showPage (false); };
    revTab.onClick = [this] { showPage (true); };
    showPage (false);

    // el teclado queda en la ventana: así la barra espaciadora reproduce
    setWantsKeyboardFocus (true);
    for (auto* child : getChildren())
        if (child != &saveBox) { child->setWantsKeyboardFocus (false); child->setMouseClickGrabsKeyboardFocus (false); }

    fillPresets();
    preset.onChange = [this]
    {
        const int id = preset.getSelectedId();
        if (id > 1000) proc.loadPreset (userFiles[id - 1001]);
        else if (id > 0) proc.applyFactory (id - 1);
    };
    save.onClick = [this] { saveBox.open (preset.getSelectedId() > 1000 ? proc.presetName : juce::String ("Mi preset")); };
    saveBox.onSave = [this] (juce::String n) { const bool ok = proc.savePreset (n); if (ok) fillPresets(); return ok; };
    remove.onClick = [this]
    {
        const int id = preset.getSelectedId();
        if (id <= 1000) return;
        userFiles[id - 1001].moveToTrash();
        proc.presetName = {};
        fillPresets();
    };
    transfer.onClick = [this] { proc.toggleTransfer(); };
    play.onClick = [this] { proc.togglePlay(); };
    generate.onClick = [this] { proc.generate (juce::Random::getSystemRandom().nextInt64()); };
    back.onClick = [this] { proc.undo(); };
    unlock.onClick = [this] { proc.unlockAll(); };
    open.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Elige un audio", juce::File(), "*.wav;*.mp3;*.aif;*.aiff;*.flac");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& f) { if (f.getResult().existsAsFile()) proc.load (f.getResult()); });
    };
    setSize (W, H);
    startTimerHz (30);
}
ShopView::~ShopView() { setLookAndFeel (nullptr); }

bool ShopView::keyPressed (const juce::KeyPress& k)
{
    if (k.getKeyCode() != juce::KeyPress::spaceKey || saveBox.isVisible()) return false;
    proc.togglePlay();
    return true;
}
void ShopView::showPage (bool reverb)
{
    reverbPage = reverb;
    eqTab.setToggleState (! reverb, juce::dontSendNotification);
    revTab.setToggleState (reverb, juce::dontSendNotification);
    eqView.setVisible (! reverb);
    revType.setVisible (reverb);
    for (int i = 0; i < numKnobs; ++i) knobs[i].setVisible (knobVisible (i));
    repaint();
}

void ShopView::fillPresets()
{
    preset.clear (juce::dontSendNotification);
    preset.addSectionHeading (U ("Presets 44 Musik"));
    for (int i = 0; i < numFactory; ++i) preset.addItem (U (factoryPresets[i].name), i + 1);
    userFiles = proc.userPresets();
    if (! userFiles.isEmpty())
    {
        preset.addSeparator();
        preset.addSectionHeading ("Mis presets");
        for (int i = 0; i < userFiles.size(); ++i) preset.addItem (userFiles[i].getFileNameWithoutExtension(), 1001 + i);
    }
    preset.setTextWhenNothingSelected ("Preset");
    for (int i = 0; i < preset.getNumItems(); ++i)
        if (preset.getItemText (i) == proc.presetName) { preset.setSelectedItemIndex (i, juce::dontSendNotification); break; }
}

void ShopView::resized()
{
    preset.setBounds (282, 20, 200, 30); save.setBounds (486, 18, 78, 34); remove.setBounds (564, 18, 68, 34);
    style.setBounds (640, 20, 118, 30); key.setBounds (764, 20, 64, 30); scale.setBounds (834, 20, 140, 30);
    bpm.setBounds (980, 12, 124, 24); sync.setBounds (977, 40, 130, 28);

    int x = 12;
    for (auto [c, w] : std::initializer_list<std::pair<juce::Component*, int>> {
             { &transfer, 102 }, { &open, 104 }, { &play, 82 }, { &generate, 102 }, { &back, 74 },
             { &fxRandom, 102 }, { &slicing, 112 }, { &tape, 72 } })
    {
        c->setBounds (c == &slicing ? juce::Rectangle<int> (x + 3, 243, w - 6, 30) : juce::Rectangle<int> (x, 240, w, 36));
        x += w;
    }
    wavBox.setBounds (846, 240, 128, 36); midiBox.setBounds (976, 240, 130, 36);

    unlock.setBounds (640, 278, 142, 30); dlyTime.setBounds (860, 281, 80, 24); midiMode.setBounds (970, 281, 134, 24);
    for (int i = 0; i < numKnobs; ++i) knobs[i].setBounds (knobArea (i).withTrimmedTop (28));
    follow.setBounds (492, 278, 140, 30);
    eqTab.setBounds (320, 604, 80, 36); revTab.setBounds (320, 646, 80, 36);
    eqView.setBounds (404, 600, 700, 152);
    revType.setBounds (414, 662, 100, 30);
    saveBox.setBounds (getLocalBounds());
}

void ShopView::paint (juce::Graphics& g)
{
    g.fillAll (colour::voidC);
    g.setColour (colour::violet.withAlpha (0.11f));   // panal de fondo
    for (int row = 0; row < 20; ++row)
        for (int col = 0; col < 26; ++col)
            g.strokePath (hexagon ({ col * 46.0f + (row % 2) * 23.0f - 23, row * 40.0f, 52, 52 }), juce::PathStrokeType (1));

    // Sello 44 Musik Group
    const juce::Point<float> c (42, 38);
    g.setColour (colour::gold.withAlpha (0.10f + 0.35f * meter)); g.fillEllipse (juce::Rectangle<float> (68, 68).withCentre (c));
    g.setColour (colour::voidC); g.fillEllipse (juce::Rectangle<float> (58, 58).withCentre (c));
    g.setColour (colour::gold); g.drawEllipse (juce::Rectangle<float> (58, 58).withCentre (c), 1.6f);
    for (int i = 0; i < 24; ++i)
    {
        const float a = spin + i * juce::MathConstants<float>::twoPi / 24.0f;
        g.drawLine ({ c.getPointOnCircumference (30.0f, a), c.getPointOnCircumference (i % 3 ? 32.0f : 34.0f, a) }, 1.2f);
    }
    g.setFont (juce::Font (juce::FontOptions (25.0f, juce::Font::bold | juce::Font::italic)));
    g.drawText ("44", juce::Rectangle<float> (58, 30).withCentre (c.translated (-1, -5)), juce::Justification::centred);
    g.setFont (font (7.0f, true));
    g.drawText ("MUSIK GROUP", juce::Rectangle<float> (56, 10).withCentre (c.translated (0, 13)), juce::Justification::centred);

    g.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold | juce::Font::italic)));
    g.setColour (colour::magenta); g.drawText ("Plug-shop Pro", 86, 14, 200, 34, juce::Justification::left);
    g.setColour (colour::cyan);    g.drawText ("Plug-shop Pro", 83, 12, 200, 34, juce::Justification::left);
    g.setColour (colour::gold); g.setFont (font (11.0f, true));
    g.drawText (U ("44 Musik Group  ·  by Keywyll"), 85, 46, 190, 14, juce::Justification::left);

    // Onda y cortes
    const auto w = wave.toFloat();
    g.setColour (colour::panel.withAlpha (0.88f)); g.fillRoundedRectangle (w, 20);
    juce::Path rim; rim.addRoundedRectangle (w, 20); glow (g, rim, colour::violet, 1.5f);
    auto s = proc.getSample();
    g.setFont (font (16.0f));
    if (proc.recording)
    {
        g.setColour (colour::magenta);
        g.drawText ("Transfiriendo " + juce::String (proc.recorded / juce::jmax (1.0, proc.getSampleRate()), 1)
                    + " s. Pulsa Detener al terminar.", wave, juce::Justification::centred);
    }
    else if (s == nullptr)
    {
        g.setColour (juce::Colours::white);
        g.drawText (U ("Arrastra un audio aquí, o pulsa Transferir y dale play en FL"), wave, juce::Justification::centred);
    }
    else
    {
        const int total = s->audio.getNumSamples(), width = wave.getWidth() - 24;
        for (int x = 0; x < width; x += 3)
        {
            const int a = (int) ((juce::int64) x * total / width);
            const float m = s->audio.getMagnitude (0, a, juce::jmin (total - a, juce::jmax (1, total * 3 / width)));
            const float h = juce::jmax (1.0f, juce::jmin (1.0f, m) * wave.getHeight() * 0.42f);
            g.setColour (colour::cyan.interpolatedWith (colour::magenta, x / (float) width));
            g.fillRect ((float) wave.getX() + 12 + x, w.getCentreY() - h, 2.0f, h * 2);
        }
        g.setFont (font (10.0f, true));
        for (size_t i = 0; i < s->slices.size(); ++i)
        {
            const float x = xFor ((int) i == dragging ? dragPosition : s->slices[i].start, total);
            g.setColour (colour::lime); g.fillRect (x, w.getY() + 6, 1.5f, w.getHeight() - 12);
            g.drawText (juce::String ((int) i + 1), juce::Rectangle<float> (x + 4, w.getY() + 6, 22, 12), juce::Justification::left);
        }
        const float ph = proc.head;
        if (ph >= 0)
        {
            const float x = w.getX() + 12 + (w.getWidth() - 24) * ph;
            g.setColour (juce::Colours::white.withAlpha (0.2f)); g.fillRect (x - 4, w.getY() + 6, 9.0f, w.getHeight() - 12);
            g.setColour (juce::Colours::white); g.fillRect (x, w.getY() + 6, 2.0f, w.getHeight() - 12);
        }
    }

    // Secuencia
    g.setColour (juce::Colours::white.withAlpha (0.75f)); g.setFont (font (12.0f, true));
    g.drawText (U ("Secuencia  ·  clic = candado  ·  clic derecho = editar el paso"), 18, 284, 470, 18, juce::Justification::left);
    g.drawText ("Delay", 800, 281, 54, 24, juce::Justification::right);
    const auto p = proc.getPattern();
    const auto set = proc.settings();
    const int now = proc.step;
    for (int i = 0; i < 32; ++i)
    {
        const auto& st = p[(size_t) i];
        auto box = stepBox (i);
        g.setColour (colour::panel.withAlpha (i % 8 < 4 ? 0.9f : 0.6f)); g.fillRoundedRectangle (box, 5);
        if (i == now) { g.setColour (colour::lime); g.drawRoundedRectangle (box, 5, 2.0f); }
        const bool on = st.slice >= 0;
        auto area = box.reduced (3).withTrimmedBottom (15);
        if (on)
        {
            const float h = juce::jlimit (12.0f, area.getHeight(), 24.0f + st.degree * 4.0f);
            auto bar = area.withTrimmedTop (area.getHeight() - h);
            g.setColour (i == now ? colour::lime : st.locked ? colour::gold : colour::magenta);
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (colour::voidC); g.setFont (font (11.0f, true));
            g.drawText (juce::String (st.slice + 1), bar, juce::Justification::centred);
            g.setColour (colour::cyan); g.setFont (font (9.0f, true));
            juce::String fx;
            if (set.stepReverse (st)) fx << "R";
            if (set.stepStutter (st)) fx << "S";
            g.drawText (fx, box.reduced (2).removeFromTop (10), juce::Justification::centred);
        }
        padlock (g, juce::Rectangle<float> (10, 12).withCentre ({ box.getCentreX(), box.getBottom() - 9 }), st.locked,
                 st.locked ? colour::gold : colour::violet.withAlpha (0.75f));
    }

    // Pads
    const int count = s ? (int) s->slices.size() : 0;
    for (int i = 0; i < 16; ++i)
    {
        const float f = padFlash[i];
        const auto r = pad (i).expanded (f * 3.0f);
        auto h = hexagon (r);
        const auto col = i < count ? (i % 2 ? colour::magenta : colour::cyan) : colour::violet.withAlpha (0.4f);
        if (f > 0.02f)   // anillo que se expande al golpear
        {
            g.setColour (col.withAlpha (f * 0.6f));
            g.strokePath (hexagon (pad (i).expanded ((1.0f - f) * 18.0f)), juce::PathStrokeType (1.5f));
        }
        g.setColour (colour::panel.interpolatedWith (colour::lime, f)); g.fillPath (h);
        glow (g, h, col, 1.3f);
        g.setFont (font (16.0f, true));
        g.setColour (f > 0.5f ? colour::voidC : juce::Colours::white.withAlpha (i < count ? 1.0f : 0.3f));
        g.drawText (juce::String (i + 1), pad (i), juce::Justification::centred);
    }
    // Medidor de salida
    g.setColour (colour::panel); g.fillRoundedRectangle (16, 690, 290, 10, 5);
    g.setGradientFill ({ colour::cyan, 16, 0, colour::magenta, 306, 0, false });
    g.fillRoundedRectangle (16, 690, 290 * juce::jlimit (0.02f, 1.0f, meter), 10, 5);
    g.setColour (colour::gold.withAlpha (0.8f)); g.setFont (font (11.0f, true));
    g.drawText (U ("44 MUSIK GROUP  ·  PLUG-SHOP PRO 1.2"), 16, 712, 290, 16, juce::Justification::centred);
    g.setColour (juce::Colours::white.withAlpha (0.45f)); g.setFont (font (11.0f));
    const float cut = juce::Decibels::gainToDecibels (proc.reduction.load());
    g.drawText (cut < -0.2f ? U ("Limitador activo: ") + juce::String (cut, 1) + " dB" : U ("Limitador: salida máxima -1 dB"),
                16, 730, 290, 16, juce::Justification::centred);

    if (reverbPage)
    {
        g.setColour (colour::panel.withAlpha (0.9f)); g.fillRoundedRectangle (404, 600, 700, 152, 12);
        g.setColour (juce::Colours::white); g.setFont (font (12.5f, true));
        g.drawText ("Tipo de sala", 414, 640, 100, 18, juce::Justification::centred);
        g.setColour (colour::cyan.withAlpha (0.8f)); g.setFont (font (11.0f));
        g.drawText (U ("Mezcla y Tamaño: perillas Reverb y Tamaño"), 530, 605, 560, 16, juce::Justification::right);
    }
    for (int i = 0; i < numKnobs; ++i)
    {
        if (! knobVisible (i)) continue;
        const auto a = knobArea (i);
        const bool locked = proc.knobLock[(size_t) i];
        g.setColour (locked ? colour::gold : juce::Colours::white); g.setFont (font (12.5f, true));
        g.drawText (U (knobDefs[i].name), a.withHeight (16), juce::Justification::centred);
        padlock (g, lockArea (i), locked, locked ? colour::gold : colour::violet.withAlpha (0.8f));
    }
}

void ShopView::paintOverChildren (juce::Graphics& g)
{
    if (saveBox.isVisible() || proc.value ("tape") < 0.5f) return;
    g.setColour (colour::gold); g.setFont (font (10.0f, true));
    g.drawText ("sin efecto en Cinta", knobArea (kFormant).withTrimmedTop (16).withHeight (12), juce::Justification::centred);
}

void ShopView::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    dragging = -1;
    for (int i = 0; i < numKnobs; ++i)
        if (knobVisible (i) && lockArea (i).expanded (5).contains (e.position))
        {
            proc.knobLock[(size_t) i] = ! proc.knobLock[(size_t) i];
            proc.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
            repaint();
            return;
        }
    for (int i = 0; i < 16; ++i)
        if (hexagon (pad (i)).contains (e.position)) { pressedPad = i; proc.padDown = i; padFlash[i] = 1.0f; return; }
    for (int i = 0; i < 32; ++i)
        if (stepBox (i).contains (e.position))
        {
            if (e.mods.isPopupMenu()) stepMenu (i); else proc.toggleLock (i);
            repaint();
            return;
        }
    auto s = proc.getSample();
    if (s && wave.contains (e.getPosition()))
        for (size_t i = 1; i < s->slices.size(); ++i)
            if (std::abs (xFor (s->slices[i].start, s->audio.getNumSamples()) - e.position.x) < 8)
            { dragging = (int) i; dragPosition = s->slices[i].start; }
}
void ShopView::mouseDrag (const juce::MouseEvent& e)
{
    auto s = proc.getSample();
    if (s && dragging > 0 && dragging < (int) s->slices.size())   // mover un corte a mano
    {
        const int pos = (int) ((e.position.x - wave.getX() - 12) / (wave.getWidth() - 24) * s->audio.getNumSamples());
        dragPosition = juce::jlimit (s->slices[(size_t) dragging - 1].start + 2048,
                                     juce::jmax (s->slices[(size_t) dragging - 1].start + 2048, s->slices[(size_t) dragging].end - 2048), pos);
        repaint();
    }
}
void ShopView::mouseUp (const juce::MouseEvent&)
{
    if (pressedPad >= 0) { proc.padUp = pressedPad; pressedPad = -1; }
    if (dragging > 0) proc.moveCut (dragging, dragPosition);
    dragging = -1;
}

void ShopView::stepMenu (int i)
{
    const auto st = proc.getPattern()[(size_t) i];
    auto s = proc.getSample();
    if (s == nullptr) return;
    const auto set = proc.settings();
    juce::PopupMenu cuts, tones, lengths, m;
    for (int k = 0; k < (int) s->slices.size(); ++k) cuts.addItem (100 + k, "Corte " + juce::String (k + 1), true, st.slice == k);
    const char* toneNames[] = { "Original", "Una nota abajo", "Una nota arriba", "Dos arriba", "Cuatro arriba", "Octava arriba" };
    for (int k = 0; k < 6; ++k) tones.addItem (200 + k, toneNames[k], true, st.degree == midimap::degrees[k]);
    const char* lengthNames[] = { "1/16", "1/8", "3/16", "1/4" };
    for (int k = 0; k < 4; ++k) lengths.addItem (300 + k, lengthNames[k], true, st.length == k + 1);
    m.addSectionHeader ("Paso " + juce::String (i + 1));
    m.addSubMenu ("Corte", cuts); m.addSubMenu ("Tono", tones); m.addSubMenu ("Largo", lengths);
    m.addItem (1, "Reversa", st.slice >= 0, set.stepReverse (st));
    m.addItem (2, "Stutter", st.slice >= 0, set.stepStutter (st));
    m.addItem (3, "Silencio", true, st.slice < 0);
    m.addSeparator();
    m.addItem (4, st.locked ? "Quitar candado" : "Poner candado");
    juce::Component::SafePointer<ShopView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (
                         localAreaToGlobal (stepBox (i).toNearestInt())), [safe, i] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& proc = safe->proc;
        if (r == 4) { proc.toggleLock (i); return; }
        auto st = proc.getPattern()[(size_t) i];
        const auto set = proc.settings();
        const bool rev = set.stepReverse (st), stut = set.stepStutter (st);
        st.reverse = rev; st.stutter = stut; st.rr = st.rs = 2.0f;
        if (r == 1) st.reverse = ! rev;
        if (r == 2) st.stutter = ! stut;
        if (r == 3) st.slice = -1;
        if (r >= 100 && r < 200) st.slice = r - 100;
        if (r >= 200 && r < 300) st.degree = midimap::degrees[r - 200];
        if (r >= 300) st.length = r - 299;
        st.locked = true;   // lo que editas a mano queda protegido
        proc.editStep (i, st);
    });
}

void ShopView::timerCallback()
{
    transfer.setButtonText (proc.recording ? "Detener" : "Transferir");
    transfer.setToggleState (proc.recording, juce::dontSendNotification);
    const bool on = proc.playing || proc.sounding;
    play.setButtonText (on ? "Parar" : "Tocar");
    play.setToggleState (on, juce::dontSendNotification);
    // con la sincronía activa, el BPM muestra el de FL en tiempo real
    const float tempo = proc.hostTempo;
    const bool synced = proc.value ("sync") > 0.5f;
    if (synced && tempo > 0 && std::abs (proc.value ("bpm") - tempo) > 0.002f) proc.set ("bpm", tempo);
    sync.setButtonText (synced ? U ("Sincronizado FL") : U ("Sincronizar FL"));
    back.setEnabled (proc.canUndo());
    remove.setEnabled (preset.getSelectedId() > 1000);
    bpm.setEnabled (proc.value ("sync") < 0.5f);
    if (seenVersion != proc.editorStateVersion) { seenVersion = proc.editorStateVersion; fillPresets(); }

    for (auto& f : padFlash) f *= 0.82f;
    if (pressedPad >= 0) padFlash[pressedPad] = 1.0f;
    const int now = proc.step;
    if (now != lastStep && now >= 0)
    {
        const auto st = proc.getPattern()[(size_t) now];
        if (st.slice >= 0 && st.slice < 16) padFlash[st.slice] = 1.0f;
    }
    lastStep = now;
    meter = juce::jmax (meter * 0.86f, juce::jmin (1.0f, proc.level.load()));
    spin += 0.008f + meter * 0.06f;

    for (int i = 0; i < numKnobs; ++i)
    {
        knobs[i].isLocked = proc.knobLock[(size_t) i];
        if (knobs[i].animate (knobs[i].isLocked)) knobs[i].repaint();
    }
    if (! reverbPage) eqView.repaint();
    repaint();
}

juce::AudioProcessorEditor* ShopProcessor::createEditor() { return new ShopEditor (*this); }
