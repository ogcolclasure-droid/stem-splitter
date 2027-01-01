#define ORT_API_MANUAL_INIT
#if defined (_WIN32) && defined (__MINGW32__)
 // MinGW lacks some of the annotations used by the ONNX Runtime header.
 #include <specstrings.h>
 #ifndef _Frees_ptr_opt_
  #define _Frees_ptr_opt_
 #endif
 #ifndef _Ret_maybenull_
  #define _Ret_maybenull_
 #endif
 #ifndef _Ret_notnull_
  #define _Ret_notnull_
 #endif
 #ifndef _Check_return_
  #define _Check_return_
 #endif
 #ifndef _Success_
  #define _Success_(x)
 #endif
 #ifndef _Outptr_result_buffer_maybenull_
  #define _Outptr_result_buffer_maybenull_(x)
 #endif
 #ifndef _In_reads_
  #define _In_reads_(x)
 #endif
 #ifndef _Inout_updates_all_
  #define _Inout_updates_all_(x)
 #endif
 #ifndef _Out_writes_bytes_all_
  #define _Out_writes_bytes_all_(x)
 #endif
 #ifndef _Out_writes_all_
  #define _Out_writes_all_(x)
 #endif
 #ifndef _Out_writes_
  #define _Out_writes_(x)
 #endif
#endif
#include "Separator.h"
#include <onnxruntime_cxx_api.h>
#include <map>

#if JUCE_WINDOWS
 #include <windows.h>
#else
 #include <dlfcn.h>
#endif

//==============================================================================
Stft::Stft (int fftSize, int hopSize)
    : n (fftSize), hop (hopSize), order (juce::roundToInt (std::log2 (fftSize))), fft (order),
      window ((size_t) fftSize), work ((size_t) fftSize * 2)
{
    for (int i = 0; i < n; ++i)
        window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n));
}

void Stft::forward (const float* in, int samples, float* re, float* im)
{
    const int pad = n / 2, T = frames (samples), F = bins();
    jassert (samples > pad);
    padded.resize ((size_t) (samples + n));
    for (int i = 0; i < pad; ++i)
    {
        padded[(size_t) i] = in[pad - i];
        padded[(size_t) (pad + samples + i)] = in[samples - 2 - i];
    }
    std::copy (in, in + samples, padded.begin() + pad);

    for (int t = 0; t < T; ++t)
    {
        const float* src = padded.data() + (size_t) t * (size_t) hop;
        for (int i = 0; i < n; ++i) work[(size_t) i] = src[i] * window[(size_t) i];
        std::fill (work.begin() + n, work.end(), 0.0f);
        fft.performRealOnlyForwardTransform (work.data(), true);
        for (int f = 0; f < F; ++f)
        {
            re[(size_t) f * (size_t) T + (size_t) t] = work[(size_t) f * 2];
            im[(size_t) f * (size_t) T + (size_t) t] = work[(size_t) f * 2 + 1];
        }
    }
}

void Stft::inverse (const float* re, const float* im, float* out, int samples)
{
    const int pad = n / 2, T = frames (samples), F = bins();
    const size_t total = (size_t) (samples + n);
    sum.assign (total, 0.0f);
    norm.assign (total, 0.0f);

    for (int t = 0; t < T; ++t)
    {
        for (int f = 0; f < F; ++f)
        {
            work[(size_t) f * 2]     = re[(size_t) f * (size_t) T + (size_t) t];
            work[(size_t) f * 2 + 1] = im[(size_t) f * (size_t) T + (size_t) t];
        }
        work[1] = 0.0f;
        work[(size_t) n + 1] = 0.0f;
        for (int f = F; f < n; ++f)   // mirror the negative frequencies
        {
            work[(size_t) f * 2]     =  work[(size_t) (n - f) * 2];
            work[(size_t) f * 2 + 1] = -work[(size_t) (n - f) * 2 + 1];
        }
        fft.performRealOnlyInverseTransform (work.data());
        const size_t at = (size_t) t * (size_t) hop;
        for (int i = 0; i < n; ++i)
        {
            sum[at + (size_t) i]  += work[(size_t) i] * window[(size_t) i];
            norm[at + (size_t) i] += window[(size_t) i] * window[(size_t) i];
        }
    }
    for (int i = 0; i < samples; ++i)
    {
        const float w = norm[(size_t) (i + pad)];
        out[i] = w > 1.0e-8f ? sum[(size_t) (i + pad)] / w : 0.0f;
    }
}

//==============================================================================
static double bessel0 (double x)
{
    double s = 1, t = 1;
    for (int k = 1; k < 40; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; }
    return s;
}

// Kaiser-windowed sinc; slow but clean, and only run once per song.
juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double from, double to)
{
    if (std::abs (from - to) < 0.5) return in;
    const double ratio = to / from, cutoff = 0.97 * juce::jmin (1.0, ratio);
    const int half = (int) std::ceil (48.0 / juce::jmin (1.0, ratio));
    const int phases = 1024, taps = half * 2, n = in.getNumSamples();
    const int outN = (int) std::ceil (n * ratio);

    std::vector<float> table ((size_t) ((phases + 1) * taps));
    const double beta = 10.0, i0 = bessel0 (beta);
    for (int p = 0; p <= phases; ++p)
    {
        double total = 0;
        float* row = table.data() + (size_t) (p * taps);
        for (int k = 0; k < taps; ++k)
        {
            const double x = (k - half + 1) - (double) p / phases, r = x / half;
            const double w = std::abs (r) < 1 ? bessel0 (beta * std::sqrt (1 - r * r)) / i0 : 0.0;
            const double a = juce::MathConstants<double>::pi * x * cutoff;
            const double v = cutoff * (std::abs (a) < 1e-9 ? 1.0 : std::sin (a) / a) * w;
            row[k] = (float) v; total += v;
        }
        for (int k = 0; k < taps; ++k) row[k] = (float) (row[k] / total);
    }

    juce::AudioBuffer<float> out (in.getNumChannels(), outN);
    for (int ch = 0; ch < in.getNumChannels(); ++ch)
    {
        const float* s = in.getReadPointer (ch);
        float* d = out.getWritePointer (ch);
        for (int i = 0; i < outN; ++i)
        {
            const double pos = i / ratio;
            const int base = (int) pos;
            const double ph = (pos - base) * phases;
            const int p = juce::jmin ((int) ph, phases - 1);
            const float a = (float) (ph - p);
            const float* r0 = table.data() + (size_t) (p * taps);
            const float* r1 = r0 + taps;
            float acc = 0;
            for (int k = 0; k < taps; ++k)
            {
                const int j = base + k - half + 1;
                if (j >= 0 && j < n) acc += s[j] * (r0[k] + a * (r1[k] - r0[k]));
            }
            d[i] = acc;
        }
    }
    return out;
}

//==============================================================================
namespace
{
    const OrtApi* loadRuntime (const juce::File& lib, juce::String& error)
    {
        static juce::CriticalSection lock;
        static const OrtApi* api = nullptr;
        const juce::ScopedLock sl (lock);
        if (api != nullptr) return api;
        using GetBase = const OrtApiBase* (ORT_API_CALL*)();
        GetBase getBase = nullptr;
       #if JUCE_WINDOWS
        // Load our own DirectML first so an older one elsewhere isn't picked up.
        auto dml = lib.getSiblingFile ("DirectML.dll");
        if (dml.existsAsFile())
            LoadLibraryExW (dml.getFullPathName().toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        auto h = LoadLibraryExW (lib.getFullPathName().toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (h == nullptr)
        {
            error = "Couldn't load " + lib.getFileName() + " (Windows error " + juce::String ((int) GetLastError())
                  + "). Keep the whole Stem Splitter.vst3 folder together, and install the Microsoft Visual C++ x64 runtime.";
            return nullptr;
        }
        getBase = reinterpret_cast<GetBase> (reinterpret_cast<void*> (GetProcAddress (h, "OrtGetApiBase")));
       #else
        auto* h = dlopen (lib.getFullPathName().toRawUTF8(), RTLD_NOW | RTLD_LOCAL);
        if (h == nullptr) { error = "Couldn't load the AI runtime: " + juce::String (dlerror()); return nullptr; }
        getBase = reinterpret_cast<GetBase> (dlsym (h, "OrtGetApiBase"));
       #endif
        if (getBase != nullptr) api = getBase()->GetApi (ORT_API_VERSION);
        if (api == nullptr) { error = "The AI runtime is the wrong version."; return nullptr; }
        Ort::InitApi (api);
        return api;
    }

    // Left running on purpose: the runtime must not be torn down while the host unloads plugins.
    Ort::Env& env() { static auto* e = new Ort::Env (ORT_LOGGING_LEVEL_ERROR, "StemSplitter"); return *e; }
}

struct Separator::Impl
{
    std::unique_ptr<Ort::Session> session;
    std::map<std::string, int> sourceIndex;
    int segment = 588800, nfft = 2048, hop = 512, numOut = 6;
};

Separator::Separator() : impl (std::make_unique<Impl>()) {}
Separator::~Separator() = default;

void Separator::registerFormats (juce::AudioFormatManager& m)
{
    m.registerBasicFormats();
}

juce::File Separator::stemFile (const juce::File& dir, int i)
{
    return dir.getChildFile (dir.getFileName() + " - " + kStems[i].label + ".wav");
}

juce::Result Separator::load (const juce::File& lib, const juce::File& model, bool gpu, bool simpleGraph)
{
    juce::String error;
    if (loadRuntime (lib, error) == nullptr) return juce::Result::fail (error);
    try
    {
        Ort::SessionOptions o;
        o.SetGraphOptimizationLevel (simpleGraph ? GraphOptimizationLevel::ORT_ENABLE_BASIC : GraphOptimizationLevel::ORT_ENABLE_ALL);
        o.SetExecutionMode (ExecutionMode::ORT_SEQUENTIAL);
        o.SetIntraOpNumThreads (juce::jmax (1, juce::SystemStats::getNumPhysicalCpus() - 1));
        if (gpu)
        {
            o.DisableMemPattern();
            if (simpleGraph) o.AppendExecutionProvider ("DML", { { "device_id", "0" } });   // the older way in, for older systems
            else o.AppendExecutionProvider ("DML", { { "performance_preference", "high_performance" },
                                                { "device_filter", "gpu" } });
        }
       #if JUCE_WINDOWS
        impl->session = std::make_unique<Ort::Session> (env(), model.getFullPathName().toWideCharPointer(), o);
       #else
        impl->session = std::make_unique<Ort::Session> (env(), model.getFullPathName().toRawUTF8(), o);
       #endif

        Ort::AllocatorWithDefaultOptions alloc;
        auto meta = impl->session->GetModelMetadata();
        auto get = [&] (const char* k) -> juce::String
        {
            auto v = meta.LookupCustomMetadataMapAllocated (k, alloc);
            return v ? juce::String::fromUTF8 (v.get()) : juce::String();
        };
        if (get ("model_family") != "roformer" || get ("stft_normalized") != "false")
            return juce::Result::fail ("That isn't a model this plugin can use.");
        impl->segment = get ("segment_samples").getIntValue();
        impl->nfft    = get ("stft_n_fft").getIntValue();
        impl->hop     = get ("stft_hop_length").getIntValue();
        impl->numOut  = get ("num_stems").getIntValue();
        if (impl->segment <= 0 || impl->hop <= 0 || ! juce::isPowerOfTwo (impl->nfft))
            return juce::Result::fail ("The model file is damaged.");
        impl->sourceIndex.clear();
        const auto sources = juce::JSON::parse (get ("sources"));
        if (auto* arr = sources.getArray())
            for (int i = 0; i < arr->size(); ++i)
                impl->sourceIndex[(*arr)[i].toString().toStdString()] = i;
        for (auto& s : kStems)
            if (juce::String (s.modelName) != "instrumental" && impl->sourceIndex.count (s.modelName) == 0)
                return juce::Result::fail (juce::String ("The model has no ") + s.label + " stem.");
    }
    catch (const std::exception& e)
    {
        impl->session.reset();
        return juce::Result::fail ((gpu ? "The graphics card couldn't start the model. Try another \"Run on\" setting.\n"
                                        : "Couldn't start the model.\n") + juce::String (e.what()).substring (0, 600));
    }
    return juce::Result::ok();
}

juce::Result Separator::run (const juce::File& lib, const juce::File& model, const juce::File& song, const juce::File& outDir,
                             double overlap, bool gpu, const ProgressFn& progress, const std::function<void (const juce::String&)>& log)
{
    struct Try { bool gpu, simple; const char* name; };
    std::vector<Try> tries;
    if (gpu) { tries.push_back ({ true, false, "graphics card" }); tries.push_back ({ true, true, "graphics card, simple mode" }); }
    tries.push_back ({ false, false, "processor" });

    auto result = juce::Result::ok();
    for (auto& t : tries)
    {
        const bool fallback = gpu && ! t.gpu;
        const auto tell = [&] (double f, const juce::String& s) { return progress (f, fallback ? s + " (on processor)" : s); };
        if (! tell (0.0, "Loading model")) return juce::Result::fail ("Cancelled");
        log (juce::String ("Trying ") + t.name);
        Separator s;
        result = s.load (lib, model, t.gpu, t.simple);
        const bool loaded = result.wasOk();
        if (loaded) { log ("Model started"); result = s.separate (song, outDir, overlap, tell); }
        log (result ? juce::String ("Finished") : result.getErrorMessage());
        if (result || result.getErrorMessage() == "Cancelled" || result.getErrorMessage().startsWith ("Couldn't read")) return result;
        if (loaded && t.gpu && ! t.simple) log ("Skipping to the next option");
    }
    return result;
}

juce::Result Separator::separate (const juce::File& song, const juce::File& outDir,
                                  double overlap, const ProgressFn& progress)
{
    const auto cancelled = juce::Result::fail ("Cancelled");
    if (impl->session == nullptr) return juce::Result::fail ("The model isn't loaded.");
    if (! progress (0.0, "Reading song")) return cancelled;

    juce::AudioBuffer<float> mix;
    {
        juce::AudioFormatManager fm;
        registerFormats (fm);
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (song));
        if (r == nullptr) return juce::Result::fail ("Couldn't read that file. Use WAV, AIFF, FLAC, OGG or MP3.");
        if (r->lengthInSamples < 2048) return juce::Result::fail ("That file is too short to split.");
        if (r->lengthInSamples / r->sampleRate > 30 * 60) return juce::Result::fail ("That file is over 30 minutes. Cut it down first.");
        juce::AudioBuffer<float> raw (2, (int) r->lengthInSamples);
        r->read (&raw, 0, raw.getNumSamples(), 0, true, true);   // mono is copied to both sides
        mix = resample (raw, r->sampleRate, kModelRate);
    }

    const int total = mix.getNumSamples(), L = impl->segment, outs = impl->numOut;
    std::vector<int> starts;
    const int step = juce::jmax (1, (int) (L * (1.0 - overlap)));
    for (int s = 0;; s += step)
    {
        if (s + L >= total) { starts.push_back (juce::jmax (0, total - L)); break; }
        starts.push_back (s);
    }

    if (! outDir.createDirectory()) return juce::Result::fail ("Couldn't create " + outDir.getFullPathName());
    std::unique_ptr<juce::AudioFormatWriter> writers[kNumStems];
    juce::WavAudioFormat wav;
    for (int i = 0; i < kNumStems; ++i)
    {
        auto f = stemFile (outDir, i);
        f.deleteFile();
        auto os = f.createOutputStream();
        if (os == nullptr) return juce::Result::fail ("Couldn't write " + f.getFullPathName());
        writers[i].reset (wav.createWriterFor (os.get(), kModelRate, 2, 32, {}, 0));
        if (writers[i] == nullptr) return juce::Result::fail ("Couldn't write " + f.getFullPathName());
        os.release();
    }

    Stft stft (impl->nfft, impl->hop);
    const int F = stft.bins(), T = stft.frames (L);
    const size_t plane = (size_t) F * (size_t) T;
    std::vector<float> re (plane * 2), im (plane * 2), tmp ((size_t) L), weight ((size_t) L), weightSum ((size_t) L, 0.0f);
    for (int i = 0; i < L; ++i)
        weight[(size_t) i] = (float) juce::jmin (i + 1, L - i) / (float) (L / 2);
    // Only one chunk's worth of audio is held per stem; finished audio goes straight to disk.
    juce::AudioBuffer<float> acc (outs * 2, L), block (2, L), inst (2, L);
    acc.clear();

    auto mem = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
    const std::array<int64_t, 4> shape { 1, 2, F, T };
    const char* inNames[]  = { "spec_real", "spec_imag" };
    const char* outNames[] = { "out_spec_real", "out_spec_imag" };
    const auto began = juce::Time::getMillisecondCounterHiRes();

    for (size_t c = 0; c < starts.size(); ++c)
    {
        juce::String stage = "Splitting";
        if (c > 0)
        {
            const double left = (juce::Time::getMillisecondCounterHiRes() - began) / 1000.0 / (double) c * (double) (starts.size() - c);
            stage << ", about " << (left < 90 ? juce::String (juce::jmax (1, juce::roundToInt (left))) + " sec"
                                              : juce::String (juce::roundToInt (left / 60)) + " min") << " left";
        }
        if (! progress ((double) c / (double) starts.size(), stage)) return cancelled;

        const int start = starts[c], avail = juce::jmin (L, total - start);
        for (int ch = 0; ch < 2; ++ch)
        {
            std::fill (tmp.begin(), tmp.end(), 0.0f);
            std::copy_n (mix.getReadPointer (ch, start), avail, tmp.begin());
            stft.forward (tmp.data(), L, re.data() + plane * (size_t) ch, im.data() + plane * (size_t) ch);
        }
        try
        {
            Ort::Value in[] = { Ort::Value::CreateTensor<float> (mem, re.data(), re.size(), shape.data(), shape.size()),
                                Ort::Value::CreateTensor<float> (mem, im.data(), im.size(), shape.data(), shape.size()) };
            auto out = impl->session->Run (Ort::RunOptions { nullptr }, inNames, in, 2, outNames, 2);
            if (out[0].GetTensorTypeAndShapeInfo().GetElementCount() != plane * 2 * (size_t) outs)
                return juce::Result::fail ("The model gave an unexpected result.");
            const float* r = out[0].GetTensorData<float>();
            const float* m = out[1].GetTensorData<float>();
            for (int k = 0; k < outs * 2; ++k)
            {
                stft.inverse (r + plane * (size_t) k, m + plane * (size_t) k, tmp.data(), L);
                float* a = acc.getWritePointer (k);
                for (int i = 0; i < avail; ++i)
                {
                    if (! std::isfinite (tmp[(size_t) i]))
                        return juce::Result::fail ("The graphics card gave broken audio. Try another \"Run on\" setting.");
                    a[i] += tmp[(size_t) i] * weight[(size_t) i];
                }
            }
        }
        catch (const std::exception& e)
        {
            return juce::Result::fail ("The split failed, most likely from running out of memory. Close other programs or try another \"Run on\" setting.\n"
                                       + juce::String (e.what()).substring (0, 200));
        }
        for (int i = 0; i < avail; ++i) weightSum[(size_t) i] += weight[(size_t) i];

        // Everything before the next chunk starts is finished.
        const int done = c + 1 < starts.size() ? starts[c + 1] - start : avail;
        for (int i = 0; i < kNumStems; ++i)
        {
            const bool isInst = juce::String (kStems[i].modelName) == "instrumental";
            const int src = impl->sourceIndex[isInst ? "vocals" : kStems[i].modelName];
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* a = acc.getReadPointer (src * 2 + ch);
                const float* x = mix.getReadPointer (ch, start);
                float* d = block.getWritePointer (ch);
                for (int s = 0; s < done; ++s)
                {
                    const float v = a[s] / weightSum[(size_t) s];
                    d[s] = isInst ? x[s] - v : v;
                }
            }
            if (! writers[i]->writeFromAudioSampleBuffer (block, 0, done))
                return juce::Result::fail ("Couldn't write the stems. The disk may be full.");
        }
        for (int k = 0; k < outs * 2; ++k)
        {
            float* a = acc.getWritePointer (k);
            std::copy (a + done, a + L, a);
            std::fill (a + (L - done), a + L, 0.0f);
        }
        std::copy (weightSum.begin() + done, weightSum.end(), weightSum.begin());
        std::fill (weightSum.end() - done, weightSum.end(), 0.0f);
    }
    for (auto& w : writers) w.reset();
    progress (1.0, "Done");
    return juce::Result::ok();
}
