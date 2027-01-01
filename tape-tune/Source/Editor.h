#pragma once
#include "Plugin.h"

class Look : public juce::LookAndFeel_V4
{
public:
    Look();
    juce::Font text (float size, bool strong = false) const { return juce::Font (strong ? semi : medium).withHeight (size); }
    juce::Font marker (float size) const { return juce::Font (mark).withHeight (size); }
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override { return f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName() ? medium : LookAndFeel_V4::getTypefaceForFont (f); }
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return text (18.0f); }
    juce::Font getPopupMenuFont() override { return text (18.0f); }
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
private:
    juce::Typeface::Ptr medium, semi, mark;
};

class TapeTuneEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TapeTuneEditor (TapeTuneProcessor&);
    ~TapeTuneEditor() override { setLookAndFeel (nullptr); }
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void drawGraph (juce::Graphics&);
    void drawKeyPanel (juce::Graphics&);
    void drawPiano (juce::Graphics&);
    int pianoKeyAt (juce::Point<int>) const;
    juce::Rectangle<float> pianoKey (int pc) const;
    void preset (float retune, float humanize, float amount);

    TapeTuneProcessor& proc;
    Look look;
    juce::Rectangle<int> graph, keyPanel, piano;
    juce::Slider dials[4];
    juce::ComboBox key, scale, range;
    juce::TextButton hard { "Hard tune" }, tight { "Tight" }, natural { "Natural" }, use { "Use this key" }, restart { "Start over" };
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> dialLinks;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> rangeLink;
    KeyFinder::Result found;
    float centre = 57;
    int tick = 0;
    juce::TooltipWindow tips { this, 500 };
};
