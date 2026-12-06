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
    // The 128 pad slots: slot s = MIDI note (First Note + s). Same slots as MPC banks A-H.
    const int sel = proc.getSelectedSlice();
    const char banks[] = "ABCDEFGH";
    for (int i = 0; i < cols * rows; ++i)
    {
        auto r = padBounds (i).toFloat();
        const int chop = proc.getPadSlice (i);
        const bool filled = chop >= 0 && chop < (int) model.points.size();
        const bool lit = i == model.flashSlot && model.flashAmount > 0.05f;
        drawPad (g, r, filled ? model.chopColour (chop) : Theme::padEmpty, filled, filled && chop == sel,
                 lit || i == pressed, i == hover, 4.0f);

        const auto ink = filled ? inkFor (model.chopColour (chop)) : Theme::textDim;
        g.setColour (ink.withAlpha (filled ? 0.9f : 0.55f));
        g.setFont (juce::FontOptions (10.5f).withStyle ("Bold"));
        g.drawText (juce::String::charToString (banks[i / 16]) + juce::String (i % 16 + 1).paddedLeft ('0', 2),
                    r.reduced (5, 2).toNearestInt(), juce::Justification::topLeft);
        if (r.getHeight() > 26)
        {
            const int note = proc.getSlotNote (i);
            g.setFont (juce::FontOptions (9.5f));
            g.drawText (note >= 0 ? ChopKeyProcessor::noteName (note) : juce::String ("-"),
                        r.reduced (5, 3).toNearestInt(), juce::Justification::bottomRight);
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
    if (i < 0)
        return;
    if (e.mods.isPopupMenu())
    {
        proc.clearPad (i);
        return;
    }
    pressed = i;
    proc.pressSlot (i, true, juce::jlimit (0.3f, 1.0f, e.pressure > 0.0f && e.pressure < 1.0f ? e.pressure : 0.9f));
    repaint();
}

void ChopPadGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed < 0 || dragStarted || e.getDistanceFromDragStart() < 6)
        return;
    const int chop = proc.getPadSlice (pressed);
    if (chop < 0)
        return;
    dragStarted = true;
    proc.pressSlot (pressed, false);
    if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        auto r = padBounds (pressed);
        juce::Image img (juce::Image::ARGB, r.getWidth(), r.getHeight(), true);
        {
            juce::Graphics ig (img);
            drawPad (ig, img.getBounds().toFloat(), model.chopColour (chop), true, true, true, false, 4.0f);
        }
        dc->startDragging ("pad:" + juce::String (pressed), this, juce::ScaledImage (img));
    }
}

void ChopPadGrid::mouseUp (const juce::MouseEvent&)
{
    if (pressed >= 0 && ! dragStarted)
        proc.pressSlot (pressed, false);
    pressed = -1;
    dragStarted = false;
    repaint();
}

bool ChopPadGrid::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("pad:");
}

void ChopPadGrid::itemDropped (const SourceDetails& d)
{
    const int to = padAt (d.localPosition);
    const int from = d.description.toString().fromFirstOccurrenceOf ("pad:", false, false).getIntValue();
    if (to >= 0)
        proc.movePad (from, to);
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
    title.setTooltip ("Pad A01 = C1 (note 36), A02 = C#1... Bank B starts at E2 (52). Your MIDI keyboard and MPC pads play the same pads.");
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
        const bool lit = bank * 16 + k == model.flashSlot && model.flashAmount > 0.05f;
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
        const int note = proc.getSlotNote (bank * 16 + k);
        g.drawText (note >= 0 ? ChopKeyProcessor::noteName (note) : juce::String ("-"), r.reduced (6, 4).toNearestInt(), juce::Justification::bottomRight);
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
    proc.pressSlot (globalPad (k), true);
    repaint();
}

void MpcPadPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed < 0 || dragStarted || e.getDistanceFromDragStart() < 6 || proc.getPadSlice (globalPad (pressed)) < 0)
        return;
    dragStarted = true;
    proc.pressSlot (globalPad (pressed), false);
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
        proc.pressSlot (globalPad (pressed), false);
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
