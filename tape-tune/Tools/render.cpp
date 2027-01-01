// Test tool: render <in.f32> <out.f32> <trace.f32> <rate> <ch> <retune> <humanize> <amount> <formant> <mask> <lowest> <block>
#include "../Source/TuneEngine.h"
#include "../Source/KeyFinder.h"
#include <cstdio>
#include <cstdlib>
#include <chrono>
int main (int, char** a)
{
    const double sr = atof (a[4]); const int ch = atoi (a[5]), block = atoi (a[12]);
    TuneSettings s; s.retuneMs = (float) atof (a[6]); s.humanize = (float) atof (a[7]); s.amount = (float) atof (a[8]); s.formant = (float) atof (a[9]); s.noteMask = atoi (a[10]);
    std::vector<float> x; float v; FILE* f = fopen (a[1], "rb"); while (fread (&v, 4, 1, f) == 1) x.push_back (v); fclose (f);
    TuneEngine e; KeyFinder k; std::vector<float> tr;
    e.prepare (sr, atof (a[11]));
    e.onReading ([&] (const TuneEngine::Reading& r) { k.add (r.voiced, r.in, 1 / e.readingsPerSecond()); tr.push_back (r.voiced ? r.in : 0); tr.push_back (r.out); });
    const int n = (int) x.size() / ch; std::vector<float> b0 ((size_t) block), b1 ((size_t) block); float* p[2] = { b0.data(), b1.data() };
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; i += block)
    {
        const int m = std::min (block, n - i);
        for (int c = 0; c < ch; ++c) for (int j = 0; j < m; ++j) p[c][j] = x[(size_t) ((i + j) * ch + c)];
        e.process (p, ch, m, s);
        for (int c = 0; c < ch; ++c) for (int j = 0; j < m; ++j) x[(size_t) ((i + j) * ch + c)] = p[c][j];
    }
    const double took = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    f = fopen (a[2], "wb"); fwrite (x.data(), 4, x.size(), f); fclose (f);
    f = fopen (a[3], "wb"); fwrite (tr.data(), 4, tr.size(), f); fclose (f);
    auto r = k.find();
    printf ("%d %d %d %d %.2f %.4f %f\n", e.latency(), e.lateGrains, r.root, (int) r.minor, r.confidence, took / (n / sr), e.readingsPerSecond());
}
