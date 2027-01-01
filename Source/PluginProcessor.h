#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Separator.h"
#include "ModelStore.h"

// A finished split, opened from disk.
struct StemSet
{
    static constexpr int kPeaks = 1200;
    juce::File dir;
    juce::int64 length = 0;
    std::unique_ptr<juce::MemoryMappedAudioFormatReader> readers[kNumStems];
    std::array<std::array<float, kPeaks>, kNumStems> peaks {};
    static std::shared_ptr<StemSet> open (const juce::File& dir);
};

class StemSplitterProcessor : public juce::AudioProcessor, private juce::Thread
{
public:
    enum RunOn { gpuHalf = 0, gpuFull = 1, cpu = 2 };

    StemSplitterProcessor();
    ~StemSplitterProcessor() override;

    //== called from the interface
    void setSong (const juce::File&);
    void startSplit();
    void cancelSplit();
    bool isBusy() const                      { return busy.load(); }
    juce::File getSong() const               { const juce::ScopedLock l (infoLock); return song; }
    juce::String getStage() const            { const juce::ScopedLock l (infoLock); return stage; }
    juce::String getError() const            { const juce::ScopedLock l (infoLock); return error; }
    double getProgress() const               { return progress.load(); }
    std::shared_ptr<StemSet> getStems() const { const juce::ScopedLock l (infoLock); return stems; }
    static const ModelFile& modelFor (int runOn) { return runOn == gpuHalf ? ModelStore::half : ModelStore::full; }

    std::atomic<bool> playing { false };
    std::atomic<double> position { 0.0 };    // in stem samples
    std::atomic<float> gain[kNumStems];
    std::atomic<bool> mute[kNumStems], solo[kNumStems];
    std::atomic<int> runOn;
    std::atomic<bool> best { true };

    static juce::File runtimeLibrary();

    //== AudioProcessor
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Stem Splitter"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    void run() override;
    juce::Result splitOutsideHost (const juce::File& model, const juce::File& song, const juce::File& dir, bool gpu, const ProgressFn&);
    juce::CriticalSection workerLock;
    std::unique_ptr<juce::ChildProcess> worker;
    void setStems (std::shared_ptr<StemSet>);
    void resetMix();

    juce::CriticalSection infoLock;
    juce::File song;
    juce::String stage, error;
    std::shared_ptr<StemSet> stems;          // what the interface sees
    juce::SpinLock audioLock;
    std::shared_ptr<StemSet> audioStems;     // what the audio thread plays
    std::atomic<bool> busy { false };
    std::atomic<double> progress { 0.0 };
    double hostRate = 44100.0;
    juce::AudioBuffer<float> temp;
    float smoothed[kNumStems] {};
    float fade = 0.0f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemSplitterProcessor)
};
