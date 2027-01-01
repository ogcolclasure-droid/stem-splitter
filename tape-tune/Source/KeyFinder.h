#pragma once
#include <array>
#include <atomic>
#include <cmath>

// Works out the key from the notes being sung, by how long each one is held.
class KeyFinder
{
public:
    struct Result { int root = -1; bool minor = false; float confidence = 0; int nextRoot = -1; bool nextMinor = false; };

    void reset() { for (auto& c : chroma) c = 0.0f; seconds = 0.0f; lastNote = -100; steady = 0; }

    // Call on the audio thread, once per pitch reading.
    void add (bool voiced, float note, double dt)
    {
        if (wantReset.exchange (false)) reset();
        if (! voiced) { steady = 0; lastNote = -100; return; }
        steady = std::abs (note - lastNote) < 0.35f ? steady + dt : 0;
        lastNote += (note - lastNote) * (std::abs (note - lastNote) < 0.35f ? 0.1f : 1.0f);
        if (steady < 0.06) return;                 // skip slides between notes
        const float keep = (float) std::exp (-dt / 60.0);
        for (auto& c : chroma) c = c.load() * keep;
        const float pc = note - 12 * std::floor (note / 12);
        const int a = (int) pc; const float f = pc - (float) a;
        chroma[(size_t) (a % 12)] = chroma[(size_t) (a % 12)].load() + (float) dt * (1 - f);
        chroma[(size_t) ((a + 1) % 12)] = chroma[(size_t) ((a + 1) % 12)].load() + (float) dt * f;
        seconds = std::min (120.0f, seconds.load() + (float) dt);
    }

    float heard() const { return seconds.load(); }
    float level (int pc) const { return chroma[(size_t) pc].load(); }
    void askReset() { wantReset = true; }

    Result find() const
    {
        // Key profiles from Albrecht and Shanahan (2013).
        static constexpr float maj[12] { .238f,.006f,.111f,.006f,.137f,.094f,.016f,.214f,.009f,.080f,.008f,.081f };
        static constexpr float min[12] { .220f,.006f,.104f,.123f,.019f,.103f,.012f,.214f,.062f,.022f,.061f,.052f };
        Result r;
        float total = 0; std::array<float, 12> c {};
        for (size_t i = 0; i < 12; ++i) total += c[i] = chroma[i].load();
        if (total < 2.5f) return r;
        float best = -2, second = -2;
        for (int k = 0; k < 24; ++k)
        {
            const float* p = k < 12 ? maj : min;
            float sxy = 0, sxx = 0, syy = 0;
            for (int i = 0; i < 12; ++i)
            {
                const float x = c[(size_t) ((i + k) % 12)] / total - 1.0f / 12, y = p[i] - 1.0f / 12;
                sxy += x * y; sxx += x * x; syy += y * y;
            }
            const float v = sxy / std::sqrt (sxx * syy + 1e-12f);
            if (v > best) { second = best; r.nextRoot = r.root; r.nextMinor = r.minor; best = v; r.root = k % 12; r.minor = k >= 12; }
            else if (v > second) { second = v; r.nextRoot = k % 12; r.nextMinor = k >= 12; }
        }
        const float lead = std::min (1.0f, (best - second) / 0.15f), time = std::min (1.0f, seconds.load() / 12.0f);
        r.confidence = std::max (0.0f, best) * time * (0.5f + 0.5f * lead);
        return r;
    }
private:
    std::array<std::atomic<float>, 12> chroma {};
    std::atomic<float> seconds { 0 };
    std::atomic<bool> wantReset { false };
    float lastNote = -100; double steady = 0;
};
