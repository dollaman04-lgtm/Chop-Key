#include "PadGrids.h"

namespace
{
    constexpr int gap = 4;

    void drawPad (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool filled, bool selected,
                  bool lit, bool hover, float corner)
    {
        if (filled)
        {
            juce::ColourGradient grad (c.brighter (lit ? 0.45f : 0.08f), r.getX(), r.getY(),
                                       c.darker (lit ? 0.0f : 0.25f), r.getX(), r.getBottom(), false);
            g.setGradientFill (grad);
        }
        else
            g.setColour (Theme::padEmpty);
        g.fillRoundedRectangle (r, corner);

        if (filled)
        {
            g.setColour (juce::Colours::white.withAlpha (0.18f));   // top shine
            g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + corner, r.getRight() - corner);
        }
        if (selected || hover)
        {
            g.setColour (selected ? juce::Colours::white : juce::Colours::white.withAlpha (0.5f));
            g.drawRoundedRectangle (r.reduced (1.0f), corner, selected ? 2.0f : 1.0f);
        }
        else
        {
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.drawRoundedRectangle (r, corner, 1.0f);
        }
    }

    juce::Colour inkFor (juce::Colour c) { return c.getPerceivedBrightness() > 0.62f ? juce::Colour (0xff141414) : juce::Colours::white; }
}

//==============================================================================
juce::Rectangle<int> ChopPadGrid::padBounds (int index) const
{
    const int c = index % cols, r = index / cols;
    const float w = (getWidth() - gap * (cols - 1)) / (float) cols;
    const float h = (getHeight() - gap * (rows - 1)) / (float) rows;
    return juce::Rectangle<float> (c * (w + gap), r * (h + gap), w, h).toNearestInt();
}

int ChopPadGrid::padAt (juce::Point<int> p) const
{
    for (int i = 0; i < cols * rows; ++i)
        if (padBounds (i).contains (p))
            return i;
    return -1;
}

void ChopPadGrid::paint (juce::Graphics& g)
{
    const int n = (int) model.points.size();
    const int sel = proc.getSelectedSlice();
    for (int i = 0; i < cols * rows; ++i)
    {
        auto r = padBounds (i).toFloat();
        const bool filled = i < n;
        const bool lit = filled && i == model.flashSlice && model.flashAmount > 0.05f;
        drawPad (g, r, model.chopColour (i), filled, filled && i == sel, lit || i == pressed, i == hover && filled, 4.0f);
        if (! filled)
            continue;

        const auto ink = inkFor (model.chopColour (i));
        g.setColour (ink.withAlpha (0.85f));
        g.setFont (juce::FontOptions (11.0f).withStyle ("Bold"));
        g.drawText (juce::String (i + 1), r.reduced (5, 2).toNearestInt(), juce::Justification::topLeft);
        const auto key = proc.shortKeyLabel (i);
        if (key.isNotEmpty() && r.getHeight() > 26)
        {
            auto tag = r.reduced (4, 3).removeFromBottom (13).removeFromRight (30);
            g.setColour (juce::Colours::black.withAlpha (0.3f));
            g.fillRoundedRectangle (tag, 3.0f);
            g.setColour (ink);
            g.setFont (juce::FontOptions (9.5f).withStyle ("Bold"));
            g.drawText (key, tag.toNearestInt(), juce::Justification::centred);
        }
    }
}

void ChopPadGrid::mouseMove (const juce::MouseEvent& e)
{
    const int h = padAt (e.getPosition());
    if (h != hover) { hover = h; repaint(); }
}

void ChopPadGrid::mouseDown (const juce::MouseEvent& e)
{
    const int i = padAt (e.getPosition());
    dragStarted = false;
    if (i < 0 || i >= (int) model.points.size())
        return;
    pressed = i;
    proc.setSelectedSlice (i);
    proc.triggerSlice (i, true, juce::jlimit (0.3f, 1.0f, e.pressure > 0.0f && e.pressure < 1.0f ? e.pressure : 0.9f));
    repaint();
}

void ChopPadGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed < 0 || dragStarted || e.getDistanceFromDragStart() < 6)
        return;
    dragStarted = true;
    proc.triggerSlice (pressed, false);
    if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        auto r = padBounds (pressed);
        juce::Image img (juce::Image::ARGB, r.getWidth(), r.getHeight(), true);
        {
            juce::Graphics ig (img);
            drawPad (ig, img.getBounds().toFloat(), model.chopColour (pressed), true, true, true, false, 4.0f);
            ig.setColour (inkFor (model.chopColour (pressed)));
            ig.setFont (juce::FontOptions (13.0f).withStyle ("Bold"));
            ig.drawText (juce::String (pressed + 1), img.getBounds(), juce::Justification::centred);
        }
        dc->startDragging ("chop:" + juce::String (pressed), this, juce::ScaledImage (img));
    }
}

void ChopPadGrid::mouseUp (const juce::MouseEvent&)
{
    if (pressed >= 0 && ! dragStarted)
        proc.triggerSlice (pressed, false);
    pressed = -1;
    dragStarted = false;
    repaint();
}

//==============================================================================
MpcPadPanel::MpcPadPanel (UiModel& m) : model (m), proc (m.proc)
{
    const char* names[] = { "A", "B", "C", "D", "E", "F", "G", "H" };
    for (int b = 0; b < 8; ++b)
    {
        auto* btn = bankButtons.add (new juce::TextButton (names[b]));
        btn->setClickingTogglesState (false);
        btn->onClick = [this, b] { proc.setPadBank (b); bankChanged(); };
        btn->setTooltip ("Pad bank " + juce::String (names[b]));
        addAndMakeVisible (btn);
    }
    fillBtn.setTooltip ("Put chops 1, 2, 3... on the pads starting at A01");
    clearBtn.setTooltip ("Empty every pad in every bank");
    fillBtn.onClick = [this] { proc.fillPads (0); };
    clearBtn.onClick = [this] { proc.clearAllPads(); };
    addAndMakeVisible (fillBtn);
    addAndMakeVisible (clearBtn);
    title.setText ("PADS", juce::dontSendNotification);
    title.setFont (juce::FontOptions (12.0f).withStyle ("Bold"));
    title.setColour (juce::Label::textColourId, Theme::textDim);
    addAndMakeVisible (title);
    bankChanged();
}

void MpcPadPanel::bankChanged()
{
    const int bank = proc.getPadBank();
    for (int b = 0; b < bankButtons.size(); ++b)
        bankButtons[b]->setToggleState (b == bank, juce::dontSendNotification);
    repaint();
}

void MpcPadPanel::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (24);
    title.setBounds (top.removeFromLeft (110));
    clearBtn.setBounds (top.removeFromRight (56).reduced (1, 1));
    top.removeFromRight (4);
    fillBtn.setBounds (top.removeFromRight (50).reduced (1, 1));

    r.removeFromTop (4);
    auto banks = r.removeFromLeft (64);
    const int bw = (banks.getWidth() - gap) / 2;
    const int bh = (banks.getHeight() - gap * 3) / 4;
    for (int b = 0; b < 8; ++b)
    {
        const int col = b % 2, row = b / 2;
        bankButtons[b]->setBounds (banks.getX() + col * (bw + gap), banks.getY() + row * (bh + gap), bw, bh);
    }
}

juce::Rectangle<int> MpcPadPanel::padArea() const
{
    auto r = getLocalBounds().withTrimmedTop (28).withTrimmedLeft (64 + 10);
    const int w = juce::jmin (r.getWidth(), (int) (r.getHeight() * 1.9f));   // fill the space, keep pads roughly square-ish
    return r.withWidth (w);
}

juce::Rectangle<int> MpcPadPanel::padBounds (int k) const
{
    const auto a = padArea();
    const int col = k % 4, rowFromBottom = k / 4;
    const int row = 3 - rowFromBottom;   // pad 1 is bottom-left
    const float w = (a.getWidth() - gap * 3) / 4.0f;
    const float h = (a.getHeight() - gap * 3) / 4.0f;
    return juce::Rectangle<float> (a.getX() + col * (w + gap), a.getY() + row * (h + gap), w, h).toNearestInt();
}

int MpcPadPanel::padAt (juce::Point<int> p) const
{
    for (int k = 0; k < 16; ++k)
        if (padBounds (k).contains (p))
            return k;
    return -1;
}

void MpcPadPanel::paint (juce::Graphics& g)
{
    const char banks[] = "ABCDEFGH";
    const int bank = proc.getPadBank();
    const int sel = proc.getSelectedSlice();
    for (int k = 0; k < 16; ++k)
    {
        auto r = padBounds (k).toFloat();
        const int s = proc.getPadSlice (bank * 16 + k);
        const bool filled = s >= 0 && s < (int) model.points.size();
        const bool lit = filled && (s == model.flashSlice && model.flashAmount > 0.05f);
        const auto c = filled ? model.chopColour (s) : Theme::padEmpty;
        drawPad (g, r, c, filled, filled && s == sel, lit || k == pressed, k == dropHover, 6.0f);
        if (k == dropHover)
        {
            g.setColour (Theme::gold);
            g.drawRoundedRectangle (r.reduced (1.0f), 6.0f, 3.0f);
        }

        const auto ink = filled ? inkFor (c) : Theme::textDim;
        g.setColour (ink.withAlpha (0.8f));
        g.setFont (juce::FontOptions (11.0f).withStyle ("Bold"));
        g.drawText (juce::String::charToString (banks[bank]) + juce::String (k + 1).paddedLeft ('0', 2),
                    r.reduced (6, 4).toNearestInt(), juce::Justification::topLeft);
        g.setFont (juce::FontOptions (9.5f));
        g.drawText (ChopKeyProcessor::noteName (proc.getPadNote (k)), r.reduced (6, 4).toNearestInt(), juce::Justification::bottomRight);
        if (filled)
        {
            g.setColour (ink);
            g.setFont (juce::FontOptions (juce::jmin (22.0f, r.getHeight() * 0.36f)).withStyle ("Bold"));
            g.drawText (juce::String (s + 1), r.toNearestInt(), juce::Justification::centred);
        }
    }
}

void MpcPadPanel::mouseDown (const juce::MouseEvent& e)
{
    const int k = padAt (e.getPosition());
    dragStarted = false;
    if (k < 0)
        return;
    if (e.mods.isPopupMenu())
    {
        proc.clearPad (globalPad (k));
        return;
    }
    pressed = k;
    proc.triggerPad (globalPad (k), true);
    const int s = proc.getPadSlice (globalPad (k));
    if (s >= 0)
        proc.setSelectedSlice (s);
    repaint();
}

void MpcPadPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed < 0 || dragStarted || e.getDistanceFromDragStart() < 6 || proc.getPadSlice (globalPad (pressed)) < 0)
        return;
    dragStarted = true;
    proc.triggerPad (globalPad (pressed), false);
    if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        auto r = padBounds (pressed);
        const int s = proc.getPadSlice (globalPad (pressed));
        juce::Image img (juce::Image::ARGB, r.getWidth(), r.getHeight(), true);
        {
            juce::Graphics ig (img);
            drawPad (ig, img.getBounds().toFloat(), model.chopColour (s), true, true, true, false, 6.0f);
        }
        dc->startDragging ("pad:" + juce::String (globalPad (pressed)), this, juce::ScaledImage (img));
    }
}

void MpcPadPanel::mouseUp (const juce::MouseEvent&)
{
    if (pressed >= 0 && ! dragStarted)
        proc.triggerPad (globalPad (pressed), false);
    pressed = -1;
    dragStarted = false;
    repaint();
}

bool MpcPadPanel::isInterestedInDragSource (const SourceDetails& d)
{
    const auto s = d.description.toString();
    return s.startsWith ("chop:") || s.startsWith ("pad:");
}

void MpcPadPanel::itemDragMove (const SourceDetails& d)
{
    const int k = padAt (d.localPosition);
    if (k != dropHover) { dropHover = k; repaint(); }
}

void MpcPadPanel::itemDropped (const SourceDetails& d)
{
    const int k = padAt (d.localPosition);
    dropHover = -1;
    if (k >= 0)
    {
        const auto s = d.description.toString();
        if (s.startsWith ("chop:"))
            proc.assignPad (globalPad (k), s.fromFirstOccurrenceOf ("chop:", false, false).getIntValue());
        else if (s.startsWith ("pad:"))
            proc.movePad (s.fromFirstOccurrenceOf ("pad:", false, false).getIntValue(), globalPad (k));
    }
    repaint();
}
