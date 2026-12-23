#pragma once
#include "Model.h"

namespace analysis {

// Periodo (en muestras) cada "hop" muestras; 0 = sin tono
inline std::vector<float> periodTrack (const std::vector<float>& x, double sr, int hop)
{
    const int dec = juce::jmax (1, (int) (sr / 11000.0));
    std::vector<float> y (x.size() / (size_t) dec);
    for (size_t i = 0; i < y.size(); ++i)
    {
        float s = 0;
        for (int k = 0; k < dec; ++k) s += x[i * (size_t) dec + (size_t) k];
        y[i] = s / (float) dec;
    }
    const double dsr = sr / dec;
    const int minLag = juce::jmax (2, (int) (dsr / 900.0)), maxLag = (int) (dsr / 70.0), win = 384, n = (int) y.size();
    std::vector<float> out (x.size() / (size_t) hop + 1, 0.0f), d ((size_t) maxLag + 1, 1.0f);
    for (size_t f = 0; f < out.size(); ++f)
    {
        const int start = juce::jlimit (0, juce::jmax (0, n - win - maxLag - 1), (int) (f * (size_t) hop) / dec - win / 2);
        if (start + win + maxLag >= n) continue;
        float running = 0;
        for (int lag = 1; lag <= maxLag; ++lag)
        {
            float sum = 0;
            for (int i = 0; i < win; ++i) { const float v = y[(size_t) (start + i)] - y[(size_t) (start + i + lag)]; sum += v * v; }
            running += sum;
            d[(size_t) lag] = running > 1.0e-9f ? sum * (float) lag / running : 1.0f;
        }
        for (int lag = minLag; lag < maxLag; ++lag)
            if (d[(size_t) lag] < 0.2f)
            {
                while (lag + 1 < maxLag && d[(size_t) lag + 1] < d[(size_t) lag]) ++lag;
                const float a = d[(size_t) lag - 1], b = d[(size_t) lag], c = d[(size_t) lag + 1];
                const float den = a - 2 * b + c;
                const float shift = std::abs (den) > 1.0e-9f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / den) : 0.0f;
                out[f] = ((float) lag + shift) * (float) dec;
                break;
            }
    }
    return out;
}

// Coloca una marca en cada periodo de la voz, alineada por parecido de onda
inline void pitchMarks (Sample& s)
{
    s.marks.clear(); s.periods.clear();
    const int n = s.audio.getNumSamples(), hop = 256;
    std::vector<float> x ((size_t) n);
    for (int i = 0; i < n; ++i) x[(size_t) i] = 0.5f * (s.audio.getSample (0, i) + s.audio.getSample (s.audio.getNumChannels() - 1, i));
    const auto track = periodTrack (x, s.sr, hop);
    const float unvoiced = (float) (s.sr * 0.006);
    int pos = 0;
    bool wasVoiced = false;
    while (pos < n)
    {
        const float raw = track[juce::jmin (track.size() - 1, (size_t) (pos / hop))];
        const float p = raw > 0 ? raw : unvoiced;
        if (raw > 0 && ! wasVoiced)   // la primera marca va en el golpe de la onda: así se conserva el timbre
        {
            float best = -1; int at = pos;
            for (int i = pos; i < juce::jmin (n, pos + juce::roundToInt (p)); ++i)
            {
                float e = 0;
                for (int k = juce::jmax (0, i - 8); k < juce::jmin (n, i + 24); ++k) e += x[(size_t) k] * x[(size_t) k];
                if (e > best) { best = e; at = i; }
            }
            pos = at;
        }
        wasVoiced = raw > 0;
        s.marks.push_back (pos); s.periods.push_back (p);
        int next = pos + juce::jmax (16, juce::roundToInt (p));
        if (raw > 0)
        {
            const int reach = (int) (p * 0.15f), half = (int) (p * 0.5f);
            float best = -1.0e9f; int bestD = 0;
            for (int d = -reach; d <= reach; ++d)
            {
                float xy = 0, yy = 1.0e-9f;
                for (int k = -half; k < half; k += 2)
                {
                    const int i = pos + k, j = next + d + k;
                    if (i < 0 || j < 0 || i >= n || j >= n) continue;
                    xy += x[(size_t) i] * x[(size_t) j]; yy += x[(size_t) j] * x[(size_t) j];
                }
                const float score = xy / std::sqrt (yy);
                if (score > best) { best = score; bestD = d; }
            }
            next += bestD;
        }
        pos = juce::jmax (pos + 16, next);
    }
}

// Nota de un corte: la mediana de sus periodos con tono
inline float sliceMidi (const Sample& s, int start, int end)
{
    std::vector<float> v;
    const float unvoiced = (float) (s.sr * 0.006);
    for (size_t i = 0; i < s.marks.size(); ++i)
        if (s.marks[i] >= start && s.marks[i] < end && std::abs (s.periods[i] - unvoiced) > 0.01f) v.push_back (s.periods[i]);
    if (v.size() < 4) return 60.0f;
    std::nth_element (v.begin(), v.begin() + (long) (v.size() / 2), v.end());
    return 69.0f + 12.0f * std::log2 ((float) (s.sr / v[v.size() / 2]) / 440.0f);
}

// mode 0 = automático (sílabas y golpes), 1 = 8 iguales, 2 = 16 iguales
inline void slice (Sample& s, int mode)
{
    s.slices.clear();
    const int n = s.audio.getNumSamples(), hop = 512, minGap = (int) (s.sr * 0.15);
    std::vector<int> points;
    if (mode == 0)
    {
        std::vector<std::pair<float, int>> onsets;
        float previous = 0;
        const float peak = s.audio.getMagnitude (0, n);
        for (int p = 0; p + hop <= n; p += hop)
        {
            const float e = s.audio.getRMSLevel (0, p, juce::jmin (hop * 2, n - p));
            const float rise = e - previous;
            if (rise > peak * 0.04f && e > peak * 0.05f && e > previous * 1.35f) onsets.push_back ({ rise, p });
            previous = e;
        }
        std::sort (onsets.rbegin(), onsets.rend());
        for (auto& o : onsets)
        {
            if ((int) points.size() >= 16) break;
            if (std::all_of (points.begin(), points.end(), [&] (int q) { return std::abs (q - o.second) >= minGap; }))
                points.push_back (o.second);
        }
    }
    if (mode != 0 || points.size() < 4)
    {
        points.clear();
        const int parts = mode == 1 ? 8 : mode == 2 ? 16 : juce::jlimit (1, 8, n / juce::jmax (1, minGap));
        for (int i = 0; i < parts; ++i) points.push_back ((int) ((juce::int64) i * n / parts));
    }
    std::sort (points.begin(), points.end());
    for (size_t i = 0; i < points.size(); ++i)
    {
        Slice sl; sl.start = points[i]; sl.end = i + 1 < points.size() ? points[i + 1] : n;
        sl.midi = sliceMidi (s, sl.start, sl.end);
        s.slices.push_back (sl);
    }
}
}
