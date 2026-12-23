#pragma once
#include "Engine.h"
#include "Analysis.h"
#include "Presets.h"

// Las bandas se buscan una sola vez: crear los nombres no se puede hacer en el hilo de audio
struct BandValues
{
    std::atomic<float>* v[numBands][4];
    explicit BandValues (const juce::AudioProcessorValueTreeState& p)
    {
        const char* what[] = { "on", "f", "g", "q" };
        for (int i = 0; i < numBands; ++i)
            for (int k = 0; k < 4; ++k) v[i][k] = p.getRawParameterValue (bandId (i, what[k]));
    }
    void fill (Settings& s) const
    {
        for (int i = 0; i < numBands; ++i)
            s.eq[i] = { v[i][0]->load() > 0.5f, v[i][1]->load(), v[i][2]->load(), v[i][3]->load() };
    }
};

class ShopProcessor : public juce::AudioProcessor
{
public:
    ShopProcessor();

    void prepareToPlay (double sr, int block) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Plug-shop Pro"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    // cola infinita: avisa a FL que no apague el plugin aunque no le entre audio
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    float value (const juce::String& id) const { return params.getRawParameterValue (id)->load(); }
    void set (const juce::String& id, float v);
    Settings settings() const;

    // audio
    bool load (const juce::File&);
    void commit (juce::AudioBuffer<float>&&, double rate);
    void setSample (std::shared_ptr<Sample>);
    std::shared_ptr<Sample> getSample();
    void reslice();
    int slicingUsed = 0;   // modo con el que se hicieron los cortes actuales
    void moveCut (int index, int position);
    void toggleTransfer();

    // reproducción
    void togglePlay();
    void applyReverbType (int);
    int reverbTypeUsed = 1;
    std::atomic<bool> sounding { false }, hostRunning { false }, held { false };
    std::atomic<float> hostTempo { 0.0f }, reduction { 1.0f };

    // secuencia
    Pattern getPattern();
    void editStep (int index, const Step&);
    void toggleLock (int index);
    void unlockAll();
    void generate (juce::int64 newSeed);
    void undo();
    bool canUndo() const { return ! history.empty(); }

    // presets
    juce::File presetFolder() const;
    juce::Array<juce::File> userPresets() const;
    void applyFactory (int);
    bool savePreset (const juce::String& name);
    bool loadPreset (const juce::File&);

    // exportar
    juce::File exportWav();
    juce::File exportMidi (bool melody);

    juce::AudioProcessorValueTreeState params;
    std::atomic<bool> recording { false }, playing { false };
    std::atomic<int> recorded { 0 }, step { -1 };
    std::atomic<int> padDown { -1 }, padUp { -1 };
    std::atomic<float> currentBpm { 95.0f }, level { 0.0f }, head { -1.0f };
    std::array<bool, numKnobs> knobLock {};
    juce::String presetName { U ("Reguetón limpio") };
    int editorStateVersion = 0;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void pushHistory();
    void rebuild();

    juce::SpinLock lock;
    std::shared_ptr<Sample> sample, playingSample;
    std::vector<std::shared_ptr<Sample>> keepAlive;   // el hilo de audio nunca borra memoria
    Pattern pattern, playingPattern;
    std::vector<Pattern> history;
    juce::int64 seed = 1;
    Engine engine;
    std::unique_ptr<BandValues> bands;
    juce::AudioBuffer<float> record;
    double rate = 44100.0, beat = 0;
    bool wasSounding = false;
};
