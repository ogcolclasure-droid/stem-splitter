#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <functional>
#include <memory>

// The order the lanes appear in. "Instrumental" is the song minus the vocals.
struct StemInfo { const char* modelName; const char* label; };
inline constexpr int kNumStems = 7;
inline constexpr StemInfo kStems[kNumStems] = {
    { "vocals", "Vocals" }, { "instrumental", "Instrumental" }, { "drums", "Drums" },
    { "bass", "Bass" }, { "guitar", "Guitar" }, { "piano", "Piano" }, { "other", "Other" } };
inline constexpr double kModelRate = 44100.0;

// Return false to cancel. Fraction is 0..1.
using ProgressFn = std::function<bool (double fraction, const juce::String& stage)>;

// Centred Hann STFT with reflect padding, matching torch.stft / torch.istft.
class Stft
{
public:
    Stft (int fftSize, int hopSize);
    int bins() const noexcept                       { return n / 2 + 1; }
    int frames (int samples) const noexcept         { return samples / hop + 1; }
    // re / im are [bins][frames], stored row by row.
    void forward (const float* in, int samples, float* re, float* im);
    void inverse (const float* re, const float* im, float* out, int samples);
private:
    int n, hop, order;
    juce::dsp::FFT fft;
    std::vector<float> window, work, padded, sum, norm;
};

juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>&, double fromRate, double toRate);

class Separator
{
public:
    Separator();
    ~Separator();

    juce::Result load (const juce::File& runtimeLibrary, const juce::File& model, bool useGpu, bool simpleGraph = false);

    // Writes one 32-bit float WAV per stem into outDir.
    juce::Result separate (const juce::File& song, const juce::File& outDir,
                           double overlap, const ProgressFn&);

    // Loads and splits. If the graphics card fails at any point, carries on with the processor.
    static juce::Result run (const juce::File& runtimeLibrary, const juce::File& model, const juce::File& song,
                             const juce::File& outDir, double overlap, bool useGpu, const ProgressFn&,
                             const std::function<void (const juce::String&)>& log);

    static juce::File stemFile (const juce::File& outDir, int stemIndex);
    static void registerFormats (juce::AudioFormatManager&);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
