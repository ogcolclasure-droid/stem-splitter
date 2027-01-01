// Test tool: check <voice.wav> <output folder> | check host <plugin.vst3>
#include "../Source/Editor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto wait = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    if (juce::String (argv[1]) == "host")
    {
        juce::VST3PluginFormat f; juce::OwnedArray<juce::PluginDescription> d; juce::String err;
        f.findAllTypesForFile (d, argv[2]);
        std::cout << "found " << d.size() << std::endl;
        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            auto p = f.createInstanceFromDescription (*d[0], sr, 256, err);
            if (p == nullptr) { std::cout << err << std::endl; return 1; }
            p->prepareToPlay (sr, 256);
            std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditorIfNeeded());
            juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer m; double ph = 0, peak = 0;
            for (int k = 0; k < 400; ++k)
            {
                for (int i = 0; i < 256; ++i) { ph += 225.0 / sr; const float v = (float) (0.3 * std::sin (6.28318530718 * ph)); b.setSample (0, i, v); b.setSample (1, i, v); }
                p->processBlock (b, m); peak = juce::jmax (peak, (double) b.getMagnitude (0, 256));
                if (k == 200) { for (auto* x : p->getParameters()) if (x->getName (20) == "Voice") x->setValueNotifyingHost (1.0f); wait (60); }
            }
            juce::MemoryBlock st; p->getStateInformation (st); p->setStateInformation (st.getData(), (int) st.getSize()); wait (60);
            std::cout << sr << " peak " << peak << " latency " << p->getLatencySamples() << " editor " << (ed != nullptr) << std::endl;
            ed = nullptr; p->releaseResources();
        }
        return 0;
    }
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (argv[1])));
    juce::AudioBuffer<float> a (2, (int) r->lengthInSamples); r->read (&a, 0, a.getNumSamples(), 0, true, true);
    TapeTuneProcessor p; p.prepareToPlay (r->sampleRate, 512);
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto shot = [&] (const char* n) { for (int i = 0; i < 12; ++i) wait (40); juce::File f = juce::File (argv[2]).getChildFile (n); f.deleteFile(); juce::FileOutputStream os (f); juce::PNGImageFormat().writeImageToStream (e->createComponentSnapshot (e->getLocalBounds(), true, 1.4f), os); };
    shot ("tune_empty.png");
    juce::MidiBuffer m;
    for (int i = 0; i + 512 <= a.getNumSamples(); i += 512)
    {
        float* c[2] { a.getWritePointer (0, i), a.getWritePointer (1, i) }; juce::AudioBuffer<float> b (c, 2, 512); p.processBlock (b, m);
        if (i / 512 % 20 == 0) wait (8);
    }
    const auto k = p.keyFinder.find(); std::cout << "key " << kNoteNames[juce::jmax (0, k.root)] << (k.minor ? " minor " : " major ") << k.confidence << std::endl;
    p.setKey (k.root, k.minor ? 2 : 1);
    shot ("tune_singing.png");
    e->setSize (800, 520); shot ("tune_small.png");
    return 0;
}
