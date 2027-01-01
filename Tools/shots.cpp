#include "../Source/PluginEditor.h"
#include <iostream>
// Test tool: shots <song> <stem folder> <output folder>. Draws the interface and checks playback.
static void save (juce::AudioProcessorEditor& e, const juce::File& f)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat().writeImageToStream (e.createComponentSnapshot (e.getLocalBounds(), true, 1.5f), os);
}
int main (int, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (juce::String (argv[1]) == "host")      // shots host <plugin.vst3>
    {
        juce::VST3PluginFormat f; juce::OwnedArray<juce::PluginDescription> d; juce::String err;
        f.findAllTypesForFile (d, argv[2]);
        std::cout << "found " << d.size() << std::endl;
        for (int k = 0; k < 5; ++k)
        {
            auto p = f.createInstanceFromDescription (*d[0], 48000, 256, err);
            if (p == nullptr) { std::cout << err << std::endl; return 1; }
            p->prepareToPlay (48000, 256);
            juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer m;
            for (int i = 0; i < 256; ++i) { b.setSample (0, i, 0.25f); b.setSample (1, i, -0.5f); }
            p->processBlock (b, m);
            juce::MemoryBlock st; p->getStateInformation (st); p->setStateInformation (st.getData(), (int) st.getSize());
            std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditorIfNeeded());
            juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
            std::cout << p->getName() << " passthrough " << b.getSample (0, 200) << " " << b.getSample (1, 200) << " editor " << (ed != nullptr) << std::endl;
            ed = nullptr; p->releaseResources();
        }
        return 0;
    }
    if (juce::String (argv[1]) == "flow")      // shots flow <song>: the real button presses, start to finish
    {
        StemSplitterProcessor p, other;
        auto wait = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        auto report = [&] (const char* w) { std::cout << w << ": busy " << p.isBusy() << ", stems " << (p.getStems() ? p.getStems()->dir.getFileName() : "none") << ", error \"" << p.getError() << "\"" << std::endl; };
        p.setSong (juce::File (argv[2])); other.setSong (juce::File (argv[2]));
        std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
        p.startSplit(); other.startSplit();
        std::cout << "second copy: " << other.getError() << std::endl;
        while (p.isBusy() && ! p.getStage().startsWith ("Splitting, about")) wait (10);
        juce::File shot = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("busy.png"); shot.deleteFile();
        { juce::FileOutputStream os (shot); juce::PNGImageFormat().writeImageToStream (e->createComponentSnapshot (e->getLocalBounds()), os); }
        p.cancelSplit(); while (p.isBusy()) wait (20); report ("after cancel");
        for (int k = 0; k < 2; ++k) { p.startSplit(); while (p.isBusy()) wait (20); report ("after split"); }
        p.startSplit(); wait (300);   // then close everything while it is still working
        return 0;
    }
    juce::File song (argv[1]), stems (argv[2]), out (argv[3]);
    StemSplitterProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    save (*e, out.getChildFile ("empty.png"));
    p.setSong (song);
    save (*e, out.getChildFile ("ready.png"));

    auto load = [&] (StemSplitterProcessor& q)
    {
        juce::XmlElement x ("StemSplitter");
        x.setAttribute ("song", song.getFullPathName());
        x.setAttribute ("stems", stems.getFullPathName());
        for (int i = 0; i < kNumStems; ++i) { auto* c = x.createNewChildElement ("lane"); c->setAttribute ("gain", 1.0); c->setAttribute ("mute", i == 1); }
        juce::MemoryBlock mb;
        juce::AudioProcessor::copyXmlToBinary (x, mb);
        q.setStateInformation (mb.getData(), (int) mb.getSize());
    };
    load (p);
    p.position = 44100.0 * 9;
    save (*e, out.getChildFile ("stems.png"));
    p.solo[0] = true;
    e->setSize (760, 470);
    save (*e, out.getChildFile ("solo_small.png"));
    p.solo[0] = false;

    for (double rate : { 44100.0, 48000.0, 96000.0 })   // play everything and compare to the song
    {
        StemSplitterProcessor q;
        load (q);
        q.prepareToPlay (rate, 512);
        q.playing = true;
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (song));
        juce::AudioBuffer<float> ref (2, (int) r->lengthInSamples), b (2, 512);
        r->read (&ref, 0, ref.getNumSamples(), 0, true, true);
        auto src = resample (ref, r->sampleRate, 44100.0);
        juce::MidiBuffer midi;
        double err = 0, sig = 0, pos = 0;
        for (int k = 0; k < 600; ++k)
        {
            b.clear();
            q.processBlock (b, midi);
            for (int i = 0; i < 512; ++i, pos += 44100.0 / rate)
            {
                if (k < 20) continue;
                const int a = (int) pos; const float t = (float) (pos - a);
                const float want = src.getSample (0, a) * (1 - t) + src.getSample (0, a + 1) * t;
                err += std::pow (b.getSample (0, i) - want, 2.0); sig += want * want;
            }
        }
        std::cout << "playback at " << rate << ": " << 10 * std::log10 (sig / (err + 1e-20)) << " dB match" << std::endl;
    }
    return 0;
}
