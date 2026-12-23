#pragma once
#include <JuceHeader.h>

// Texto con acentos
inline juce::String U (const char* s) { return juce::String::fromUTF8 (s); }

struct Slice { int start = 0, end = 0; float midi = 60.0f; };
struct Sample
{
    juce::AudioBuffer<float> audio;
    std::vector<Slice> slices;
    std::vector<int> marks;        // marcas de periodo (para formant y tono)
    std::vector<float> periods;    // periodo en cada marca
    double sr = 44100.0;
};

struct Step
{
    int slice = -1, degree = 0, length = 1;
    bool reverse = false, stutter = false, locked = false;
    float rr = 2.0f, rs = 2.0f;    // dado de reversa / stutter de este paso
};
using Pattern = std::array<Step, 32>;   // 2 compases en semicorcheas

constexpr int numBands = 6;
struct Band { bool on = true; float freq = 1000, gain = 0, q = 0.71f; };

struct Settings
{
    float pitch = 0, formant = 0, tune = 1, gate = 1, attack = 0, stutter = 0, reverse = 0, drive = 0,
          cutoff = 1, width = .6f, swing = 0, gain = .7f, revMix = .15f, revSize = .4f, dlyMix = .2f, dlyFb = .3f;
    int key = 0, scale = 1, dlyTime = 2;
    bool tape = false;
    int revType = 1;
    float lowCut = 0;
    float decay = 1.4f, preDelay = 15, revWidth = .8f, damp = .4f, revLow = 120, revHigh = 12000;
    Band eq[numBands];
    bool stepReverse (const Step& s) const { return s.reverse || (! s.locked && s.rr < reverse); }
    bool stepStutter (const Step& s) const { return s.stutter || (! s.locked && s.rs < stutter); }
};

namespace music {
inline const std::vector<int>& scaleNotes (int s)
{
    static const std::vector<int> t[] = { {0,2,4,5,7,9,11}, {0,2,3,5,7,8,10}, {0,2,3,5,7,8,11},
        {0,2,4,7,9}, {0,3,5,7,10}, {0,2,3,5,7,9,10}, {0,1,3,5,7,8,10} };
    return t[juce::jlimit (0, 6, s)];
}
inline bool inScale (int n, int key, int scale)
{
    for (int s : scaleNotes (scale)) if (((n - key) % 12 + 12) % 12 == s) return true;
    return false;
}
inline int snap (float midi, int key, int scale)
{
    int best = juce::roundToInt (midi); float dist = 99.0f;
    for (int n = (int) midi - 7; n <= (int) midi + 7; ++n)
        if (inScale (n, key, scale) && std::abs ((float) n - midi) < dist) { dist = std::abs ((float) n - midi); best = n; }
    return best;
}
inline int moveDegrees (int note, int steps, int key, int scale)
{
    for (int i = 0; i < std::abs (steps); ++i)
        do { note += steps > 0 ? 1 : -1; } while (! inScale (note, key, scale));
    return note;
}
}

// MIDI: cada bloque de 16 notas es un tono distinto, así el piano roll reproduce la secuencia
namespace midimap {
constexpr int base = 24;
constexpr int degrees[] = { 0, -1, 1, 2, 4, 7 };
inline int noteFor (int slice, int degree)
{
    int v = 0;
    for (int i = 0; i < 6; ++i) if (degrees[i] == degree) v = i;
    return base + v * 16 + (slice % 16);
}
inline bool decode (int note, int& slice, int& degree)
{
    const int n = note - base;
    if (n < 0 || n >= 6 * 16) return false;
    slice = n % 16; degree = degrees[n / 16];
    return true;
}
}

inline const juce::StringArray& styleNames()
{
    static const juce::StringArray s { U ("Reguetón"), "Trap", "Afrobeat", "House", "Future bass", "Lo-fi", "Pop",
                                       "Dembow", "Drill", "Jersey club", "Phonk", "Amapiano" };
    return s;
}

// Nuevo patrón. Los pasos con candado se conservan tal cual.
inline Pattern makePattern (juce::int64 seed, int style, int numSlices, const Pattern& old)
{
    static const int accents[] = { 0x9249, 0x4489, 0x2529, 0x5555, 0x0949, 0x1111, 0x1155, 0x1919, 0x4941, 0x5521, 0x4545, 0x2949 };
    static const float fill[]  = { .15f, .30f, .20f, .10f, .25f, .05f, .15f, .10f, .25f, .20f, .12f, .22f };
    const int st = juce::jlimit (0, 11, style);
    Pattern p;
    juce::Random r (seed);
    const int n = juce::jmax (1, numSlices);
    const int a = r.nextInt (n), b = r.nextInt (n), c = r.nextInt (n), d = r.nextInt (n);
    for (int i = 0; i < 32; ++i)
    {
        const bool accent = (accents[st] >> (i % 16)) & 1;
        const bool play = r.nextFloat() <= (accent ? .85f : fill[st]);
        const int picks[] = { a, a, b, c, d };
        const int degs[] = { 0, 0, 0, 2, 4, -1, 1, 7 };
        Step s;
        s.slice = picks[r.nextInt (5)];
        s.degree = degs[r.nextInt (8)];
        s.length = (st == 5 || st == 6) ? 4 : 1 + r.nextInt (3);
        s.rr = r.nextFloat(); s.rs = r.nextFloat();
        if (! play) s.slice = -1;
        if (i == 0 && s.slice < 0) { s.slice = a; s.length = 2; }
        if (numSlices < 1) s.slice = -1;
        p[(size_t) i] = old[(size_t) i].locked ? old[(size_t) i] : s;
    }
    return p;
}
