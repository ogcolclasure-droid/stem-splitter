#include "TuneEngine.h"
#include <algorithm>

static constexpr double kPi = 3.14159265358979323846;

TuneEngine::Biquad TuneEngine::lowpass (double sr, double f, double q)
{
    const double w = 2 * kPi * f / sr, c = std::cos (w), a = std::sin (w) / (2 * q), n = 1 + a;
    Biquad b; b.b0 = b.b2 = (1 - c) / 2 / n; b.b1 = (1 - c) / n; b.a1 = -2 * c / n; b.a2 = (1 - a) / n; return b;
}
TuneEngine::Biquad TuneEngine::highpass (double sr, double f, double q)
{
    const double w = 2 * kPi * f / sr, c = std::cos (w), a = std::sin (w) / (2 * q), n = 1 + a;
    Biquad b; b.b0 = b.b2 = (1 + c) / 2 / n; b.b1 = -(1 + c) / n; b.a1 = -2 * c / n; b.a2 = (1 - a) / n; return b;
}

void TuneEngine::prepare (double sr, double lowestHz)
{
    rate = sr; lowest = lowestHz;
    decim = std::max (1, (int) std::lround (sr / 12000.0));
    hop = std::max (decim, (int) std::lround (sr / 400.0));
    tauMax = (int) std::ceil (sr / decim / lowestHz);
    tauMin = std::max (4, (int) std::floor (sr / decim / 1500.0));
    delay = (int) std::ceil (2.5 * sr / lowestHz) + 16;
    for (auto& b : in)  b.assign (kSize, 0.0f);
    for (auto& b : out) b.assign (kSize, 0.0f);
    low.assign (kSize, 0.0f);
    slow.assign (kSize, 0.0f);
    nsdf.assign ((size_t) tauMax + 2, 0.0f);

    // Windowed sinc used to read between samples. Phase 0 returns the sample itself, untouched.
    table.assign ((kPhases + 1) * kTaps, 0.0f);
    for (int p = 0; p <= kPhases; ++p)
    {
        double sum = 0;
        for (int k = 0; k < kTaps; ++k)
        {
            const double x = (k - kTaps / 2 + 1) - (double) p / kPhases;
            const double s = std::abs (x) < 1e-9 ? 1.0 : std::sin (kPi * x) / (kPi * x);
            const double r = x / (kTaps / 2), w = std::abs (r) < 1 ? 0.42 + 0.5 * std::cos (kPi * r) + 0.08 * std::cos (2 * kPi * r) : 0;
            table[(size_t) (p * kTaps + k)] = (float) (s * w); sum += s * w;
        }
        for (int k = 0; k < kTaps; ++k) table[(size_t) (p * kTaps + k)] /= (float) sum;
    }
    reset();
}

void TuneEngine::reset()
{
    for (auto& b : in)  std::fill (b.begin(), b.end(), 0.0f);
    for (auto& b : out) std::fill (b.begin(), b.end(), 0.0f);
    std::fill (low.begin(), low.end(), 0.0f);
    std::fill (slow.begin(), slow.end(), 0.0f);
    lp[0] = lowpass (rate, 2400, 0.5412); lp[1] = lowpass (rate, 2400, 1.3066);
    hp = highpass (rate, lowest * 0.6, 0.7071);
    const double unit = std::floor (rate * 0.004);
    written = 8192; slowWritten = 8192;          // room to look back from the very first sample
    for (int i = 0; i < 3; ++i) mark (i) = { (double) written + (i - 2) * unit, unit, 1, false };
    lastMark = 2; grainMark = 1;
    synth = mark (1).pos; synthPrev = mark (0).pos;
    period = corr = held = 0; ratio = 1; target = -1; hang = 0; voiced = false; lateGrains = 0;
    shownVoiced = false;
}

float TuneEngine::read (const std::vector<float>& b, double pos) const
{
    const double fl = std::floor (pos);
    const auto i = (int64_t) fl;
    const double ph = (pos - fl) * kPhases;
    const int p = std::min ((int) ph, kPhases - 1);
    const float a = (float) (ph - p);
    const float* t = table.data() + p * kTaps;
    float s = 0;
    for (int k = 0; k < kTaps; ++k)
        s += b[(size_t) ((i + k - kTaps / 2 + 1) & kMask)] * (t[k] + a * (t[k + kTaps] - t[k]));
    return s;
}

// Normalised autocorrelation pitch detection: coarse on a slowed-down copy, then refined at full rate.
void TuneEngine::detect (const TuneSettings& s)
{
    const int W = tauMax;
    const int64_t e = slowWritten - 1;
    double energy = 0;
    for (int i = 0; i < W; ++i) { const float v = slow[(size_t) ((e - i) & kMask)]; energy += (double) v * v; }
    if (energy / W < 1.0e-6) { correct (false, 0, s); return; }

    float best = 0;
    for (int tau = tauMin - 1; tau <= tauMax + 1; ++tau)
    {
        float r = 0, m = 1.0e-9f;
        for (int i = 0; i < W; ++i)
        {
            const float a = slow[(size_t) ((e - i) & kMask)], b = slow[(size_t) ((e - i - tau) & kMask)];
            r += a * b; m += a * a + b * b;
        }
        nsdf[(size_t) tau] = 2 * r / m;
    }
    for (int tau = tauMin; tau <= tauMax; ++tau)
        if (nsdf[(size_t) tau] >= nsdf[(size_t) tau - 1] && nsdf[(size_t) tau] >= nsdf[(size_t) tau + 1]) best = std::max (best, nsdf[(size_t) tau]);
    if (best < (voiced ? 0.78f : 0.84f)) { correct (false, 0, s); return; }

    int pick = 0;
    for (int tau = tauMin; tau <= tauMax && pick == 0; ++tau)
        if (nsdf[(size_t) tau] >= 0.92f * best && nsdf[(size_t) tau] >= nsdf[(size_t) tau - 1] && nsdf[(size_t) tau] >= nsdf[(size_t) tau + 1]) pick = tau;
    if (pick == 0) { correct (false, 0, s); return; }

    if (voiced)   // don't leap an octave while the old pitch still fits
    {
        const double was = period / decim;
        if (std::abs (std::log2 (pick / was)) > 0.4 && was > tauMin && was < tauMax)
        {
            int near = 0; float top = 0;
            for (int tau = std::max (tauMin, (int) (was * 0.93)); tau <= std::min (tauMax, (int) std::ceil (was * 1.07)); ++tau)
                if (nsdf[(size_t) tau] > top && nsdf[(size_t) tau] >= nsdf[(size_t) tau - 1] && nsdf[(size_t) tau] >= nsdf[(size_t) tau + 1]) { top = nsdf[(size_t) tau]; near = tau; }
            if (near != 0 && top > 0.86f * best) pick = near;
        }
    }

    const int centre = pick * decim, span = decim + 1, full = std::min (W * decim, std::max (centre * 2, W * decim / 2));
    double v[64]; int top = 0;
    const int count = std::min (63, span * 2 + 1);
    for (int j = 0; j < count; ++j)
    {
        const int tau = centre - span + j;
        double r = 0, m = 1e-9;
        for (int i = 0; i < full; ++i)
        {
            const double a = low[(size_t) ((written - 1 - i) & kMask)], b = low[(size_t) ((written - 1 - i - tau) & kMask)];
            r += a * b; m += a * a + b * b;
        }
        v[j] = 2 * r / m;
        if (v[j] > v[top]) top = j;
    }
    double tau = centre - span + top;
    if (top > 0 && top < count - 1)
    {
        const double d = v[top - 1] - 2 * v[top] + v[top + 1];
        if (d < 0) tau += std::clamp (0.5 * (v[top - 1] - v[top + 1]) / d, -0.5, 0.5);
    }
    correct (true, tau, s);
}

void TuneEngine::correct (bool isVoiced, double newPeriod, const TuneSettings& s)
{
    Reading reading;
    if (! isVoiced)
    {
        if (voiced && hang++ < 2) return;      // ride over a single bad reading
        voiced = false; target = -1; held = 0; corr = 0; ratio = 1;
        shownVoiced = false;
        if (callback) callback (reading);
        return;
    }
    hang = 0;
    const bool onset = ! voiced;
    voiced = true;
    period = newPeriod;
    const double note = 69 + 12 * std::log2 (rate / period / 440.0), dt = 1000.0 * hop / rate;

    int nearest = -1; double distance = 99;
    for (int n = (int) std::floor (note) - 6; n <= (int) std::floor (note) + 7; ++n)
        if (n >= 0 && (s.noteMask >> (n % 12) & 1))
        {
            const double d = std::abs (n - note) - (n == target ? 0.18 : 0.0);    // stick to the current note at the edge
            if (d < distance) { distance = d; nearest = n; }
        }
    if (nearest != target) held = 0; else held += dt;
    target = nearest;
    const double want = target < 0 ? 0.0 : target - note;
    const double slowDown = s.humanize * 140.0 * std::clamp ((held - 120.0) / 250.0, 0.0, 1.0);
    const double tau = s.retuneMs + slowDown;
    if (onset) corr = s.retuneMs < 15 ? want : 0.5 * want;
    corr += (want - corr) * (tau < 0.5 ? 1.0 : 1.0 - std::exp (-dt / tau));
    ratio = std::exp2 (corr * s.amount / 12.0);

    reading = { (float) note, (float) (note + corr * s.amount), target, true };
    shownIn = reading.in; shownOut = reading.out; shownVoiced = true;
    if (callback) callback (reading);
}

// Places the next cycle marker, lining each cycle up with the one before.
bool TuneEngine::addMark()
{
    const Mark last = mark (lastMark);
    const double unit = std::floor (rate * 0.004);
    Mark next;
    if (! voiced)
    {
        next = { std::floor (last.pos) + unit, unit, 1, false };
        if (next.pos + kTaps > (double) written) return false;
    }
    else if (! last.voiced)     // start of a note: begin on the strongest point of a cycle
    {
        const int from = (int) (unit * 0.5), to = from + (int) period;
        if (last.pos + to + kTaps > (double) written) return false;
        int at = from; float top = -1;
        for (int i = from; i < to; ++i)
        {
            const float v = std::abs (low[(size_t) (((int64_t) last.pos + i) & kMask)]);
            if (v > top) { top = v; at = i; }
        }
        next = { std::floor (last.pos) + at, period, ratio, true };
    }
    else
    {
        const int reach = std::max (2, (int) (period * 0.1)), len = (int) period;
        if (last.pos + period + reach + kTaps > (double) written) return false;
        const auto base = (int64_t) std::floor (last.pos);
        const auto guess = (int64_t) std::llround (base + period);
        double top = -9, before = 0, after = 0, prev = 0; int at = 0; bool needAfter = false;
        const int stride = rate > 60000 ? 2 : 1;
        for (int d = -reach; d <= reach; ++d)
        {
            double r = 0, m = 1e-9;
            for (int i = -len / 8; i < len; i += stride)
            {
                const double a = low[(size_t) ((guess + d - i) & kMask)], b = low[(size_t) ((base - i) & kMask)];
                r += a * b; m += a * a + b * b;
            }
            const double c = 2 * r / m - 0.02 * std::abs (d) / reach;
            if (needAfter) { after = c; needAfter = false; }
            if (c > top) { top = c; at = d; before = prev; needAfter = true; }
            prev = c;
        }
        double pos = (double) (guess + at);
        const double curve = before - 2 * top + after;
        if (at > -reach && at < reach && curve < 0) pos += std::clamp (0.5 * (before - after) / curve, -0.5, 0.5);
        pos += last.pos - std::floor (last.pos);
        next = { pos, period, ratio, true };
    }
    mark (++lastMark) = next;
    return true;
}

bool TuneEngine::addGrain (const TuneSettings& s, int channels)
{
    while (grainMark + 1 <= lastMark && mark (grainMark + 1).pos <= synth + 1e-6) ++grainMark;
    if (grainMark + 1 > lastMark) return false;

    const double stretch = std::exp2 (s.formant / 12.0);
    int64_t k = grainMark;
    Mark m = mark (k);
    const double right0 = mark (k + 1).pos - m.pos;
    if (m.voiced && stretch > 1 && m.pos + right0 * stretch + kTaps > (double) written && mark (k - 1).voiced) { --k; m = mark (k); }
    double left = m.pos - mark (k - 1).pos;
    double right = mark (k + 1).pos - m.pos;
    const bool moving = m.voiced && (s.amount > 0.001f || stretch != 1.0);
    const double step = moving ? m.period / m.ratio : right;
    const double use = m.voiced ? stretch : 1.0;
    // Small corrections simply re-pitch each cycle, which keeps the waveform whole. Bigger ones
    // hold the tone of the voice in place instead, so it doesn't turn into a chipmunk.
    double glide = 1.0;
    if (moving)
    {
        const double semis = 12.0 * std::log2 (m.ratio), size = std::abs (semis);
        glide = std::exp2 (semis * std::clamp (1.0 - (size - 1.0) / 2.0, 0.0, 1.0) / 12.0);
        left /= glide; right /= glide;
    }
    const double gain = moving ? step / (0.5 * (left + right)) : 1.0;
    if (! m.voiced) left = std::min (left, synth - synthPrev);

    const auto from = (int64_t) std::ceil (synth - left), to = (int64_t) std::ceil (synth + right);
    if (from < written - delay) ++lateGrains;
    for (int64_t t = std::max (from, written - delay); t < to; ++t)
    {
        const double d = (double) t - synth;
        const float w = (float) (gain * (0.5 + 0.5 * std::cos (kPi * d / (d < 0 ? left : right))));
        for (int c = 0; c < channels; ++c)
            out[(size_t) c][(size_t) (t & kMask)] += w * read (in[(size_t) c], m.pos + d * use * glide);
    }

    synthPrev = synth;
    const Mark& next = mark (grainMark + 1);
    if (moving && next.voiced) synth += step;
    else if (moving)             // leaving a note: rejoin the original timing
    {
        int64_t j = grainMark + 1;
        if (mark (j).pos < synth + 0.4 * step && j + 1 <= lastMark) ++j;
        synth = mark (j).pos;
    }
    else synth = next.pos > synth + 1e-6 ? next.pos : synth + step;
    return true;
}

void TuneEngine::process (float* const* audio, int channels, int samples, const TuneSettings& s)
{
    channels = std::min (channels, 2);
    for (int n = 0; n < samples; ++n)
    {
        const auto w = (size_t) (written & kMask);
        float mid = 0;
        for (int c = 0; c < channels; ++c)
        {
            const float x = std::isfinite (audio[c][n]) ? audio[c][n] : 0.0f;
            in[(size_t) c][w] = x;
            mid += x;
        }
        mid /= (float) channels;
        const double f = lp[1].run (lp[0].run (hp.run (mid + 1.0e-18)));
        low[w] = (float) f;
        if (written % decim == 0) slow[(size_t) (slowWritten++ & kMask)] = (float) f;
        ++written;
        if (written % hop == 0) detect (s);
        while (addMark()) {}
        while (addGrain (s, channels)) {}
        const auto r = (size_t) ((written - 1 - delay) & kMask);
        for (int c = 0; c < channels; ++c) { audio[c][n] = out[(size_t) c][r]; out[(size_t) c][r] = 0.0f; }
    }
}
