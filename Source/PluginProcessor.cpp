#include "PluginProcessor.h"
#include "PluginEditor.h"

// Two splits at once could run a computer out of memory, so only one runs across all copies.
static std::atomic<bool> anySplitRunning { false };

std::shared_ptr<StemSet> StemSet::open (const juce::File& dir)
{
    auto set = std::make_shared<StemSet>();
    set->dir = dir;
    juce::WavAudioFormat wav;
    for (int i = 0; i < kNumStems; ++i)
    {
        set->readers[i].reset (wav.createMemoryMappedReader (Separator::stemFile (dir, i)));
        auto* r = set->readers[i].get();
        if (r == nullptr || r->lengthInSamples < 1 || ! r->mapEntireFile()) return nullptr;
        set->length = i == 0 ? r->lengthInSamples : juce::jmin (set->length, r->lengthInSamples);
    }
    for (int i = 0; i < kNumStems; ++i)
        for (int p = 0; p < kPeaks; ++p)
        {
            const auto a = set->length * p / kPeaks, b = juce::jmax (a + 1, set->length * (p + 1) / kPeaks);
            juce::Range<float> range[2];
            set->readers[i]->readMaxLevels (a, b - a, range, 2);
            set->peaks[(size_t) i][(size_t) p] = juce::jmax (range[0].getEnd(), -range[0].getStart(), range[1].getEnd(), -range[1].getStart());
        }
    return set;
}

juce::File StemSplitterProcessor::runtimeLibrary()
{
    auto here = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
   #if JUCE_WINDOWS
    return here.getSiblingFile ("stemsplitter_onnxruntime.dll");
   #elif JUCE_MAC
    return here.getParentDirectory().getSiblingFile ("Frameworks").getChildFile ("libonnxruntime.dylib");
   #else
    return here.getSiblingFile ("libonnxruntime.so");
   #endif
}

StemSplitterProcessor::StemSplitterProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      Thread ("Stem Splitter")
{
   #if JUCE_WINDOWS
    runOn = gpuHalf;
   #else
    runOn = cpu;
   #endif
    resetMix();
}

StemSplitterProcessor::~StemSplitterProcessor()
{
    cancelSplit();
    stopThread (-1);
}

void StemSplitterProcessor::cancelSplit()
{
    signalThreadShouldExit();
    const juce::ScopedLock l (workerLock);
    if (worker != nullptr) worker->kill();
}

static juce::File logFile()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Stem Splitter").getChildFile ("log.txt");
}
static void writeLog (const juce::String& s)
{
    logFile().getParentDirectory().createDirectory();
    logFile().appendText (juce::Time::getCurrentTime().toString (true, true) + "  " + s + "\n");
}

static juce::File workerProgram()
{
   #if JUCE_WINDOWS
    return StemSplitterProcessor::runtimeLibrary().getSiblingFile ("StemWorker.exe");
   #else
    return StemSplitterProcessor::runtimeLibrary().getSiblingFile ("StemWorker");
   #endif
}

// The AI engine runs as its own program, so it can't clash with the host or take it down.
juce::Result StemSplitterProcessor::splitOutsideHost (const juce::File& model, const juce::File& file, const juce::File& dir, bool gpu, const ProgressFn& report)
{
    const double overlap = best.load() ? 0.5 : 0.25;
    const auto program = workerProgram();
    if (! program.existsAsFile())
        return Separator::run (runtimeLibrary(), model, file, dir, overlap, gpu, report, writeLog);

    for (bool useGpu = gpu;; useGpu = false)
    {
        juce::ChildProcess* p = nullptr;
        {
            const juce::ScopedLock l (workerLock);
            if (threadShouldExit()) return juce::Result::fail ("Cancelled");
            worker = std::make_unique<juce::ChildProcess>();
            p = worker.get();
            if (! p->start ({ program.getFullPathName(), runtimeLibrary().getFullPathName(), model.getFullPathName(), file.getFullPathName(),
                              dir.getFullPathName(), juce::String (overlap), useGpu ? "gpu" : "cpu" }, juce::ChildProcess::wantStdOut))
            {
                worker.reset();
                writeLog ("StemWorker couldn't start");
                return juce::Result::fail ("Couldn't start StemWorker. Your antivirus may have blocked or removed it.");
            }
        }
        juce::MemoryOutputStream line;
        juce::String answer;
        char c = 0;
        while (p->readProcessOutput (&c, 1) == 1)
        {
            if (c == '\r') continue;
            if (c != '\n') { line.writeByte (c); continue; }
            const auto s = line.toUTF8();
            line.reset();
            if (s.startsWith ("P ")) report (s.substring (2).getDoubleValue(), s.fromFirstOccurrenceOf ("|", false, false));
            else if (s.startsWith ("L ")) writeLog (s.substring (2));
            else if (s.startsWith ("R ")) answer = s.substring (2).replace ("\\n", "\n");
        }
        p->waitForProcessToFinish (5000);
        const auto code = (int) p->getExitCode();
        { const juce::ScopedLock l (workerLock); worker.reset(); }
        if (threadShouldExit()) return juce::Result::fail ("Cancelled");
        if (answer == "ok") return juce::Result::ok();
        if (answer.isNotEmpty()) return juce::Result::fail (answer);
        writeLog ("StemWorker stopped without an answer, code " + juce::String::toHexString (code));
        if (! useGpu) return juce::Result::fail ("The splitter stopped unexpectedly (code " + juce::String::toHexString (code) + "). Details are in " + logFile().getFullPathName());
    }
}

void StemSplitterProcessor::resetMix()
{
    for (int i = 0; i < kNumStems; ++i)
    {
        gain[i] = 1.0f;
        solo[i] = false;
        mute[i] = i == 1;   // the instrumental would double up with the separate instruments
    }
}

void StemSplitterProcessor::setSong (const juce::File& f)
{
    if (isBusy()) return;
    playing = false;
    setStems (nullptr);
    const juce::ScopedLock l (infoLock);
    song = f;
    error.clear();
}

void StemSplitterProcessor::startSplit()
{
    if (isBusy() || ! getSong().existsAsFile()) return;
    if (anySplitRunning.exchange (true))
    {
        const juce::ScopedLock l (infoLock);
        error = "Another Stem Splitter is already working. Wait for it to finish.";
        return;
    }
    stopThread (-1);
    playing = false;
    {
        const juce::ScopedLock l (infoLock);
        error.clear();
        stage = "Starting";
    }
    progress = 0.0;
    busy = true;
    if (! startThread()) { busy = false; anySplitRunning = false; }
}

void StemSplitterProcessor::run()
{
    const auto file = getSong();
    const auto report = [this] (double p, const juce::String& s)
    {
        progress = p;
        { const juce::ScopedLock l (infoLock); stage = s; }
        return ! threadShouldExit();
    };
    const int where = runOn.load();
    const auto& model = modelFor (where);
    auto result = juce::Result::ok();
    juce::File dir;

    if (! ModelStore::isInstalled (model)) result = ModelStore::install (model, report);
    if (result)
    {
        {
            auto name = juce::File::createLegalFileName (file.getFileNameWithoutExtension()).trim().substring (0, 80).trim();
            if (name.isEmpty()) name = "Song";
            dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Stem Splitter")
                      .getChildFile (name).getNonexistentSibling (true);
            logFile().deleteFile();
            writeLog ("Stem Splitter 1.1, " + juce::SystemStats::getOperatingSystemName() + ", " + juce::SystemStats::getCpuModel()
                      + ", " + juce::String (juce::SystemStats::getMemorySizeInMegabytes()) + " MB memory, model " + model.name);
            result = splitOutsideHost (ModelStore::fileFor (model), file, dir, where != cpu, report);
            if (! result) dir.deleteRecursively();   // a folder this run created
        }
    }
    std::shared_ptr<StemSet> set;
    if (result)
    {
        report (1.0, "Opening stems");
        set = StemSet::open (dir);
        if (set == nullptr) result = juce::Result::fail ("The stems were saved but couldn't be opened from " + dir.getFullPathName());
    }
    if (set != nullptr) { resetMix(); setStems (set); }
    {
        const juce::ScopedLock l (infoLock);
        error = result || result.getErrorMessage() == "Cancelled" ? juce::String() : result.getErrorMessage();
    }
    busy = false;
    anySplitRunning = false;
}

void StemSplitterProcessor::setStems (std::shared_ptr<StemSet> s)
{
    position = 0.0;
    std::shared_ptr<StemSet> old = s;
    { const juce::SpinLock::ScopedLockType l (audioLock); std::swap (audioStems, old); }
    const juce::ScopedLock l (infoLock);
    stems = std::move (s);
}   // the old set is closed here, never on the audio thread

//==============================================================================
void StemSplitterProcessor::prepareToPlay (double rate, int block)
{
    hostRate = rate;
    temp.setSize (2, (int) std::ceil (block * kModelRate / juce::jmin (rate, kModelRate)) + 16);
    std::fill (std::begin (smoothed), std::end (smoothed), 0.0f);
    fade = 0.0f;
}

bool StemSplitterProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void StemSplitterProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals nd;
    const bool want = playing.load();
    if (! want && fade <= 0.0f) return;
    const juce::SpinLock::ScopedTryLockType l (audioLock);
    if (! l.isLocked() || audioStems == nullptr) return;

    const double ratio = kModelRate / hostRate;
    bool anySolo = false;
    for (auto& s : solo) anySolo = anySolo || s.load();
    double startPos = position.load();
    const double original = startPos;
    const float fadeStep = (float) (1.0 / (0.008 * hostRate)), smooth = (float) (1.0 - std::exp (-1.0 / (0.01 * hostRate)));
    const int chunk = juce::jmax (1, (int) ((temp.getNumSamples() - 8) / ratio));
    float* out[2] = { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    for (int at = 0; at < buffer.getNumSamples(); at += chunk)
    {
        const int n = juce::jmin (chunk, buffer.getNumSamples() - at);
        const auto first = (juce::int64) startPos - 1;
        const double frac = startPos - (double) (juce::int64) startPos;
        const int need = juce::jmin (temp.getNumSamples(), (int) std::ceil (n * ratio + frac) + 4);
        float endFade = fade;
        for (int s = 0; s < kNumStems; ++s)
        {
            const bool on = anySolo ? solo[s].load() : ! mute[s].load();
            const float target = on ? gain[s].load() : 0.0f;
            float g = smoothed[s], f = fade;
            if (target == 0.0f && g < 1.0e-5f) { smoothed[s] = 0.0f; continue; }
            audioStems->readers[s]->read (&temp, 0, need, first, true, true);
            const float* x[2] = { temp.getReadPointer (0), temp.getReadPointer (1) };
            for (int i = 0; i < n; ++i)
            {
                g += smooth * (target - g);
                f = juce::jlimit (0.0f, 1.0f, f + (want ? fadeStep : -fadeStep));
                const double p = frac + i * ratio;
                const int k = (int) p;
                const float t = (float) (p - k);
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float* y = x[ch] + k;     // y[1] is the current sample
                    const float c1 = 0.5f * (y[2] - y[0]);
                    const float c2 = y[0] - 2.5f * y[1] + 2.0f * y[2] - 0.5f * y[3];
                    const float c3 = 0.5f * (y[3] - y[0]) + 1.5f * (y[1] - y[2]);
                    out[ch][at + i] += g * f * (((c3 * t + c2) * t + c1) * t + y[1]);
                }
            }
            smoothed[s] = g;
        }
        for (int i = 0; i < n; ++i) endFade = juce::jlimit (0.0f, 1.0f, endFade + (want ? fadeStep : -fadeStep));
        fade = endFade;
        startPos += n * ratio;
    }
    if (startPos >= (double) audioStems->length) { playing = false; fade = 0.0f; startPos = 0.0; }
    double expected = original;
    position.compare_exchange_strong (expected, startPos);   // keep a seek made while this block ran
}

//==============================================================================
void StemSplitterProcessor::getStateInformation (juce::MemoryBlock& mb)
{
    juce::XmlElement x ("StemSplitter");
    x.setAttribute ("song", getSong().getFullPathName());
    if (auto s = getStems()) x.setAttribute ("stems", s->dir.getFullPathName());
    x.setAttribute ("runOn", runOn.load());
    x.setAttribute ("best", best.load());
    for (int i = 0; i < kNumStems; ++i)
    {
        auto* e = x.createNewChildElement ("lane");
        e->setAttribute ("gain", gain[i].load());
        e->setAttribute ("mute", mute[i].load());
        e->setAttribute ("solo", solo[i].load());
    }
    copyXmlToBinary (x, mb);
}

void StemSplitterProcessor::setStateInformation (const void* d, int n)
{
    auto x = getXmlFromBinary (d, n);
    if (x == nullptr || ! x->hasTagName ("StemSplitter") || isBusy()) return;
    playing = false;
   #if JUCE_WINDOWS
    runOn = juce::jlimit (0, 2, x->getIntAttribute ("runOn", gpuHalf));
   #else
    runOn = cpu;
   #endif
    best = x->getBoolAttribute ("best", true);
    const auto songPath = x->getStringAttribute ("song"), stemPath = x->getStringAttribute ("stems");
    {
        const juce::ScopedLock l (infoLock);
        song = juce::File::isAbsolutePath (songPath) ? juce::File (songPath) : juce::File();
        error.clear();
    }
    auto set = juce::File::isAbsolutePath (stemPath) ? StemSet::open (juce::File (stemPath)) : nullptr;
    if (set == nullptr && stemPath.isNotEmpty())
    {
        const juce::ScopedLock l (infoLock);
        error = "The stems for this project were moved or deleted. Split the song again.";
    }
    setStems (set);
    for (int i = 0; i < juce::jmin (kNumStems, x->getNumChildElements()); ++i)
    {
        auto* e = x->getChildElement (i);
        gain[i] = juce::jlimit (0.0f, 2.0f, (float) e->getDoubleAttribute ("gain", 1.0));
        mute[i] = e->getBoolAttribute ("mute");
        solo[i] = e->getBoolAttribute ("solo");
    }
}

juce::AudioProcessorEditor* StemSplitterProcessor::createEditor() { return new StemSplitterEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StemSplitterProcessor(); }
