#include "PluginEditor.h"
#include <BinaryData.h>

namespace
{
    const juce::Colour desk { 0xff22262b }, well { 0xff191c20 }, strip { 0xff2c3137 }, edge { 0xff3d444c },
                       tapeCol { 0xffe9e0c6 }, ink { 0xff24221d }, paper { 0xfff1ece0 }, dim { 0xffa3abb3 },
                       hot { 0xffff6b4a };
    const juce::Colour stemCol[kNumStems] { juce::Colour (0xffff6b4a), juce::Colour (0xffd9d2bd), juce::Colour (0xfff2b632), juce::Colour (0xff6c9bf5),
                                            juce::Colour (0xff57bd90), juce::Colour (0xffc793e3), juce::Colour (0xff93a6b4) };
    juce::String clock (double seconds)
    {
        const int s = (int) seconds;
        return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
    }
    bool canRead (const juce::String& path)
    {
        return juce::File (path).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
    }
}

//==============================================================================
Look::Look()
{
    using namespace BinaryData;
    medium = juce::Typeface::createSystemTypefaceFor (BarlowCondensed_500Medium_ttf, BarlowCondensed_500Medium_ttfSize);
    semi   = juce::Typeface::createSystemTypefaceFor (BarlowCondensed_600SemiBold_ttf, BarlowCondensed_600SemiBold_ttfSize);
    mark   = juce::Typeface::createSystemTypefaceFor (PermanentMarker_400Regular_ttf, PermanentMarker_400Regular_ttfSize);
    setColour (juce::PopupMenu::backgroundColourId, strip);
    setColour (juce::PopupMenu::textColourId, paper);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, edge);
    setColour (juce::PopupMenu::highlightedTextColourId, paper);
    setColour (juce::ComboBox::textColourId, paper);
    setColour (juce::ComboBox::arrowColourId, dim);
    setColour (juce::TooltipWindow::backgroundColourId, well);
    setColour (juce::TooltipWindow::textColourId, paper);
}
juce::Font Look::text (float s, bool strong) const { return juce::Font (strong ? semi : medium).withHeight (s); }
juce::Font Look::marker (float s) const            { return juce::Font (mark).withHeight (s); }
juce::Typeface::Ptr Look::getTypefaceForFont (const juce::Font& f)
{
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName()) return medium;
    return LookAndFeel_V4::getTypefaceForFont (f);
}

void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool primary = b.getComponentID() == "primary", on = b.getToggleState();
    auto c = primary ? hot : on ? b.findColour (juce::TextButton::buttonOnColourId) : strip.brighter (0.06f);
    if (! b.isEnabled()) c = strip;
    else if (down) c = c.darker (0.15f);
    else if (over) c = c.brighter (0.12f);
    g.setColour (c);
    g.fillRoundedRectangle (r, 3.0f);
    if (b.hasKeyboardFocus (true)) { g.setColour (paper); g.drawRoundedRectangle (r, 3.0f, 1.5f); }
}
void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool filled = b.getComponentID() == "primary" || b.getToggleState();
    g.setColour (! b.isEnabled() ? dim.withAlpha (0.5f) : filled ? ink : paper);
    g.setFont (text (b.getHeight() > 28 ? 18.0f : 16.0f, true));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}
void Look::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& c)
{
    g.setColour (c.isEnabled() ? strip.brighter (0.06f) : strip);
    g.fillRoundedRectangle (0.5f, 0.5f, (float) w - 1, (float) h - 1, 3.0f);
    juce::Path p;
    const float x = (float) w - 15, y = (float) h * 0.5f;
    p.addTriangle (x - 4, y - 2, x + 4, y - 2, x, y + 3);
    g.setColour (dim);
    g.fillPath (p);
}
void Look::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider& s)
{
    const float cy = (float) y + (float) h * 0.5f;
    g.setColour (well);
    g.fillRoundedRectangle ((float) x, cy - 2, (float) w, 4, 2);
    g.setColour (s.findColour (juce::Slider::trackColourId));
    g.fillRoundedRectangle ((float) x, cy - 2, pos - (float) x, 4, 2);
    g.setColour (paper);
    g.fillRoundedRectangle (pos - 3, cy - 8, 6, 16, 1.5f);
}

//==============================================================================
Lane::Lane (StemSplitterProcessor& p, Look& l, int i) : proc (p), look (l), index (i)
{
    for (auto* b : { &solo, &mute }) { addAndMakeVisible (b); b->setClickingTogglesState (true); }
    solo.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xfff2b632));
    mute.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff93a6b4));
    solo.setTooltip ("Solo");
    mute.setTooltip ("Mute");
    solo.onClick = [this] { proc.solo[index] = solo.getToggleState(); };
    mute.onClick = [this] { proc.mute[index] = mute.getToggleState(); };
    addAndMakeVisible (level);
    level.setRange (0.0, 2.0);
    level.setDoubleClickReturnValue (true, 1.0);
    level.setTooltip ("Preview volume. Double-click to reset. Saved files aren't changed.");
    level.setColour (juce::Slider::trackColourId, stemCol[index]);
    level.onValueChange = [this] { proc.gain[index] = (float) level.getValue(); };
    setTitle (kStems[index].label);
}
juce::Rectangle<int> Lane::tape() const { return getLocalBounds().withWidth (150).reduced (10, 0).withSizeKeepingCentre (130, juce::jmin (34, getHeight() - 12)); }
juce::Rectangle<int> Lane::wave() const { return getLocalBounds().withTrimmedLeft (326).reduced (0, 5).withTrimmedRight (10); }

void Lane::resized()
{
    const int cy = getHeight() / 2;
    solo.setBounds (158, cy - 12, 26, 24);
    mute.setBounds (188, cy - 12, 26, 24);
    level.setBounds (222, cy - 12, 94, 24);
}
void Lane::sync()
{
    solo.setToggleState (proc.solo[index], juce::dontSendNotification);
    mute.setToggleState (proc.mute[index], juce::dontSendNotification);
    if (! level.isMouseButtonDown()) level.setValue (proc.gain[index], juce::dontSendNotification);
    bool any = false;
    for (auto& s : proc.solo) any = any || s.load();
    audible = any ? proc.solo[index].load() : ! proc.mute[index].load();
    repaint();
}
void Lane::paint (juce::Graphics& g)
{
    g.setColour (strip);
    g.fillRect (getLocalBounds().withTrimmedBottom (2));

    auto t = tape().toFloat();
    juce::Path p;   // torn tape ends
    const int teeth = 5;
    p.startNewSubPath (t.getX(), t.getY());
    p.lineTo (t.getRight(), t.getY());
    for (int i = 1; i <= teeth * 2; ++i)
        p.lineTo (t.getRight() - (i % 2 ? 3.0f : 0.0f), t.getY() + t.getHeight() * (float) i / (teeth * 2));
    for (int i = teeth * 2; i >= 0; --i)
        p.lineTo (t.getX() + (i % 2 ? 3.0f : 0.0f), t.getY() + t.getHeight() * (float) i / (teeth * 2));
    p.closeSubPath();
    g.setColour (audible ? tapeCol : tapeCol.withMultipliedBrightness (0.62f));
    g.fillPath (p);
    g.setColour (ink);
    g.setFont (look.marker (index == 1 ? 15.5f : 19.0f));
    g.drawText (kStems[index].label, t.toNearestInt().reduced (6, 0), juce::Justification::centred);

    auto w = wave();
    g.setColour (well);
    g.fillRect (w);
    auto set = proc.getStems();
    if (set == nullptr) return;
    const float mid = (float) w.getCentreY(), half = (float) w.getHeight() * 0.5f - 2;
    const double played = proc.position.load() / (double) set->length;
    for (int x = 0; x < w.getWidth(); ++x)
    {
        const int a = x * StemSet::kPeaks / w.getWidth(), b = juce::jmax (a + 1, (x + 1) * StemSet::kPeaks / w.getWidth());
        float v = 0;
        for (int i = a; i < b && i < StemSet::kPeaks; ++i) v = juce::jmax (v, set->peaks[(size_t) index][(size_t) i]);
        const float h = juce::jmax (0.5f, juce::jmin (1.0f, v) * half);
        const bool past = (double) x / w.getWidth() < played;
        g.setColour (stemCol[index].withAlpha (! audible ? 0.22f : past ? 1.0f : 0.62f));
        g.fillRect ((float) (w.getX() + x), mid - h, 1.0f, h * 2);
    }
    g.setColour (paper);
    g.fillRect ((float) w.getX() + (float) (played * w.getWidth()), (float) w.getY(), 1.5f, (float) w.getHeight());
}
void Lane::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (tape().contains (e.getPosition()) ? juce::MouseCursor::DraggingHandCursor
                  : wave().contains (e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}
void Lane::mouseDown (const juce::MouseEvent& e)
{
    if (auto set = proc.getStems(); set != nullptr && wave().contains (e.getPosition()))
        proc.position = juce::jlimit (0.0, 1.0, (double) (e.x - wave().getX()) / wave().getWidth()) * (double) (set->length - 1);
}
void Lane::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || ! tape().contains (e.getMouseDownPosition()) || e.getDistanceFromDragStart() < 6) return;
    if (auto set = proc.getStems())
    {
        dragging = true;
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ Separator::stemFile (set->dir, index).getFullPathName() }, false, this,
            [safe = juce::Component::SafePointer<Lane> (this)] { if (safe != nullptr) safe->dragging = false; });
    }
}

//==============================================================================
StemSplitterEditor::StemSplitterEditor (StemSplitterProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&look);
    for (int i = 0; i < kNumStems; ++i) addAndMakeVisible (lanes.add (new Lane (p, look, i)));
    for (auto* b : { &split, &open, &play, &folder }) addAndMakeVisible (b);
    split.setComponentID ("primary");
    split.onClick = [this] { proc.isBusy() ? proc.cancelSplit() : proc.startSplit(); refresh(); };
    open.onClick = [this] { browse(); };
    play.onClick = [this] { proc.playing = ! proc.playing.load(); refresh(); };
    folder.onClick = [this] { if (auto s = proc.getStems()) Separator::stemFile (s->dir, 0).revealToUser(); };

    addAndMakeVisible (runOn);
   #if JUCE_WINDOWS
    runOn.addItem ("Graphics card", 1);
    runOn.addItem ("Older graphics card (GTX 10 series)", 2);
   #endif
    runOn.addItem ("Processor (slow)", 3);
    runOn.setTooltip ("What does the work. The first time you use one, it may need to download its model.");
    runOn.onChange = [this] { proc.runOn = runOn.getSelectedId() - 1; repaint(); };
    addAndMakeVisible (quality);
    quality.addItem ("Best", 1);
    quality.addItem ("Faster", 2);
    quality.setTooltip ("Best overlaps the song more for smoother joins. It takes about 1.5 times as long.");
    quality.onChange = [this] { proc.best = quality.getSelectedId() == 1; };

    setResizable (true, true);
    setResizeLimits (760, 470, 1500, 950);
    setSize (900, 540);
    refresh();
    startTimerHz (30);
}
StemSplitterEditor::~StemSplitterEditor() { setLookAndFeel (nullptr); }

void StemSplitterEditor::timerCallback()
{
    const bool busy = proc.isBusy();
    const int view = (busy ? 1 : 0) | (proc.getStems() ? 2 : 0) | (proc.playing ? 4 : 0) | (proc.getError().isNotEmpty() ? 8 : 0)
                   | (proc.getSong() != juce::File() ? 16 : 0);
    if (view != lastView) { lastView = view; refresh(); }
    else if (busy) repaint (body());
    else if (proc.playing) { for (auto* l : lanes) l->repaint(); repaint (getLocalBounds().removeFromBottom (52)); }
    if (view & 2) for (auto* l : lanes) l->sync();
}

void StemSplitterEditor::refresh()
{
    const bool busy = proc.isBusy(), has = proc.getStems() != nullptr, song = proc.getSong() != juce::File();
    for (auto* l : lanes) { l->setVisible (has && ! busy); if (has) l->sync(); }
    split.setButtonText (busy ? "Cancel" : has ? "Split again" : "Split");
    split.setVisible (song);
    open.setVisible (song && ! busy);
    play.setVisible (has && ! busy);
    play.setButtonText (proc.playing ? "Pause" : "Play");
    folder.setVisible (has && ! busy);
    runOn.setEnabled (! busy);
    quality.setEnabled (! busy);
    runOn.setSelectedId (proc.runOn + 1, juce::dontSendNotification);
    quality.setSelectedId (proc.best ? 1 : 2, juce::dontSendNotification);
    repaint();
}

void StemSplitterEditor::resized()
{
    auto top = getLocalBounds().removeFromTop (64).reduced (14, 15);
    split.setBounds (top.removeFromRight (104));
    top.removeFromRight (8);
    open.setBounds (top.removeFromRight (96));
    auto bottom = getLocalBounds().removeFromBottom (52).reduced (14, 11);
    play.setBounds (bottom.removeFromLeft (84));
    folder.setBounds (bottom.removeFromRight (100));
    bottom.removeFromRight (8);
    quality.setBounds (bottom.removeFromRight (88));
    bottom.removeFromRight (8);
    runOn.setBounds (bottom.removeFromRight (232));

    auto b = body().reduced (14, 0);
    const int h = b.getHeight();
    int y = b.getY();
    for (int i = 0; i < kNumStems; ++i)   // vocals get a taller lane
    {
        const int end = b.getY() + h * (i == 0 ? 17 : 17 + i * 10) / 77;
        lanes[i]->setBounds (b.getX(), y, b.getWidth(), end - y);
        y = end;
    }
}

void StemSplitterEditor::paint (juce::Graphics& g)
{
    g.fillAll (desk);
    const auto song = proc.getSong();
    const auto set = proc.getStems();
    auto top = getLocalBounds().removeFromTop (64).reduced (18, 0).withTrimmedRight (song != juce::File() ? 220 : 0);
    g.setColour (paper);
    g.setFont (look.text (25.0f, true));
    g.drawText (song != juce::File() ? song.getFileNameWithoutExtension() : "Stem Splitter", top, juce::Justification::centredLeft);

    auto foot = getLocalBounds().removeFromBottom (52).withTrimmedLeft (112);
    if (set != nullptr && ! proc.isBusy())
    {
        g.setColour (dim);
        g.setFont (look.text (17.0f));
        g.drawText (clock (proc.position / kModelRate) + " / " + clock ((double) set->length / kModelRate), foot.withWidth (110), juce::Justification::centredLeft);
        const bool room = getWidth() > 850;
        g.drawText (room ? "Drag a label into FL Studio" : "Drag labels out",
                    foot.withTrimmedLeft (room ? 110 : 82).withRight (runOn.getX() - 4), juce::Justification::centredLeft);
    }

    const auto error = proc.getError();
    if (set != nullptr && ! proc.isBusy()) return;

    auto area = body().reduced (14, 0);
    g.setColour (well);
    g.fillRect (area);
    if (proc.isBusy())
    {
        auto c = area.withSizeKeepingCentre (juce::jmin (520, area.getWidth() - 60), 90);
        g.setColour (paper);
        g.setFont (look.text (23.0f, true));
        g.drawText (proc.getStage(), c.removeFromTop (34), juce::Justification::centredLeft);
        auto bar = c.removeFromTop (22).toFloat();
        g.setColour (strip);
        g.fillRect (bar);
        g.setColour (hot);
        g.fillRect (bar.withWidth (bar.getWidth() * (float) juce::jlimit (0.0, 1.0, proc.getProgress())));
        g.setColour (dim);
        g.setFont (look.text (17.0f));
        g.drawText ("You can close this window. It keeps working.", c, juce::Justification::centredLeft);
        return;
    }
    auto c = area.withSizeKeepingCentre (juce::jmin (620, area.getWidth() - 40), 190);
    g.setColour (paper);
    g.setFont (look.marker (30.0f));
    const auto title = error.isNotEmpty() ? "That didn't work" : song != juce::File() ? "Ready to split" : "Drop a song here";
    g.drawText (title, c.removeFromTop (52), juce::Justification::centred);
    g.setColour (error.isNotEmpty() ? paper : dim);
    g.setFont (look.text (19.0f));
    juce::String detail = error;
    if (error.isEmpty())
    {
        detail = song != juce::File() ? "Press Split to pull out vocals, drums, bass, guitar, piano and the rest."
                                      : "Or click to choose one. WAV, AIFF, FLAC, OGG or MP3.";
        const auto& m = StemSplitterProcessor::modelFor (proc.runOn);
        if (! ModelStore::isInstalled (m))
            detail << "\nThe first split downloads a " << (int) (m.bytes / 1000000) << " MB model. It only happens once.";
    }
    g.drawFittedText (detail, c, juce::Justification::centredTop, 7);
}

void StemSplitterEditor::paintOverChildren (juce::Graphics& g)
{
    if (! hovering) return;
    g.setColour (desk.withAlpha (0.86f));
    g.fillRect (body());
    g.setColour (hot);
    g.drawRect (body().reduced (14, 0), 3);
    g.setColour (paper);
    g.setFont (look.marker (30.0f));
    g.drawText ("Drop it", body(), juce::Justification::centred);
}

void StemSplitterEditor::mouseUp (const juce::MouseEvent& e)
{
    if (! proc.isBusy() && proc.getStems() == nullptr && body().contains (e.getPosition()) && proc.getSong() == juce::File()) browse();
}
bool StemSplitterEditor::isInterestedInFileDrag (const juce::StringArray& f)
{
    if (proc.isBusy() || f.size() != 1 || ! canRead (f[0])) return false;
    if (auto s = proc.getStems()) return juce::File (f[0]).getParentDirectory() != s->dir;   // ignore our own stems dragged back
    return true;
}
void StemSplitterEditor::filesDropped (const juce::StringArray& f, int, int)
{
    hovering = false;
    proc.setSong (juce::File (f[0]));
    refresh();
}
void StemSplitterEditor::browse()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a song", proc.getSong().getParentDirectory(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<StemSplitterEditor> (this)] (const juce::FileChooser& c)
        {
            if (safe == nullptr || ! c.getResult().existsAsFile()) return;
            safe->proc.setSong (c.getResult());
            safe->refresh();
        });
}
