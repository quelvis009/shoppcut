#pragma once
#include "Reverb.h"

struct KnobDef { const char* id; const char* name; float lo, hi, step, def; };
enum KnobIndex { kPitch, kFormant, kTune, kGate, kAttack, kStutter, kReverse, kDrive,
                 kCutoff, kWidth, kSwing, kRevMix, kRevSize, kDlyMix, kDlyFb, kGain,
                 kDecay, kPre, kRevWidth, kDamp, kRevLow, kRevHigh, kLowCut, numKnobs };
inline bool isMainKnob (int i) { return i <= kGain || i == kLowCut; }   // las demás están en la pestaña Reverb
static const KnobDef knobDefs[numKnobs] = {
    { "pitch", "Tono", -12, 12, 1, 0 },     { "formant", "Formant", -12, 12, 0.1f, 0 },
    { "tune", "Afinar", 0, 1, 0.01f, 1 },   { "gate", "Largo", 0.1f, 1, 0.01f, 1 },
    { "attack", "Suavizar", 0, 1, 0.01f, 0 }, { "stutter", "Stutter", 0, 1, 0.01f, 0.05f },
    { "reverse", "Reversa", 0, 1, 0.01f, 0 }, { "drive", "Saturar", 0, 1, 0.01f, 0 },
    { "cutoff", "Corta agudos", 0, 1, 0.01f, 1 }, { "width", "Estéreo", 0, 1, 0.01f, 0.6f },
    { "swing", "Swing", 0, 1, 0.01f, 0 },   { "revmix", "Reverb", 0, 1, 0.01f, 0.15f },
    { "revsize", "Tamaño", 0, 1, 0.01f, 0.4f }, { "dlymix", "Delay", 0, 1, 0.01f, 0.2f },
    { "dlyfb", "Ecos", 0, 1, 0.01f, 0.3f }, { "gain", "Volumen", 0, 1, 0.01f, 0.7f },
    { "revdecay", "Decay (s)", 0.2f, 20, 0.01f, 1.4f }, { "revpre", "Tiempo (ms)", 0, 250, 1, 15 },
    { "revwidth", "Amplitud", 0, 1, 0.01f, 0.8f },   { "revdamp", "Apagado", 0, 1, 0.01f, 0.4f },
    { "revlow", "Graves sala", 20, 1000, 1, 120 },  { "revhigh", "Agudos sala", 1000, 18000, 1, 12000 },
    { "lowcut", "Corta graves", 0, 1, 0.01f, 0 } };

struct BandDef { const char* name; float freq, q; bool on; };
static const BandDef bandDefs[numBands] = {
    { "Corte grave", 80, 0.71f, true }, { "Graves", 160, 0.71f, true }, { "Medio grave", 400, 1.0f, true },
    { "Medios", 1500, 1.0f, true }, { "Presencia", 4000, 1.0f, true }, { "Aire", 10000, 0.71f, true } };
inline juce::String bandId (int i, const char* what) { return "eq" + juce::String (i) + what; }

struct Preset
{
    const char* name; int style;
    float pitch, formant, tune, gate, attack, stutter, reverse, drive, cutoff, width, swing, revMix, revSize, dlyMix, dlyFb;
    int dlyTime; bool tape;
    float hp, g1, g2, g3, g4, g5;    // corte grave (Hz) y ganancias del EQ (dB)
};
static const Preset factoryPresets[] = {
 // nombre               est pit for tun  gat  att  stu  rev  drv  cut  wid  swg  rmx  rsz  dmx  dfb  dt tape  hp   g1 g2 g3 g4 g5
 { "Reguetón limpio",     0,  0,  0,  1,   1,   0,  .05f, 0,   0,   1,  .6f,  0,  .15f, .4f, .2f, .3f, 2, false, 100, 0,-1, 0, 1, 2 },
 { "Trap oscuro",         1,  0, -3,  1,  .9f,  0,  .35f,.15f,.2f, .85f, .7f,  0,  .25f, .6f, .25f,.4f, 2, false,  80, 2, 0,-2, 0, 1 },
 { "Afro brisa",          2,  0,  1,  1,  .9f, .05f,.05f,.05f, 0,   1,  .7f, .35f,.2f,  .5f, .2f, .3f, 2, false, 110, 0, 0, 1, 1, 3 },
 { "House vocal",         3,  0,  0,  1,  .7f,  0,  .1f,  0,  .15f,.95f,.65f, .1f, .2f, .45f,.3f, .45f,2, false, 180, 0,-1, 0, 2, 3 },
 { "Future brillante",    4, 12,  4,  1,  .9f,  0,  .25f, .1f,  0,   1,   1,   0,  .4f,  .75f,.3f, .45f,1, false, 200, 0, 0, 0, 2, 4 },
 { "Lo-fi casete",        5,  0, -2, .8f,  1,  .2f,  0,  .1f, .35f,.55f, .5f, .5f, .35f, .6f, .25f,.35f,2, true,  160, 0, 2, 0,-3,-8 },
 { "Pop radio",           6,  0,  0,  1,   1,  .05f,.05f, 0,   .1f,  1,  .6f,  0,  .25f, .5f, .15f,.25f,2, false, 120, 0,-2, 0, 2, 3 },
 { "Dembow directo",      7,  0,  0,  1,  .6f,  0,  .1f,  0,  .25f, 1,  .5f,  0,  .08f, .3f, .1f, .2f, 1, false, 110, 1, 0, 0, 2, 2 },
 { "Drill frío",          8,  0, -5,  1,  .8f,  0,  .2f, .2f,  .1f, .9f, .7f, .15f,.3f,  .7f, .25f,.4f, 2, false,  90, 0, 0,-2, 1, 1 },
 { "Jersey saltarín",     9,  0,  3,  1,  .5f,  0,  .3f, .05f, .1f,  1,  .7f,  0,  .15f, .4f, .2f, .3f, 0, false, 150, 0, 0, 0, 2, 3 },
 { "Phonk sucio",        10, -5, -4,  1,  .9f,  0,  .2f, .1f,  .7f, .75f,.5f,  0,  .2f,  .5f, .2f, .35f,1, true,   60, 4, 0,-1, 1,-2 },
 { "Amapiano suave",     11,  0,  0,  1,  .9f, .15f,.05f, 0,    0,   1,  .8f, .4f, .3f,  .6f, .25f,.4f, 2, false, 130, 0, 0, 0, 1, 2 },
 { "Ardilla",             0,  0,  7,  1,   1,   0,  .1f,  0,    0,   1,  .7f,  0,  .2f,  .5f, .2f, .3f, 1, false, 140, 0, 0, 0, 1, 2 },
 { "Gigante",             1,  0, -8,  1,   1,   0,  .05f, 0,   .25f, .9f, .6f,  0,  .3f,  .7f, .2f, .35f,3, false,  60, 3, 1, 0,-1, 0 },
 { "Robot en la nota",    6,  0,  0,  1,  .8f,  0,  .15f, 0,   .3f,  1,  .5f,  0,  .1f,  .3f, .15f,.3f, 0, false, 150, 0, 0, 2, 3, 1 },
 { "Coro fantasma",       4, 12,  5,  1,   1,  .6f,  0,  .5f,   0,  .8f,  1,   0,  .7f,  .95f,.35f,.6f, 3, false, 250, 0, 0, 0, 0, 3 },
 { "Teléfono",            0,  0,  0,  1,   1,   0,  .1f,  0,   .5f, .7f, .1f,  0,  .05f, .2f, .15f,.3f, 1, false, 500, -12,0, 6, 0,-12 },
 { "Nube ambiental",      5,  0,  2,  1,   1,  .5f,  0,  .2f,   0,  .8f,  1,   0,  .65f, .9f, .4f, .6f, 2, false, 180, 0,-2, 0, 0, 3 },
 { "Stutter total",       1,  0,  0,  1,  .9f,  0,  .85f,.25f, .2f,  1,  .8f,  0,  .15f, .4f, .25f,.4f, 0, false, 120, 0, 0, 0, 2, 2 },
 { "Original sin efectos",6,  0,  0,  0,   1,   0,   0,   0,    0,   1,  .625f,0,   0,   .4f,  0,  .3f, 2, false,  20, 0, 0, 0, 0, 0 } };
constexpr int numFactory = (int) (sizeof (factoryPresets) / sizeof (Preset));
