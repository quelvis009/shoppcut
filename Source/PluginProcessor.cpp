#include "PluginProcessor.h"

ShopProcessor::ShopProcessor()
    : AudioProcessor (BusesProperties().withInput ("Entrada", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Salida", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "P", layout()) {}

juce::AudioProcessorValueTreeState::ParameterLayout ShopProcessor::layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto number = [&] (const juce::String& id, const juce::String& name, juce::NormalisableRange<float> range, float def)
    { l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def)); };
    auto toggle = [&] (const juce::String& id, const juce::String& name, bool def)
    { l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def)); };
    auto choice = [&] (const juce::String& id, const juce::String& name, const juce::StringArray& items, int def)
    { l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, def)); };

    for (auto& k : knobDefs)
    {
        juce::NormalisableRange<float> range (k.lo, k.hi, k.step);
        if (k.hi > 500) range.setSkewForCentre (std::sqrt (k.lo * k.hi));
        else if (k.hi == 20) range.setSkewForCentre (2.5f);
        number (k.id, U (k.name), range, k.def);
    }
    juce::StringArray rooms;
    for (auto& t : reverbTypes) rooms.add (t.name);
    rooms.set (0, U ("Habitación")); rooms.set (5, U ("Cámara"));
    choice ("revtype", "Tipo de sala", rooms, 1);
    toggle ("follow", "Seguir a FL", true);
    for (int i = 0; i < numBands; ++i)
    {
        const juce::String n = "EQ " + juce::String (bandDefs[i].name);
        juce::NormalisableRange<float> freq (20.0f, 20000.0f, 1.0f); freq.setSkewForCentre (1000.0f);
        juce::NormalisableRange<float> q (0.2f, 10.0f, 0.01f); q.setSkewForCentre (1.0f);
        toggle (bandId (i, "on"), n + " activa", bandDefs[i].on);
        number (bandId (i, "f"), n + " frecuencia", freq, bandDefs[i].freq);
        number (bandId (i, "g"), n + " ganancia", { -18.0f, 18.0f, 0.1f }, 0.0f);
        number (bandId (i, "q"), n + " ancho", q, bandDefs[i].q);
    }
    choice ("key", "Tonalidad", { "Do","Do#","Re","Re#","Mi","Fa","Fa#","Sol","Sol#","La","La#","Si" }, 0);
    choice ("scale", "Escala", { "Mayor", "Menor", U ("Menor armónica"), U ("Pentatónica mayor"), U ("Pentatónica menor"), U ("Dórica"), "Frigia" }, 1);
    choice ("style", "Estilo", styleNames(), 0);
    choice ("dlytime", "Tiempo delay", { "1/16", "1/8", "3/16", "1/4" }, 2);
    choice ("slicing", "Cortes", { U ("Automático"), "8 iguales", "16 iguales" }, 0);
    toggle ("sync", "Tempo de FL", true);
    toggle ("tape", "Modo cinta", false);
    toggle ("fxrandom", "FX al azar", false);
    number ("bpm", "BPM", { 10.0f, 522.0f, 0.001f }, 95.0f);
    return l;
}

void ShopProcessor::set (const juce::String& id, float v)
{
    auto* p = params.getParameter (id);
    p->setValueNotifyingHost (p->convertTo0to1 (v));
}

Settings ShopProcessor::settings() const
{
    Settings s;
    float* f[numKnobs] = { &s.pitch, &s.formant, &s.tune, &s.gate, &s.attack, &s.stutter, &s.reverse, &s.drive,
                           &s.cutoff, &s.width, &s.swing, &s.revMix, &s.revSize, &s.dlyMix, &s.dlyFb, &s.gain,
                           &s.decay, &s.preDelay, &s.revWidth, &s.damp, &s.revLow, &s.revHigh, &s.lowCut };
    for (int i = 0; i < numKnobs; ++i) *f[i] = value (knobDefs[i].id);
    s.dlyFb *= 0.85f;
    s.key = (int) value ("key"); s.scale = (int) value ("scale"); s.dlyTime = (int) value ("dlytime");
    s.tape = value ("tape") > 0.5f;
    s.revType = (int) value ("revtype");
    return s;
}

void ShopProcessor::prepareToPlay (double sr, int)
{
    rate = sr; recording = false; recorded = 0;
    record.setSize (2, (int) (sr * 30.0));
    engine.prepare (sr);
    bands = std::make_unique<BandValues> (params);
}

bool ShopProcessor::isBusesLayoutSupported (const BusesLayout& b) const
{
    return b.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && b.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
}

void ShopProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    double hostBpm = 0, hostBeat = 0; bool hostPlaying = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            hostBpm = pos->getBpm().orFallback (0.0);
            hostBeat = pos->getPpqPosition().orFallback (0.0);
            hostPlaying = pos->getIsPlaying();
        }
    hostTempo = (float) hostBpm;
    hostRunning = hostPlaying;
    if (! hostPlaying) held = false;
    if (recording)   // mientras transfiere, se escucha el audio original
    {
        const int count = juce::jmin (n, record.getNumSamples() - recorded.load());
        for (int c = 0; c < 2 && count > 0; ++c) record.copyFrom (c, recorded, buffer, c, 0, count);
        recorded += juce::jmax (0, count);
        return;
    }
    const double bpm = value ("sync") > 0.5f && hostBpm > 0 ? hostBpm : (double) value ("bpm");
    currentBpm = (float) bpm;

    {
        const juce::SpinLock::ScopedTryLockType sl (lock);
        if (sl.isLocked())
        {
            if (playingSample != sample) { engine.stopVoices(); playingSample = sample; }
            playingPattern = pattern;
        }
    }
    if (playingSample == nullptr || bands == nullptr) return;   // sin muestra, el audio pasa limpio
    const Sample& s = *playingSample;

    auto st = settings();
    bands->fill (st);
    engine.update (st);
    buffer.clear();

    const int up = padUp.exchange (-1), down = padDown.exchange (-1);
    if (down >= 0) engine.trigger (s, down, 0, Engine::held, false, 1000 + down);
    if (up >= 0) engine.release (1000 + up);

    const bool seq = ! held && (playing || (hostPlaying && value ("follow") > 0.5f));
    if (wasSounding && ! seq) engine.releaseAll();
    wasSounding = seq;
    sounding = seq;
    double startBeat = 0;
    if (seq)
    {
        if (hostPlaying) beat = hostBeat;
        startBeat = beat;
    }
    auto run = [&] (int from, int count)
    {
        if (count <= 0) return;
        if (seq) renderPattern (engine, s, st, playingPattern, buffer, startBeat + from * bpm / 60.0 / rate, bpm, from, count);
        else engine.render (s, buffer, from, count, bpm);
    };
    int done = 0;
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        if (! msg.isNoteOnOrOff()) continue;
        const int at = juce::jlimit (done, n, m.samplePosition);
        run (done, at - done);
        done = at;
        int slice = 0, degree = 0;
        if (msg.isNoteOn() && midimap::decode (msg.getNoteNumber(), slice, degree))
            engine.trigger (s, slice, degree, Engine::held, msg.getVelocity() < 64, msg.getNoteNumber());
        else if (msg.isNoteOff()) engine.release (msg.getNoteNumber());
    }
    run (done, n - done);

    if (seq)
    {
        beat += n * bpm / 60.0 / rate;
        step = (int) ((((juce::int64) std::floor (startBeat * 4.0)) % 32 + 32) % 32);
    }
    else { beat = 0; step = -1; }
    head = engine.playhead (s);
    level = buffer.getMagnitude (0, n);
    reduction = engine.reduction();
}

// ---------------- audio ----------------
std::shared_ptr<Sample> ShopProcessor::getSample() { const juce::SpinLock::ScopedLockType sl (lock); return sample; }
Pattern ShopProcessor::getPattern() { const juce::SpinLock::ScopedLockType sl (lock); return pattern; }

void ShopProcessor::setSample (std::shared_ptr<Sample> s)
{
    if (s != nullptr) keepAlive.push_back (s);
    bool fresh;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        sample = std::move (s);
        fresh = std::none_of (pattern.begin(), pattern.end(), [] (const Step& x) { return x.slice >= 0; });
    }
    keepAlive.erase (std::remove_if (keepAlive.begin(), keepAlive.end(), [] (const auto& p) { return p.use_count() == 1; }), keepAlive.end());
    if (fresh) rebuild();
    ++editorStateVersion;
}

void ShopProcessor::commit (juce::AudioBuffer<float>&& audio, double sr)
{
    if (audio.getNumSamples() < 4096 || audio.getMagnitude (0, audio.getNumSamples()) < 0.001f) return;
    auto s = std::make_shared<Sample>();
    s->audio = std::move (audio); s->sr = sr;
    analysis::pitchMarks (*s);
    slicingUsed = (int) value ("slicing");
    analysis::slice (*s, slicingUsed);
    setSample (s);
}

bool ShopProcessor::load (const juce::File& file)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (r == nullptr) return false;
    const int n = (int) juce::jmin (r->lengthInSamples, (juce::int64) (r->sampleRate * 30.0));
    juce::AudioBuffer<float> b (2, n);
    r->read (&b, 0, n, 0, true, true);
    commit (std::move (b), r->sampleRate);
    return true;
}

void ShopProcessor::reslice()
{
    if (auto s = getSample())
    {
        auto copy = std::make_shared<Sample> (*s);
        slicingUsed = (int) value ("slicing");
        analysis::slice (*copy, slicingUsed);
        setSample (copy);
    }
}

void ShopProcessor::moveCut (int i, int position)
{
    auto s = getSample();
    if (s == nullptr || i <= 0 || i >= (int) s->slices.size()) return;
    auto copy = std::make_shared<Sample> (*s);
    auto& a = copy->slices[(size_t) i - 1]; auto& b = copy->slices[(size_t) i];
    const int lo = a.start + 2048, hi = b.end - 2048;
    if (hi <= lo) return;
    a.end = b.start = juce::jlimit (lo, hi, position);
    a.midi = analysis::sliceMidi (*copy, a.start, a.end);
    b.midi = analysis::sliceMidi (*copy, b.start, b.end);
    setSample (copy);
}

void ShopProcessor::toggleTransfer()
{
    if (! recording)
    {
        playing = false;
        held = true;
        const juce::ScopedLock sl (getCallbackLock());
        recorded = 0; recording = true;
        return;
    }
    juce::AudioBuffer<float> copy;
    {
        const juce::ScopedLock sl (getCallbackLock());
        recording = false;
        int first = 0;   // quita el silencio inicial
        while (first < recorded && std::abs (record.getSample (0, first)) + std::abs (record.getSample (1, first)) < 0.01f) ++first;
        if (first >= recorded) return;
        copy.setSize (2, recorded - first);
        for (int c = 0; c < 2; ++c) copy.copyFrom (c, 0, record, c, first, recorded - first);
    }
    commit (std::move (copy), rate);
}

// Barra espaciadora y botón Tocar
void ShopProcessor::togglePlay()
{
    if (recording) return;
    if (sounding || playing) { playing = false; sounding = false; held = hostRunning.load(); }
    else { held = false; playing = true; }
}
void ShopProcessor::applyReverbType (int i)
{
    reverbTypeUsed = i;
    if (i < 0 || i >= numReverbTypes) return;
    const auto& t = reverbTypes[i];
    const std::pair<int, float> v[] = { { kRevSize, t.size }, { kDecay, t.decay }, { kPre, t.pre },
                                        { kDamp, t.damp }, { kRevLow, t.low }, { kRevHigh, t.high } };
    for (auto& [knob, amount] : v)
        if (! knobLock[(size_t) knob]) set (knobDefs[knob].id, amount);
}

// ---------------- secuencia ----------------
void ShopProcessor::pushHistory()
{
    history.push_back (getPattern());
    if (history.size() > 50) history.erase (history.begin());
}
void ShopProcessor::rebuild()
{
    const int style = (int) value ("style");
    const juce::SpinLock::ScopedLockType sl (lock);
    pattern = makePattern (seed, style, sample ? (int) sample->slices.size() : 0, pattern);
}
void ShopProcessor::generate (juce::int64 newSeed)
{
    pushHistory();
    seed = newSeed;
    if (value ("fxrandom") > 0.5f)
    {
        juce::Random r (newSeed ^ 0x44);
        const struct { int knob; float lo, hi; } ranges[] = {
            { kFormant, -5, 5 }, { kGate, .5f, 1 }, { kStutter, 0, .35f }, { kReverse, 0, .2f }, { kDrive, 0, .45f },
            { kCutoff, .75f, 1 }, { kWidth, .4f, 1 }, { kSwing, 0, .35f }, { kRevMix, 0, .35f }, { kRevSize, .2f, .8f },
            { kDlyMix, 0, .3f }, { kDlyFb, 0, .5f }, { kDecay, .5f, 3.5f }, { kPre, 0, 60 } };
        for (auto& x : ranges)
        {
            const float v = x.lo + r.nextFloat() * (x.hi - x.lo);
            if (! knobLock[(size_t) x.knob]) set (knobDefs[x.knob].id, v);
        }
    }
    rebuild();
}
void ShopProcessor::undo()
{
    if (history.empty()) return;
    const juce::SpinLock::ScopedLockType sl (lock);
    pattern = history.back();
    history.pop_back();
}
void ShopProcessor::editStep (int i, const Step& s)
{
    pushHistory();
    const juce::SpinLock::ScopedLockType sl (lock);
    pattern[(size_t) i] = s;
}
void ShopProcessor::toggleLock (int i)
{
    const auto st = settings();
    auto s = getPattern()[(size_t) i];
    // al fijarlo se congelan los efectos que se están oyendo
    if (! s.locked) { s.reverse = st.stepReverse (s); s.stutter = st.stepStutter (s); s.rr = s.rs = 2.0f; }
    s.locked = ! s.locked;
    editStep (i, s);
}
void ShopProcessor::unlockAll()
{
    pushHistory();
    knobLock.fill (false);
    const juce::SpinLock::ScopedLockType sl (lock);
    for (auto& s : pattern) s.locked = false;
}

// ---------------- presets ----------------
juce::File ShopProcessor::presetFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("44 Musik Group").getChildFile ("Plug-shop Pro").getChildFile ("Presets");
}
juce::Array<juce::File> ShopProcessor::userPresets() const
{
    auto files = presetFolder().findChildFiles (juce::File::findFiles, false, "*.plugshop");
    files.sort();
    return files;
}
void ShopProcessor::applyFactory (int i)
{
    if (i < 0 || i >= numFactory) return;
    const auto& p = factoryPresets[i];
    const int room = p.revSize >= .85f ? 3 : p.revSize >= .65f ? 2 : p.revSize >= .4f ? 1 : 0;
    const auto& t = reverbTypes[room];
    const float v[numKnobs] = { p.pitch, p.formant, p.tune, p.gate, p.attack, p.stutter, p.reverse, p.drive,
                                p.cutoff, p.width, p.swing, p.revMix, p.revSize, p.dlyMix, p.dlyFb, value ("gain"),
                                t.decay, t.pre, .8f, t.damp, t.low, t.high, 0.0f };
    for (int k = 0; k < numKnobs; ++k)
        if (k != kGain && ! knobLock[(size_t) k]) set (knobDefs[k].id, v[k]);
    set ("style", (float) p.style);
    set ("dlytime", (float) p.dlyTime);
    set ("tape", p.tape ? 1.0f : 0.0f);
    set ("revtype", (float) room);
    reverbTypeUsed = room;
    const float gains[numBands] = { 0, p.g1, p.g2, p.g3, p.g4, p.g5 };
    for (int b = 0; b < numBands; ++b)
    {
        set (bandId (b, "on"), 1.0f);
        set (bandId (b, "f"), b == 0 ? p.hp : bandDefs[b].freq);
        set (bandId (b, "g"), gains[b]);
        set (bandId (b, "q"), bandDefs[b].q);
    }
    presetName = U (p.name);
    pushHistory();
    rebuild();
    ++editorStateVersion;
}
static juce::StringArray presetIds()
{
    juce::StringArray ids { "style", "dlytime", "tape", "revtype" };
    for (auto& k : knobDefs) ids.add (k.id);
    for (int i = 0; i < numBands; ++i)
        for (auto* what : { "on", "f", "g", "q" }) ids.add (bandId (i, what));
    return ids;
}
bool ShopProcessor::savePreset (const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty() || ! presetFolder().createDirectory()) return false;
    juce::XmlElement xml ("PlugShopPreset");
    for (auto& id : presetIds()) xml.setAttribute (id, (double) value (id));
    if (! xml.writeTo (presetFolder().getChildFile (clean + ".plugshop"))) return false;
    presetName = clean;
    ++editorStateVersion;
    return true;
}
bool ShopProcessor::loadPreset (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName ("PlugShopPreset")) return false;
    for (auto& id : presetIds())
    {
        bool locked = false;
        for (int k = 0; k < numKnobs; ++k) if (id == knobDefs[k].id) locked = knobLock[(size_t) k];
        if (! locked && xml->hasAttribute (id)) set (id, (float) xml->getDoubleAttribute (id));
    }
    reverbTypeUsed = (int) value ("revtype");
    presetName = file.getFileNameWithoutExtension();
    pushHistory();
    rebuild();
    ++editorStateVersion;
    return true;
}

// ---------------- exportar ----------------
juce::File ShopProcessor::exportWav()
{
    auto s = getSample(); if (s == nullptr) return {};
    const auto p = getPattern();
    auto st = settings(); BandValues (params).fill (st);
    const double bpm = currentBpm.load();
    const int loop = (int) std::round (8.0 * 60.0 / bpm * rate);
    Engine e; e.prepare (rate); e.update (st);
    juce::AudioBuffer<float> out (2, loop);
    // dos vueltas y se guarda la segunda: así las colas empalman al repetir
    for (int pass = 0; pass < 2; ++pass)
    {
        out.clear();
        for (int pos = 0; pos < loop; pos += 512)
            renderPattern (e, *s, st, p, out, pass * 8.0 + pos * bpm / 60.0 / rate, bpm, pos, juce::jmin (512, loop - pos));
    }
    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                    .getNonexistentChildFile ("PlugShopPro_" + juce::String ((int) bpm) + "bpm", ".wav");
    juce::WavAudioFormat wav;
    auto stream = file.createOutputStream();
    if (stream == nullptr) return {};
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream.get(), rate, 2, 24, {}, 0));
    if (w == nullptr) return {};
    stream.release();
    w->writeFromAudioSampleBuffer (out, 0, loop);
    return file;
}

juce::File ShopProcessor::exportMidi (bool melody)
{
    auto s = getSample(); if (s == nullptr) return {};
    const auto p = getPattern(); const auto st = settings();
    const double bpm = currentBpm.load(), ppq = 960.0;
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::round (60000000.0 / bpm)), 0);
    for (int k = 0; k < 32; ++k)
    {
        const auto& step = p[(size_t) k];
        if (step.slice < 0 || step.slice >= (int) s->slices.size()) continue;
        const bool stut = st.stepStutter (step);
        int note = midimap::noteFor (step.slice, step.degree);
        if (melody)
            note = juce::jlimit (0, 127, (int) st.pitch + music::moveDegrees (
                       music::snap (s->slices[(size_t) step.slice].midi, st.key, st.scale), step.degree, st.key, st.scale));
        const auto velocity = (juce::uint8) (! melody && st.stepReverse (step) ? 50 : 100);
        double length = stut ? 0.11 : step.length * 0.25 * st.gate;
        for (int j = 1; j < 32 && ! stut; ++j)   // termina donde entra el siguiente
            if (p[(size_t) ((k + j) % 32)].slice >= 0)
            { length = juce::jmin (length, stepOnset (k + j, st.swing) - stepOnset (k, st.swing)); break; }
        for (int rep = 0; rep < (stut ? 2 : 1); ++rep)
        {
            const double on = stepOnset (k, st.swing) + rep * 0.125, off = juce::jmin (8.0, on + length);
            track.addEvent (juce::MidiMessage::noteOn (1, note, velocity), on * ppq);
            track.addEvent (juce::MidiMessage::noteOff (1, note), off * ppq - 1.0);
        }
    }
    track.addEvent (juce::MidiMessage::endOfTrack(), 8.0 * ppq);
    track.sort(); track.updateMatchedPairs();
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote ((int) ppq);
    mf.addTrack (track);
    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                    .getNonexistentChildFile (melody ? "PlugShopPro_melodia" : "PlugShopPro_cortes", ".mid");
    juce::FileOutputStream out (file);
    if (! out.openedOk() || ! mf.writeTo (out)) return {};
    return file;
}

// ---------------- guardar el proyecto ----------------
void ShopProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = params.copyState();
    juce::String steps, locks;
    for (auto& s : getPattern())
        steps << s.slice << " " << s.degree << " " << s.length << " " << (int) s.reverse << " " << (int) s.stutter << " "
              << (int) s.locked << " " << s.rr << " " << s.rs << ";";
    for (bool b : knobLock) locks << (b ? "1" : "0");
    state.setProperty ("steps", steps, nullptr);
    state.setProperty ("locks", locks, nullptr);
    state.setProperty ("preset", presetName, nullptr);
    state.setProperty ("seed", seed, nullptr);
    if (auto s = getSample())
    {
        juce::MemoryBlock audio;
        for (int c = 0; c < 2; ++c) audio.append (s->audio.getReadPointer (c), sizeof (float) * (size_t) s->audio.getNumSamples());
        juce::String cuts;
        for (auto& sl : s->slices) cuts << sl.start << " " << sl.end << " " << sl.midi << ";";
        state.setProperty ("audio", audio, nullptr);
        state.setProperty ("cuts", cuts, nullptr);
        state.setProperty ("rate", s->sr, nullptr);
    }
    juce::MemoryOutputStream out (dest, false);
    state.writeToStream (out);
}

void ShopProcessor::setStateInformation (const void* data, int size)
{
    auto state = juce::ValueTree::readFromData (data, (size_t) size);
    if (! state.isValid()) return;
    std::shared_ptr<Sample> s;
    if (auto* audio = state.getProperty ("audio").getBinaryData())
    {
        const int n = (int) (audio->getSize() / (2 * sizeof (float)));
        s = std::make_shared<Sample>();
        s->sr = state.getProperty ("rate", 44100.0);
        s->audio.setSize (2, n);
        for (int c = 0; c < 2; ++c) s->audio.copyFrom (c, 0, static_cast<const float*> (audio->getData()) + c * n, n);
        analysis::pitchMarks (*s);
        for (auto& item : juce::StringArray::fromTokens (state.getProperty ("cuts").toString(), ";", ""))
        {
            auto t = juce::StringArray::fromTokens (item, " ", "");
            if (t.size() == 3) s->slices.push_back ({ juce::jlimit (0, n, t[0].getIntValue()), juce::jlimit (0, n, t[1].getIntValue()), t[2].getFloatValue() });
        }
        state.removeProperty ("audio", nullptr);
    }
    Pattern p;
    const auto steps = juce::StringArray::fromTokens (state.getProperty ("steps").toString(), ";", "");
    for (int i = 0; i < juce::jmin (32, steps.size()); ++i)
    {
        auto t = juce::StringArray::fromTokens (steps[i], " ", "");
        if (t.size() == 8)
            p[(size_t) i] = { t[0].getIntValue(), t[1].getIntValue(), t[2].getIntValue(), t[3].getIntValue() != 0,
                              t[4].getIntValue() != 0, t[5].getIntValue() != 0, t[6].getFloatValue(), t[7].getFloatValue() };
    }
    const auto locks = state.getProperty ("locks").toString();
    for (int i = 0; i < numKnobs; ++i) knobLock[(size_t) i] = i < locks.length() && locks[i] == '1';
    presetName = state.getProperty ("preset", presetName).toString();
    seed = (juce::int64) state.getProperty ("seed", 1);
    params.replaceState (state);
    slicingUsed = (int) value ("slicing");
    reverbTypeUsed = (int) value ("revtype");
    { const juce::SpinLock::ScopedLockType sl (lock); pattern = p; }
    history.clear();
    if (s != nullptr) setSample (s);
    ++editorStateVersion;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ShopProcessor(); }
