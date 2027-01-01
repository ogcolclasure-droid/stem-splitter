#pragma once
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

struct TuneSettings
{
    float retuneMs = 20;      // 0 is instant
    float humanize = 0.2f;    // 0..1, eases off on held notes
    float amount = 1;         // 0..1
    float formant = 0;        // semitones
    int noteMask = 0xfff;     // bit 0 is C
};

// Real-time pitch correction for one voice.
// Finds each cycle of the voice, then lays the cycles back down at the corrected spacing,
// so the tone of the voice stays put while the pitch moves.
class TuneEngine
{
public:
    void prepare (double sampleRate, double lowestHz);
    void reset();
    int latency() const noexcept { return delay; }
    void process (float* const* audio, int channels, int samples, const TuneSettings&);

    // Latest reading, for the display and the key detector. MIDI note numbers.
    struct Reading { float in = 0, out = 0; int target = -1; bool voiced = false; };
    std::atomic<float> shownIn { 0 }, shownOut { 0 };
    std::atomic<bool> shownVoiced { false };
    template <typename Fn> void onReading (Fn f) { callback = f; }
    double readingsPerSecond() const noexcept { return rate / hop; }
    int lateGrains = 0;

private:
    static constexpr int kSize = 1 << 16, kMask = kSize - 1, kMarks = 512, kTaps = 8, kPhases = 512;
    struct Mark { double pos = 0; double period = 0; double ratio = 1; bool voiced = false; };
    struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
                    double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
    static Biquad lowpass (double sr, double f, double q);
    static Biquad highpass (double sr, double f, double q);
    void detect (const TuneSettings&);
    void correct (bool isVoiced, double newPeriod, const TuneSettings&);
    bool addMark();
    bool addGrain (const TuneSettings&, int channels);
    float read (const std::vector<float>&, double pos) const;
    Mark& mark (int64_t i) { return marks[(size_t) (i & (kMarks - 1))]; }

    double rate = 44100, lowest = 80;
    int hop = 128, decim = 4, delay = 0, tauMin = 10, tauMax = 150;
    std::array<std::vector<float>, 2> in, out;
    std::vector<float> low, slow, nsdf, table;
    std::array<Biquad, 2> lp; Biquad hp;
    std::array<Mark, kMarks> marks;
    int64_t written = 0, slowWritten = 0, lastMark = 0, grainMark = 0;
    double synth = 0, synthPrev = 0;
    double period = 0, corr = 0, held = 0, ratio = 1;
    int target = -1, hang = 0;
    bool voiced = false;
    std::function<void (const Reading&)> callback;
};
