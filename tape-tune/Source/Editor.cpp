#include "Editor.h"
#include <BinaryData.h>

static const juce::Colour desk { 0xff22262b }, well { 0xff191c20 }, strip { 0xff2c3137 }, edge { 0xff3d444c }, tapeCol { 0xffe9e0c6 },
                          ink { 0xff24221d }, paper { 0xfff1ece0 }, dim { 0xffa3abb3 }, hot { 0xffff6b4a }, teal { 0xff57bd90 };
static constexpr const char* dialIds[4] { "retune", "humanize", "amount", "formant" };
static constexpr const char* dialNames[4] { "Retune speed", "Humanize", "Amount", "Throat" };
static constexpr const char* dialTips[4] { "How fast the pitch snaps to the note. Instant gives the robotic sound.",
    "Eases off on held notes so they keep some natural movement.", "How much of the correction to apply.", "Makes the voice sound deeper or lighter without changing the note." };

Look::Look()
{
    using namespace BinaryData;
    medium = juce::Typeface::createSystemTypefaceFor (BarlowCondensed_500Medium_ttf, BarlowCondensed_500Medium_ttfSize);
    semi = juce::Typeface::createSystemTypefaceFor (BarlowCondensed_600SemiBold_ttf, BarlowCondensed_600SemiBold_ttfSize);
    mark = juce::Typeface::createSystemTypefaceFor (PermanentMarker_400Regular_ttf, PermanentMarker_400Regular_ttfSize);
    setColour (juce::PopupMenu::backgroundColourId, strip);
    setColour (juce::PopupMenu::textColourId, paper);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, edge);
    setColour (juce::PopupMenu::highlightedTextColourId, paper);
    setColour (juce::ComboBox::textColourId, paper);
    setColour (juce::TooltipWindow::backgroundColourId, well);
    setColour (juce::TooltipWindow::textColourId, paper);
}
void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto c = b.getComponentID() == "primary" ? hot : strip.brighter (0.06f);
    if (! b.isEnabled()) c = strip; else if (down) c = c.darker (0.15f); else if (over) c = c.brighter (0.12f);
    g.setColour (c);
    g.fillRoundedRectangle (b.getLocalBounds().toFloat().reduced (0.5f), 3.0f);
}
void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setColour (! b.isEnabled() ? dim.withAlpha (0.5f) : b.getComponentID() == "primary" ? ink : paper);
    g.setFont (text (18.0f, true));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}
void Look::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&)
{
    g.setColour (strip.brighter (0.06f));
    g.fillRoundedRectangle (0.5f, 0.5f, (float) w - 1, (float) h - 1, 3.0f);
    juce::Path p; const float x = (float) w - 15, y = (float) h * 0.5f;
    p.addTriangle (x - 4, y - 2, x + 4, y - 2, x, y + 3);
    g.setColour (dim); g.fillPath (p);
}
void Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    const auto r = juce::Rectangle<int> (x, y, w, h).toFloat();
    const float rad = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f - 4, a = a0 + pos * (a1 - a0);
    const auto c = r.getCentre();
    const bool middle = s.getMinimum() < 0;
    juce::Path back, on;
    back.addCentredArc (c.x, c.y, rad, rad, 0, a0, a1, true);
    on.addCentredArc (c.x, c.y, rad, rad, 0, middle ? (a0 + a1) * 0.5f : a0, a, true);
    g.setColour (well); g.strokePath (back, juce::PathStrokeType (5));
    g.setColour (hot);  g.strokePath (on, juce::PathStrokeType (5));
    g.setColour (edge); g.fillEllipse (juce::Rectangle<float> (rad * 1.5f, rad * 1.5f).withCentre (c));
    juce::Path line; line.addRectangle (-1.5f, -rad * 0.7f, 3.0f, rad * 0.4f);
    g.setColour (paper); g.fillPath (line, juce::AffineTransform::rotation (a).translated (c));
}

TapeTuneEditor::TapeTuneEditor (TapeTuneProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&look);
    for (int i = 0; i < 4; ++i)
    {
        auto& d = dials[i];
        addAndMakeVisible (d);
        d.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        d.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        d.setTooltip (dialTips[i]);
        d.setTitle (dialNames[i]);
        dialLinks.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.params, dialIds[i], d));
        auto* param = p.params.getParameter (dialIds[i]);
        d.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
        d.onValueChange = [this] { repaint(); };
    }
    for (int i = 0; i < 12; ++i) key.addItem (kNoteNames[i], i + 1);
    scale.addItemList ({ "All notes", "Major", "Minor" }, 1);
    range.addItemList ({ "Deep voice", "Most voices", "High voice" }, 1);
    for (auto* c : { &key, &scale, &range }) addAndMakeVisible (c);
    key.onChange = scale.onChange = [this] { proc.setKey (key.getSelectedId() - 1, scale.getSelectedId() - 1); repaint(); };
    range.setTooltip ("High voice has the least delay. Pick Deep voice if low notes get missed.");
    rangeLink = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.params, "range", range);
    for (auto* b : { &hard, &tight, &natural, &use, &restart }) addAndMakeVisible (b);
    hard.onClick = [this] { preset (0, 0, 100); };
    tight.onClick = [this] { preset (15, 15, 100); };
    natural.onClick = [this] { preset (70, 50, 85); };
    use.setComponentID ("primary");
    use.onClick = [this] { if (found.root >= 0) proc.setKey (found.root, found.minor ? 2 : 1); };
    restart.onClick = [this] { proc.keyFinder.askReset(); found = {}; repaint(); };
    setResizable (true, true);
    setResizeLimits (800, 520, 1400, 900);
    setSize (920, 580);
    timerCallback();
    startTimerHz (30);
}
void TapeTuneEditor::preset (float r, float h, float a)
{
    const float v[3] { r, h, a };
    for (int i = 0; i < 3; ++i)
    {
        auto* x = proc.params.getParameter (dialIds[i]);
        x->beginChangeGesture(); x->setValueNotifyingHost (x->convertTo0to1 (v[i])); x->endChangeGesture();
    }
}
void TapeTuneEditor::timerCallback()
{
    if (tick++ % 8 == 0)
    {
        found = proc.keyFinder.find();
        use.setEnabled (found.root >= 0);
        key.setSelectedId ((int) proc.params.getRawParameterValue ("key")->load() + 1, juce::dontSendNotification);
        scale.setSelectedId ((int) proc.params.getRawParameterValue ("scale")->load() + 1, juce::dontSendNotification);
        repaint (keyPanel);
    }
    repaint (graph);
    repaint (piano);
}
void TapeTuneEditor::resized()
{
    auto r = getLocalBounds().reduced (14, 0);
    auto top = r.removeFromTop (60).withSizeKeepingCentre (r.getWidth(), 32);
    natural.setBounds (top.removeFromRight (84)); top.removeFromRight (8);
    tight.setBounds (top.removeFromRight (70));   top.removeFromRight (8);
    hard.setBounds (top.removeFromRight (98));
    auto bottom = r.removeFromBottom (134);
    for (int i = 0; i < 4; ++i) dials[i].setBounds (bottom.getX() + i * 112 + 20, bottom.getY() + 14, 72, 72);
    auto right = bottom.withTrimmedLeft (112 * 4 + 14).withTrimmedTop (14).withTrimmedBottom (12);
    auto row = right.removeFromTop (30);
    key.setBounds (row.removeFromLeft (64));    row.removeFromLeft (8);
    scale.setBounds (row.removeFromLeft (106)); row.removeFromLeft (8);
    range.setBounds (row.removeFromLeft (juce::jmin (130, row.getWidth())));
    right.removeFromTop (10);
    piano = right;
    keyPanel = r.removeFromRight (238);
    r.removeFromRight (10);
    graph = r;
    auto k = keyPanel.reduced (14, 12);
    auto buttons = k.removeFromBottom (32);
    use.setBounds (buttons.removeFromLeft (116)); buttons.removeFromLeft (8);
    restart.setBounds (buttons);
}
void TapeTuneEditor::paint (juce::Graphics& g)
{
    g.fillAll (desk);
    g.setColour (paper);
    g.setFont (look.text (26, true));
    g.drawText ("Tape Tune", 18, 0, 200, 60, juce::Justification::centredLeft);
    drawGraph (g);
    drawKeyPanel (g);
    drawPiano (g);
    for (int i = 0; i < 4; ++i)
    {
        auto b = dials[i].getBounds().withSizeKeepingCentre (112, 72).translated (0, 0);
        g.setColour (paper); g.setFont (look.text (17, true));
        g.drawText (dialNames[i], b.getX(), b.getBottom(), 112, 18, juce::Justification::centred);
        g.setColour (dim); g.setFont (look.text (16));
        auto* x = proc.params.getParameter (dialIds[i]);
        g.drawText (x->getText (x->getValue(), 32), b.getX(), b.getBottom() + 17, 112, 18, juce::Justification::centred);
    }
}
void TapeTuneEditor::drawGraph (juce::Graphics& g)
{
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (graph);
    g.setColour (well);
    g.fillRect (graph);
    const bool on = proc.engine.shownVoiced.load();
    const float now = proc.engine.shownIn.load();
    if (on) centre += (now - centre) * (std::abs (now - centre) > 7 ? 0.15f : 0.02f);
    const float rows = 17, h = (float) graph.getHeight() / rows, left = (float) graph.getX() + 44;
    const auto y = [&] (float note) { return (float) graph.getCentreY() - (note - centre) * h; };
    const int mask = proc.noteMask();
    for (int n = (int) std::floor (centre - rows / 2) - 1; n <= (int) std::ceil (centre + rows / 2) + 1; ++n)
    {
        const int pc = ((n % 12) + 12) % 12;
        const bool allowed = mask >> pc & 1;
        g.setColour (allowed ? strip : well.brighter (0.02f));
        g.fillRect (left, y ((float) n) - h / 2 + 0.5f, (float) graph.getWidth(), h - 1);
        g.setColour (allowed ? paper : dim.withAlpha (0.35f));
        g.setFont (look.text (juce::jmin (17.0f, h * 0.9f)));
        g.drawText (juce::String (kNoteNames[pc]) + juce::String (n / 12 - 1), juce::Rectangle<float> ((float) graph.getX(), y ((float) n) - h / 2, 36, h), juce::Justification::centredRight);
    }
    const int count = proc.histCount.load(), shown = juce::jmin (count, TapeTuneProcessor::kHistory - 8, (int) (6 * proc.historyRate()));
    const float step = ((float) graph.getRight() - left - 20) / (float) (6 * proc.historyRate());
    for (int pass = 0; pass < 2; ++pass)
    {
        juce::Path p; bool pen = false; float last = 0;
        for (int i = shown; i > 0; --i)
        {
            const float v = (pass == 0 ? proc.histIn : proc.histOut)[(size_t) ((count - i) % TapeTuneProcessor::kHistory)];
            if (std::isnan (v)) { pen = false; continue; }
            const float x = (float) graph.getRight() - 20 - (float) i * step;
            if (pen && std::abs (v - last) < 8) p.lineTo (x, y (v)); else p.startNewSubPath (x, y (v));
            pen = true; last = v;
        }
        g.setColour (pass == 0 ? dim.withAlpha (0.75f) : hot);
        g.strokePath (p, juce::PathStrokeType (pass == 0 ? 1.6f : 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    auto legend = graph.reduced (10, 8).removeFromTop (20).removeFromRight (190);
    g.setColour (well.withAlpha (0.8f)); g.fillRect (legend.expanded (4, 2));
    g.setFont (look.text (16));
    g.setColour (dim); g.fillRect (legend.getX() + 4, legend.getCentreY(), 18, 2); g.drawText ("You", legend.getX() + 28, legend.getY(), 40, 20, juce::Justification::centredLeft);
    g.setColour (hot); g.fillRect (legend.getX() + 74, legend.getCentreY() - 1, 18, 3); g.drawText ("Tuned", legend.getX() + 98, legend.getY(), 50, 20, juce::Justification::centredLeft);
    if (count == 0 || (shown > 0 && ! on && proc.keyFinder.heard() < 0.05f))
    {
        g.setColour (paper); g.setFont (look.marker (28));
        g.drawText ("Sing something", graph.withTrimmedLeft (44), juce::Justification::centred);
    }
}
void TapeTuneEditor::drawKeyPanel (juce::Graphics& g)
{
    g.setColour (strip);
    g.fillRect (keyPanel);
    auto r = keyPanel.reduced (14, 12);
    g.setColour (paper); g.setFont (look.text (19, true));
    g.drawText ("You're singing in", r.removeFromTop (24), juce::Justification::centredLeft);
    r.removeFromTop (6);
    auto t = r.removeFromTop (54).toFloat();
    juce::Path p; const int teeth = 6;
    p.startNewSubPath (t.getTopLeft()); p.lineTo (t.getTopRight());
    for (int i = 1; i <= teeth * 2; ++i) p.lineTo (t.getRight() - (i % 2 ? 4.0f : 0.0f), t.getY() + t.getHeight() * (float) i / (teeth * 2));
    for (int i = teeth * 2; i >= 0; --i) p.lineTo (t.getX() + (i % 2 ? 4.0f : 0.0f), t.getY() + t.getHeight() * (float) i / (teeth * 2));
    p.closeSubPath();
    g.setColour (found.root < 0 ? tapeCol.withMultipliedBrightness (0.7f) : tapeCol); g.fillPath (p);
    const auto name = [] (int root, bool minor) { return juce::String (kNoteNames[root]) + (minor ? " minor" : " major"); };
    g.setColour (ink); g.setFont (look.marker (found.root < 0 ? 22.0f : 30.0f));
    g.drawText (found.root < 0 ? "Listening" : name (found.root, found.minor), t, juce::Justification::centred);
    r.removeFromTop (8);
    g.setColour (dim); g.setFont (look.text (17));
    juce::String note;
    if (found.root < 0) note = "Sing for about 10 seconds to get a first guess.";
    else note = juce::String (found.confidence > 0.62f ? "Confident" : found.confidence > 0.4f ? "Fairly sure. Keep singing." : "Early guess. Keep singing.")
              + "\nNext closest: " + name (found.nextRoot, found.nextMinor);
    g.drawFittedText (note, r.removeFromTop (42), juce::Justification::topLeft, 2);
    auto bars = r.withTrimmedBottom (44).withTrimmedTop (10);
    float top = 0.001f;
    for (int i = 0; i < 12; ++i) top = juce::jmax (top, proc.keyFinder.level (i));
    const int inKey = found.root < 0 ? 0 : TapeTuneProcessor::scaleMask (found.root, found.minor ? 2 : 1);
    const float w = (float) bars.getWidth() / 12;
    for (int i = 0; i < 12; ++i)
    {
        const float hgt = ((float) bars.getHeight() - 20) * proc.keyFinder.level (i) / top;
        const float x = (float) bars.getX() + (float) i * w;
        g.setColour (inKey >> i & 1 ? teal : edge.brighter (0.2f));
        g.fillRect (x + 2, (float) bars.getBottom() - 20 - juce::jmax (1.5f, hgt), w - 4, juce::jmax (1.5f, hgt));
        g.setColour (inKey >> i & 1 ? paper : dim); g.setFont (look.text (14));
        g.drawText (kNoteNames[i], juce::Rectangle<float> (x - 3, (float) bars.getBottom() - 18, w + 6, 18), juce::Justification::centred);
    }
}
juce::Rectangle<float> TapeTuneEditor::pianoKey (int pc) const
{
    static constexpr int white[12] { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };
    static constexpr float black[12] { 0, 1, 0, 2, 0, 0, 4, 0, 5, 0, 6, 0 };
    const auto r = piano.toFloat(); const float w = r.getWidth() / 7;
    if (white[pc] >= 0) return { r.getX() + (float) white[pc] * w + 1, r.getY(), w - 2, r.getHeight() };
    return { r.getX() + black[pc] * w - w * 0.3f, r.getY(), w * 0.6f, r.getHeight() * 0.58f };
}
int TapeTuneEditor::pianoKeyAt (juce::Point<int> p) const
{
    for (int i : { 1, 3, 6, 8, 10, 0, 2, 4, 5, 7, 9, 11 }) if (pianoKey (i).contains (p.toFloat())) return i;
    return -1;
}
void TapeTuneEditor::drawPiano (juce::Graphics& g)
{
    const int mask = proc.noteMask();
    const int now = proc.engine.shownVoiced.load() ? ((juce::roundToInt (proc.engine.shownOut.load()) % 12) + 12) % 12 : -1;
    for (int i : { 0, 2, 4, 5, 7, 9, 11, 1, 3, 6, 8, 10 })
    {
        const bool black = i == 1 || i == 3 || i == 6 || i == 8 || i == 10, on = mask >> i & 1;
        auto k = pianoKey (i);
        if (black) { g.setColour (desk); g.fillRect (k.expanded (2, 0).withTrimmedTop (0).withBottom (k.getBottom() + 2)); }
        g.setColour (i == now ? hot : ! on ? well.brighter (0.03f) : black ? juce::Colour (0xffb8ad8e) : tapeCol);
        g.fillRect (k);
        g.setColour (i == now || on ? ink : dim.withAlpha (0.7f)); g.setFont (look.text (15, true));
        g.drawText (kNoteNames[i], k.removeFromBottom (20), juce::Justification::centred);
    }
}
void TapeTuneEditor::mouseDown (const juce::MouseEvent& e) { const int k = pianoKeyAt (e.getPosition()); if (k >= 0) { proc.flipNote (k); repaint(); } }
void TapeTuneEditor::mouseMove (const juce::MouseEvent& e) { setMouseCursor (pianoKeyAt (e.getPosition()) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
