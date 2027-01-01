#pragma once
#include "PluginProcessor.h"

class Look : public juce::LookAndFeel_V4
{
public:
    Look();
    juce::Font text (float size, bool strong = false) const;
    juce::Font marker (float size) const;
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return text (16.0f); }
    juce::Font getPopupMenuFont() override { return text (17.0f); }
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
private:
    juce::Typeface::Ptr medium, semi, mark;
};

class Lane : public juce::Component
{
public:
    Lane (StemSplitterProcessor&, Look&, int index);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragging = false; }
    void mouseMove (const juce::MouseEvent&) override;
    void sync();
private:
    juce::Rectangle<int> tape() const, wave() const;
    StemSplitterProcessor& proc;
    Look& look;
    int index;
    bool dragging = false, audible = true;
    juce::TextButton solo { "S" }, mute { "M" };
    juce::Slider level { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
};

class StemSplitterEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget,
                           public juce::DragAndDropContainer, private juce::Timer
{
public:
    explicit StemSplitterEditor (StemSplitterProcessor&);
    ~StemSplitterEditor() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { hovering = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { hovering = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;
private:
    void timerCallback() override;
    void refresh();
    void browse();
    juce::Rectangle<int> body() const { return getLocalBounds().withTrimmedTop (64).withTrimmedBottom (52); }
    StemSplitterProcessor& proc;
    Look look;
    juce::OwnedArray<Lane> lanes;
    juce::TextButton split { "Split" }, open { "New song" }, play { "Play" }, folder { "Show files" };
    juce::ComboBox runOn, quality;
    std::unique_ptr<juce::FileChooser> chooser;
    bool hovering = false;
    int lastView = -1;
    juce::TooltipWindow tips { this, 500 };
};
