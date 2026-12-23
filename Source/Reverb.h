#pragma once
#include "Model.h"

struct ReverbType { const char* name; float scale, diffusion, mod, size, decay, pre, damp, low, high; };
static const ReverbType reverbTypes[] = {
    { "Habitacion", .5f,  .6f,  0,  .25f, .6f,  5,  .5f,  120, 12000 },
    { "Sala",       .8f,  .65f, 4,  .4f,  1.4f, 15, .4f,  120, 12000 },
    { "Hall",       1.2f, .7f,  8,  .6f,  2.8f, 30, .4f,  150, 10000 },
    { "Catedral",   1.8f, .72f, 8,  .85f, 6.5f, 50, .55f, 150, 8000 },
    { "Placa",      .7f,  .75f, 10, .5f,  2.0f, 0,  .15f, 200, 16000 },
    { "Camara",     .65f, .7f,  3,  .35f, 1.1f, 8,  .3f,  150, 14000 },
    { "Ambiente",   .4f,  .55f, 0,  .2f,  .35f, 0,  .3f,  150, 15000 },
    { "Infinita",   1.5f, .72f, 12, .8f,  18,   20, .35f, 180, 9000 } };
constexpr int numReverbTypes = (int) (sizeof (reverbTypes) / sizeof (ReverbType));

struct ReverbSettings { int type = 1; float mix = .15f, size = .4f, decay = 1.4f, pre = 15, width = .8f, damp = .4f, low = 120, high = 12000; };

// Reverb de 8 líneas realimentadas con difusores de entrada
class RoomReverb
{
public:
    void prepare (double rate)
    {
        sr = rate;
        for (auto& l : lines) l.data.assign ((size_t) (rate * 0.4), 0.0f);
        for (auto& c : diffusers) for (auto& d : c) d.data.assign ((size_t) (rate * 0.03), 0.0f);
        for (auto& p : predelay) p.data.assign ((size_t) (rate * 0.3), 0.0f);
        fresh = true;
        reset();
    }
    void reset()
    {
        for (auto& l : lines) { std::fill (l.data.begin(), l.data.end(), 0.0f); l.write = 0; l.low = 0; }
        for (auto& c : diffusers) for (auto& d : c) { std::fill (d.data.begin(), d.data.end(), 0.0f); d.write = 0; }
        for (auto& p : predelay) { std::fill (p.data.begin(), p.data.end(), 0.0f); p.write = 0; }
        for (int c = 0; c < 2; ++c) { lowState[c] = 0; highState[c] = 0; }
        phase = 0;
    }
    void update (const ReverbSettings& s)
    {
        set = s;
        const auto& t = reverbTypes[juce::jlimit (0, numReverbTypes - 1, s.type)];
        static const float ms[] = { 29.7f, 37.1f, 41.1f, 43.7f, 53.0f, 59.9f, 67.7f, 73.3f };
        float squares = 0;
        for (int i = 0; i < 8; ++i)
        {
            auto& l = lines[(size_t) i];
            l.target = (float) (ms[i] * 0.001 * sr) * t.scale * (0.35f + s.size * 1.3f);
            if (fresh) l.length = l.target;
            l.gain = std::pow (10.0f, -3.0f * l.target / (float) (sr * juce::jmax (0.1f, s.decay)));
            squares += l.gain * l.gain;
        }
        fresh = false;
        inputGain = 0.35f * std::sqrt (juce::jmax (0.02f, 1.0f - squares / 8.0f));
        diffusion = t.diffusion; modDepth = t.mod * (float) (sr / 44100.0);
        dampCoef = 1.0f - s.damp * 0.85f;
        lowCoef = coef (s.low); highCoef = coef (s.high);
        preSamples = juce::jlimit (1, (int) predelay[0].data.size() - 1, (int) (s.pre * 0.001 * sr) + 1);
    }
    void process (float* left, float* right, int num)
    {
        static const float apMs[2][4] = { { 4.7f, 3.6f, 12.7f, 9.3f }, { 5.1f, 3.3f, 11.9f, 9.9f } };
        const float dry = 1.0f - set.mix * 0.4f;
        for (int n = 0; n < num; ++n)
        {
            float in[2] = { left[n], right[n] };
            for (int c = 0; c < 2; ++c)
            {
                auto& p = predelay[c];
                const int size = (int) p.data.size();
                p.data[(size_t) p.write] = in[c];
                in[c] = p.data[(size_t) ((p.write - preSamples + size) % size)] * inputGain;
                p.write = (p.write + 1) % size;
                for (int k = 0; k < 4; ++k)
                {
                    auto& d = diffusers[c][k];
                    const int len = (int) d.data.size(), delay = juce::jlimit (1, len - 1, (int) (apMs[c][k] * 0.001 * sr));
                    const float old = d.data[(size_t) ((d.write - delay + len) % len)];
                    const float v = in[c] + diffusion * old;
                    d.data[(size_t) d.write] = v;
                    d.write = (d.write + 1) % len;
                    in[c] = old - diffusion * v;
                }
            }
            phase += 0.55 / sr;
            if (phase >= 1) phase -= 1;
            const float wobble = (float) std::sin (juce::MathConstants<double>::twoPi * phase) * modDepth;
            float out[8], sum = 0;
            for (int i = 0; i < 8; ++i)
            {
                auto& l = lines[(size_t) i];
                const int size = (int) l.data.size();
                l.length += (l.target - l.length) * 0.0004f;   // cambia de tamaño sin chasquidos
                float pos = (float) l.write - juce::jlimit (16.0f, (float) size - 4, l.length + (i & 1 ? wobble : -wobble));
                if (pos < 0) pos += (float) size;
                const int a = (int) pos % size, b = (a + 1) % size;
                const float v = l.data[(size_t) a] + (pos - std::floor (pos)) * (l.data[(size_t) b] - l.data[(size_t) a]);
                l.low += dampCoef * (v - l.low);
                out[i] = l.low * l.gain;
                sum += out[i];
            }
            for (int i = 0; i < 8; ++i)
            {
                auto& l = lines[(size_t) i];
                l.data[(size_t) l.write] = out[i] - sum * 0.25f + in[i & 1];
                l.write = (l.write + 1) % (int) l.data.size();
            }
            float wet[2] = { out[0] - out[2] + out[4] - out[6] + out[1] * 0.5f,
                             out[1] - out[3] + out[5] - out[7] + out[0] * 0.5f };
            for (int c = 0; c < 2; ++c)
            {
                lowState[c] += lowCoef * (wet[c] - lowState[c]);
                highState[c] += highCoef * ((wet[c] - lowState[c]) - highState[c]);
                wet[c] = highState[c];
            }
            const float mid = (wet[0] + wet[1]) * 0.5f, side = (wet[0] - wet[1]) * 0.5f * set.width * 1.4f;
            left[n] = left[n] * dry + (mid + side) * set.mix * 1.6f;
            right[n] = right[n] * dry + (mid - side) * set.mix * 1.6f;
        }
    }
private:
    float coef (float hz) const { return 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jmin (hz, (float) sr * 0.45f) / (float) sr); }
    struct Buffer { std::vector<float> data; int write = 0; };
    struct Line : Buffer { float length = 1000, target = 1000, gain = 0, low = 0; };
    std::array<Line, 8> lines;
    Buffer diffusers[2][4], predelay[2];
    ReverbSettings set;
    double sr = 44100.0, phase = 0;
    float inputGain = .2f, diffusion = .6f, modDepth = 0, dampCoef = .7f, lowCoef = 0, highCoef = 1, lowState[2] {}, highState[2] {};
    int preSamples = 1;
    bool fresh = true;
};

// Limitador con anticipación: la salida nunca pasa de -1 dB y no distorsiona
class Limiter
{
public:
    static constexpr float ceiling = 0.891f;
    void prepare (double rate)
    {
        look = juce::jlimit (16, size, (int) (rate * 0.002));
        release = 1.0f - std::exp (-1.0f / (float) (rate * 0.12));
        reset();
    }
    void reset()
    {
        for (int i = 0; i < size; ++i) { need[i] = 1; hold[i] = 1; audio[0][i] = audio[1][i] = 0; }
        pos = 0; held = 1; lowest = 1;
    }
    void process (float* l, float* r, int num)
    {
        float least = 1;
        for (int n = 0; n < num; ++n)
        {
            const float peak = juce::jmax (std::abs (l[n]), std::abs (r[n]));
            need[pos] = peak > ceiling ? ceiling / peak : 1.0f;
            audio[0][pos] = l[n]; audio[1][pos] = r[n];
            float m = 1;
            for (int k = 0; k < look; ++k) m = juce::jmin (m, need[at (k)]);
            held = juce::jmin (m, held + release * (1.0f - held));
            hold[pos] = held;
            float g = 0;
            for (int k = 0; k < look; ++k) g += hold[at (k)];
            g /= (float) look;
            const int out = at (look - 1);
            l[n] = juce::jlimit (-ceiling, ceiling, audio[0][out] * g);
            r[n] = juce::jlimit (-ceiling, ceiling, audio[1][out] * g);
            least = juce::jmin (least, g);
            pos = (pos + 1) % size;
        }
        lowest = least;
    }
    float lowest = 1;   // ganancia mínima del último bloque
private:
    static constexpr int size = 512;
    int at (int back) const { return (pos - back + size) % size; }
    float need[size] {}, hold[size] {}, audio[2][size] {};
    int pos = 0, look = 88;
    float held = 1, release = .001f;
};
