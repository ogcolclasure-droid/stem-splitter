#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "TuneEngine.h"
#include "KeyFinder.h"

inline constexpr const char* kNoteNames[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

class TapeTuneProcessor : public juce::AudioProcessor, private juce::AudioProcessorValueTreeState::Listener, private juce::AsyncUpdater
{
public:
    TapeTuneProcessor();
    ~TapeTuneProcessor() override;
    static int scaleMask (int key, int scale);
    int noteMask() const;
    void setKey (int key, int scale);        // also clears hand-picked notes
    void flipNote (int pc);

    juce::AudioProcessorValueTreeState params;
    KeyFinder keyFinder;

    struct Point { float in, out; };         // NaN when nobody is singing
    static constexpr int kHistory = 2048;
    std::array<std::atomic<float>, kHistory> histIn, histOut;
    std::atomic<int> histCount { 0 };
    double historyRate() const { return 100.0; }
    TuneEngine engine;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Tape Tune"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
private:
    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override;
    void setUp();
    double lowestNote() const;
    void run (juce::AudioBuffer<float>&, const TuneSettings&);
    double rate = 44100, since = 0;
    int usedRange = -1;
    bool prepared = false;
    std::atomic<float>*retune, *humanize, *amount, *formant, *key, *scale, *range, *flips[12];
};
