#include "Plugin.h"
#include "Editor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    const auto pct = AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + "%"; });
    NormalisableRange<float> ms (0, 250, 1); ms.setSkewForCentre (40);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "retune", 1 }, "Retune speed", ms, 20.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return v < 0.5f ? String ("Instant") : String (roundToInt (v)) + " ms"; })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "humanize", 1 }, "Humanize", NormalisableRange<float> (0, 100, 1), 20.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "amount", 1 }, "Amount", NormalisableRange<float> (0, 100, 1), 100.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "formant", 1 }, "Throat", NormalisableRange<float> (-4, 4, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return std::abs (v) < 0.05f ? String ("Natural") : String (std::abs (v), 1) + (v < 0 ? " deeper" : " lighter"); })));
    StringArray notes (kNoteNames, 12);
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key", notes, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "scale", 1 }, "Scale", StringArray { "All notes", "Major", "Minor" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "range", 1 }, "Voice", StringArray { "Deep voice", "Most voices", "High voice" }, 1));
    for (int i = 0; i < 12; ++i)
        l.add (std::make_unique<AudioParameterBool> (ParameterID { "flip" + String (i), 1 }, "Change " + notes[i], false));
    return l;
}

TapeTuneProcessor::TapeTuneProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "TapeTune", layout())
{
    retune = params.getRawParameterValue ("retune");     humanize = params.getRawParameterValue ("humanize");
    amount = params.getRawParameterValue ("amount");     formant = params.getRawParameterValue ("formant");
    key = params.getRawParameterValue ("key");           scale = params.getRawParameterValue ("scale");
    range = params.getRawParameterValue ("range");
    for (int i = 0; i < 12; ++i) flips[i] = params.getRawParameterValue ("flip" + juce::String (i));
    for (auto& h : histIn) h = NAN;
    for (auto& h : histOut) h = NAN;
    params.addParameterListener ("range", this);
    engine.onReading ([this] (const TuneEngine::Reading& r)
    {
        const double dt = 1.0 / engine.readingsPerSecond();
        keyFinder.add (r.voiced, r.in, dt);
        since += dt;
        if (since < 1.0 / historyRate()) return;
        since -= 1.0 / historyRate();
        const int i = histCount.load();
        histIn[(size_t) (i % kHistory)] = r.voiced ? r.in : NAN;
        histOut[(size_t) (i % kHistory)] = r.voiced ? r.out : NAN;
        histCount = i + 1;
    });
}
TapeTuneProcessor::~TapeTuneProcessor() { params.removeParameterListener ("range", this); cancelPendingUpdate(); }

int TapeTuneProcessor::scaleMask (int k, int s)
{
    static constexpr int steps[2][7] { { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 } };
    if (s == 0) return 0xfff;
    int m = 0;
    for (int d : steps[s - 1]) m |= 1 << ((k + d) % 12);
    return m;
}
int TapeTuneProcessor::noteMask() const
{
    int m = scaleMask ((int) key->load(), (int) scale->load());
    for (int i = 0; i < 12; ++i) if (flips[i]->load() > 0.5f) m ^= 1 << i;
    return m;
}
static void setParam (juce::AudioProcessorValueTreeState& p, const juce::String& id, float v)
{
    auto* x = p.getParameter (id);
    const float n = x->convertTo0to1 (v);
    if (std::abs (x->getValue() - n) < 1e-6f) return;
    x->beginChangeGesture(); x->setValueNotifyingHost (n); x->endChangeGesture();
}
void TapeTuneProcessor::setKey (int k, int s)
{
    for (int i = 0; i < 12; ++i) setParam (params, "flip" + juce::String (i), 0);
    setParam (params, "key", (float) k);
    setParam (params, "scale", (float) s);
}
void TapeTuneProcessor::flipNote (int i) { setParam (params, "flip" + juce::String (i), flips[i]->load() > 0.5f ? 0.0f : 1.0f); }

double TapeTuneProcessor::lowestNote() const { const int r = (int) range->load(); return r == 0 ? 62.0 : r == 1 ? 80.0 : 150.0; }

void TapeTuneProcessor::setUp()
{
    usedRange = (int) range->load();
    engine.prepare (rate, lowestNote());
    setLatencySamples (engine.latency());
}
void TapeTuneProcessor::prepareToPlay (double r, int) { rate = r; prepared = true; setUp(); }
void TapeTuneProcessor::handleAsyncUpdate()
{
    if (! prepared || usedRange == (int) range->load()) return;
    suspendProcessing (true);      // waits for the current block to finish
    { const juce::ScopedLock l (getCallbackLock()); setUp(); }
    suspendProcessing (false);
}
bool TapeTuneProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto o = l.getMainOutputChannelSet();
    return o == l.getMainInputChannelSet() && (o == juce::AudioChannelSet::mono() || o == juce::AudioChannelSet::stereo());
}
void TapeTuneProcessor::run (juce::AudioBuffer<float>& b, const TuneSettings& s)
{
    juce::ScopedNoDenormals nd;
    const juce::ScopedLock l (getCallbackLock());
    if (b.getNumChannels() > 0) engine.process (b.getArrayOfWritePointers(), juce::jmin (2, b.getNumChannels()), b.getNumSamples(), s);
}
void TapeTuneProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)
{
    TuneSettings s;
    s.retuneMs = retune->load(); s.humanize = humanize->load() / 100; s.amount = amount->load() / 100; s.formant = formant->load(); s.noteMask = noteMask();
    if (std::abs (s.formant) < 0.05f) s.formant = 0;
    run (b, s);
}
void TapeTuneProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer&)
{
    TuneSettings s; s.amount = 0;     // keeps the same delay, so the track stays in time
    run (b, s);
}
void TapeTuneProcessor::getStateInformation (juce::MemoryBlock& m)
{
    if (auto x = params.copyState().createXml()) copyXmlToBinary (*x, m);
}
void TapeTuneProcessor::setStateInformation (const void* d, int n)
{
    if (auto x = getXmlFromBinary (d, n)) if (x->hasTagName (params.state.getType())) params.replaceState (juce::ValueTree::fromXml (*x));
    triggerAsyncUpdate();
}
juce::AudioProcessorEditor* TapeTuneProcessor::createEditor() { return new TapeTuneEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TapeTuneProcessor(); }
