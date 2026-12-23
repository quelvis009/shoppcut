#pragma once
#include "Reverb.h"

namespace eq {
using Coefs = std::array<float, 5>;   // b0 b1 b2 a1 a2
// banda 0 = pasa altos, 1 = grave (estante), 2-4 = campanas, 5 = aire (estante)
inline Coefs make (int index, const Band& b, double sr)
{
    if (! b.on) return { 1, 0, 0, 0, 0 };
    using A = juce::dsp::IIR::ArrayCoefficients<float>;
    const float f = juce::jlimit (20.0f, (float) sr * 0.45f, b.freq);
    const float g = juce::Decibels::decibelsToGain (b.gain);
    const auto c = index == 0 ? A::makeHighPass (sr, f, b.q)
                 : index == 1 ? A::makeLowShelf (sr, f, b.q, g)
                 : index == 5 ? A::makeHighShelf (sr, f, b.q, g)
                              : A::makePeakFilter (sr, f, b.q, g);
    return { c[0] / c[3], c[1] / c[3], c[2] / c[3], c[4] / c[3], c[5] / c[3] };
}
inline float magnitude (const Coefs& c, double hz, double sr)
{
    const auto z = std::polar (1.0, -juce::MathConstants<double>::twoPi * hz / sr);
    const auto num = (double) c[0] + (double) c[1] * z + (double) c[2] * z * z;
    const auto den = 1.0 + (double) c[3] * z + (double) c[4] * z * z;
    return (float) std::abs (num / den);
}
}

// Toca los cortes y aplica los efectos. Se usa en vivo y al exportar.
class Engine
{
public:
    static constexpr int held = 1 << 30;

    void prepare (double rate)
    {
        sr = rate;
        reverb.prepare (rate);
        limiter.prepare (rate);
        delay.setSize (2, (int) (rate * 4.0));
        wet.setSize (2, blockSize);
        reset();
    }
    void reset()
    {
        stopVoices();
        delay.clear(); reverb.reset(); limiter.reset(); write = 0;
        for (int c = 0; c < 2; ++c) { lp1[c] = 0; lp2[c] = 0; for (auto& z : state[c]) z = { 0, 0 }; lowCutState[c] = { 0, 0 }; }
    }
    void stopVoices() { for (auto& v : voices) v.active = false; }
    void update (const Settings& s)
    {
        set = s;
        for (int i = 0; i < numBands; ++i) coefs[(size_t) i] = eq::make (i, set.eq[i], sr);
        lowCutCoefs = eq::make (0, { true, 20.0f * std::pow (50.0f, set.lowCut), 0, 0.71f }, sr);   // 20 a 1000 Hz
        reverb.update ({ set.revType, set.revMix, set.revSize, set.decay, set.preDelay, set.revWidth, set.damp, set.revLow, set.revHigh });
    }
    void trigger (const Sample& s, int index, int degree, int length, bool reverse, int tag = -1)
    {
        if (index < 0 || index >= (int) s.slices.size()) return;
        const auto& sl = s.slices[(size_t) index];
        if (sl.end - sl.start < 64 || sl.end > s.audio.getNumSamples()) return;
        for (auto& v : voices) v.release = true;   // monofónico, como un chop clásico
        next = (next + 1) % (int) voices.size();
        auto& v = voices[(size_t) next];
        const int target = music::moveDegrees (music::snap (sl.midi, set.key, set.scale), degree, set.key, set.scale);
        const float semis = set.pitch + set.tune * ((float) target - sl.midi);
        v = Voice();
        v.active = true; v.start = sl.start; v.end = sl.end; v.slice = index; v.tag = tag;
        v.ratio = std::pow (2.0, semis / 12.0);
        v.formant = std::pow (2.0, set.formant / 12.0);
        v.speed = s.sr / sr;
        v.tape = set.tape; v.reverse = reverse; v.remaining = juce::jmax (32, length);
        v.direct = ! v.tape && std::abs (semis) < 0.05f && std::abs (set.formant) < 0.05f;
    }
    float reduction() const { return limiter.lowest; }
    void releaseAll() { for (auto& v : voices) v.release = true; }
    void release (int tag) { for (auto& v : voices) if (v.tag == tag) v.release = true; }

    // Posición (0..1) dentro del audio de la voz que suena, o -1
    float playhead (const Sample& s) const
    {
        const auto& v = voices[(size_t) next];
        if (! v.active || v.release) return -1.0f;
        const double p = juce::jmin ((double) (v.end - v.start), v.time * v.speed * (v.tape ? v.ratio : 1.0));
        return (float) ((v.reverse ? v.end - p : v.start + p) / juce::jmax (1, s.audio.getNumSamples()));
    }

    // Suma la salida en "out"
    void render (const Sample& s, juce::AudioBuffer<float>& out, int from, int num, double bpm)
    {
        while (num > 0)
        {
            const int n = juce::jmin (num, blockSize);
            renderBlock (s, n, bpm);
            for (int c = 0; c < out.getNumChannels(); ++c) out.addFrom (c, from, wet, juce::jmin (c, 1), 0, n);
            from += n; num -= n;
        }
    }
    double sr = 44100.0;

private:
    static constexpr int blockSize = 512, maxGrains = 24;
    struct Grain { bool active = false; double centre = 0, half = 1, source = 0; };
    struct Voice
    {
        bool active = false, release = false, tape = false, reverse = false, direct = false;
        int start = 0, end = 0, remaining = 0, slice = 0, tag = -1;
        double time = 0, ratio = 1, formant = 1, speed = 1, nextCentre = 0;
        float env = 0;
        std::array<Grain, maxGrains> grains;
    };

    static float sampleAt (const Sample& s, int ch, const Voice& v, double pos)
    {
        pos = juce::jlimit ((double) v.start, (double) v.end - 2, pos);
        const int i = (int) pos; const float f = (float) (pos - i);
        const float* d = s.audio.getReadPointer (ch);
        return d[i] + f * (d[i + 1] - d[i]);
    }
    // Lanza los granos cuyo comienzo ya llegó (cada uno dura dos periodos de la voz)
    static void spawn (const Sample& s, Voice& v)
    {
        for (int guard = 0; guard < 8; ++guard)
        {
            const double travelled = v.nextCentre * v.speed;
            const double source = v.reverse ? v.end - 1 - travelled : v.start + travelled;
            const int wanted = (int) juce::jlimit ((double) v.start, (double) v.end - 1, source);
            auto it = std::lower_bound (s.marks.begin(), s.marks.end(), wanted);
            if (it == s.marks.end()) --it;
            else if (it != s.marks.begin() && wanted - *(it - 1) < *it - wanted) --it;
            const auto m = (size_t) (it - s.marks.begin());
            const double half = juce::jmax (16.0, (double) s.periods[m] / v.speed);
            if (v.nextCentre - half > v.time) return;
            for (auto& g : v.grains)
                if (! g.active) { g = { true, v.nextCentre, half, (double) s.marks[m] }; break; }
            v.nextCentre += half / v.ratio;
        }
    }
    void renderVoice (const Sample& s, Voice& v, int num)
    {
        const int len = v.end - v.start, chans = s.audio.getNumChannels();
        const float attack = 1.0f / (float) (sr * (0.0015 + set.attack * 0.08)), fall = 1.0f / (float) (sr * 0.005);
        for (int i = 0; i < num && v.active; ++i)
        {
            const double travelled = v.time * v.speed * (v.tape ? v.ratio : 1.0);
            if (travelled >= len - 1 || (v.release && v.env <= 0.0f)) { v.active = false; break; }
            if (v.remaining != held && --v.remaining <= 0) v.release = true;
            v.env = v.release ? juce::jmax (0.0f, v.env - fall) : juce::jmin (1.0f, v.env + attack);
            const float edge = juce::jmin (1.0f, (float) (len - travelled) / 128.0f);
            float value[2] = { 0, 0 };
            if (v.tape || v.direct || s.marks.empty())
            {
                const double pos = v.reverse ? v.end - 2 - travelled : v.start + travelled;
                for (int c = 0; c < 2; ++c) value[c] = sampleAt (s, juce::jmin (c, chans - 1), v, pos);
            }
            else
            {
                spawn (s, v);
                float weight = 0;
                for (auto& g : v.grains)
                {
                    if (! g.active) continue;
                    const double t = v.time - g.centre;
                    if (t >= g.half) { g.active = false; continue; }
                    if (t <= -g.half) continue;
                    const float w = 0.5f + 0.5f * (float) std::cos (juce::MathConstants<double>::pi * t / g.half);
                    const double pos = g.source + (v.reverse ? -1.0 : 1.0) * t * v.speed * v.formant;
                    for (int c = 0; c < 2; ++c) value[c] += w * sampleAt (s, juce::jmin (c, chans - 1), v, pos);
                    weight += w;
                }
                if (weight > 1.0f) { value[0] /= weight; value[1] /= weight; }
            }
            for (int c = 0; c < 2; ++c) wet.addSample (c, i, value[c] * v.env * edge);
            v.time += 1;
        }
    }
    void renderBlock (const Sample& s, int num, double bpm)
    {
        wet.clear();
        for (auto& v : voices) if (v.active) renderVoice (s, v, num);

        const double beats[] = { 0.25, 0.5, 0.75, 1.0 };
        const int dly = juce::jlimit (1, delay.getNumSamples() - 1, (int) (beats[juce::jlimit (0, 3, set.dlyTime)] * 60.0 / bpm * sr));
        const float hz = juce::jmin (200.0f * std::pow (100.0f, set.cutoff), (float) sr * 0.45f);
        const float lpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * hz / (float) sr);
        const bool filtering = set.cutoff < 0.995f;
        const float drive = 1.0f + set.drive * 8.0f, makeup = 1.0f / std::sqrt (drive);
        float* l = wet.getWritePointer (0); float* r = wet.getWritePointer (1);
        for (int i = 0; i < num; ++i)
        {
            float in[2] = { l[i], r[i] };
            for (int c = 0; c < 2; ++c)
            {
                for (int b = 0; b < numBands; ++b)
                {
                    const auto& k = coefs[(size_t) b]; auto& z = state[c][(size_t) b];
                    const float y = k[0] * in[c] + z[0];
                    z[0] = k[1] * in[c] - k[3] * y + z[1];
                    z[1] = k[2] * in[c] - k[4] * y;
                    in[c] = y;
                }
                {
                    const auto& k = lowCutCoefs; auto& z = lowCutState[c];
                    const float y = k[0] * in[c] + z[0];
                    z[0] = k[1] * in[c] - k[3] * y + z[1];
                    z[1] = k[2] * in[c] - k[4] * y;
                    if (set.lowCut > 0.005f) in[c] = y;
                }
                if (set.drive > 0.001f) in[c] += set.drive * (std::tanh (in[c] * drive) * makeup - in[c]);
                lp1[c] += lpCoef * (in[c] - lp1[c]); lp2[c] += lpCoef * (lp1[c] - lp2[c]);
                if (filtering) in[c] = lp2[c];
            }
            const int rp = (write - dly + delay.getNumSamples()) % delay.getNumSamples();
            const float dl = delay.getSample (0, rp), dr = delay.getSample (1, rp);
            delay.setSample (0, write, (in[0] + in[1]) * 0.5f + dr * set.dlyFb);   // ping-pong
            delay.setSample (1, write, dl * set.dlyFb);
            write = (write + 1) % delay.getNumSamples();
            l[i] = in[0] + dl * set.dlyMix; r[i] = in[1] + dr * set.dlyMix;
        }
        reverb.process (l, r, num);
        const float gain = set.gain * 1.4f, width = set.width * 1.6f;
        for (int i = 0; i < num; ++i)
        {
            const float mid = (l[i] + r[i]) * 0.5f, side = (l[i] - r[i]) * 0.5f * width;
            l[i] = (mid + side) * gain;
            r[i] = (mid - side) * gain;
        }
        limiter.process (l, r, num);
    }

    Settings set;
    std::array<Voice, 6> voices;
    std::array<eq::Coefs, numBands> coefs {};
    std::array<std::array<float, 2>, numBands> state[2] {};
    int next = 0, write = 0;
    eq::Coefs lowCutCoefs {};
    std::array<float, 2> lowCutState[2] {};
    juce::AudioBuffer<float> delay, wet;
    RoomReverb reverb;
    Limiter limiter;
    float lp1[2] {}, lp2[2] {};
};

// Momento (en negras) en que entra un paso
inline double stepOnset (juce::int64 k, float swing) { return (double) k * 0.25 + ((k & 1) ? swing * 0.12 : 0.0); }

// Secuenciador: dispara los pasos dentro de un bloque de audio, con precisión de muestra
inline void renderPattern (Engine& e, const Sample& s, const Settings& set, const Pattern& p,
                           juce::AudioBuffer<float>& out, double beat, double bpm, int from, int num)
{
    const double perSample = bpm / 60.0 / e.sr;
    const double endBeat = beat + num * perSample;
    int done = 0;
    for (auto k = (juce::int64) std::floor (beat / 0.25) - 2; (double) k * 0.25 < endBeat; ++k)
    {
        const Step& st = p[(size_t) (((k % 32) + 32) % 32)];
        if (st.slice < 0) continue;
        const bool stut = set.stepStutter (st);
        for (int rep = 0; rep < (stut ? 2 : 1); ++rep)
        {
            const double when = stepOnset (k, set.swing) + rep * 0.125;
            if (when < beat - perSample * 0.5 || when >= endBeat - perSample * 0.5) continue;
            const int at = juce::jlimit (done, num - 1, juce::roundToInt ((when - beat) / perSample));
            e.render (s, out, from + done, at - done, bpm);
            done = at;
            const double beats = stut ? 0.11 : st.length * 0.25 * set.gate;
            e.trigger (s, st.slice, st.degree, (int) (beats / perSample), set.stepReverse (st));
        }
    }
    e.render (s, out, from + done, num - done, bpm);
}
