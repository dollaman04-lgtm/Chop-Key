#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace Theme
{
    const juce::Colour bg        { 0xff161616 };
    const juce::Colour panel     { 0xff222222 };
    const juce::Colour panel2    { 0xff2b2b2b };
    const juce::Colour edge      { 0xff383838 };
    const juce::Colour screen    { 0xff050505 };
    const juce::Colour gold      { 0xfff6b93b };   // highlight / selected
    const juce::Colour text      { 0xffe8e8e8 };
    const juce::Colour textDim   { 0xff8c8c8c };
    const juce::Colour rec       { 0xffff4747 };
    const juce::Colour padEmpty  { 0xff2a2a2a };

    // legacy names used by older parts
    const juce::Colour accent    = gold;
    const juce::Colour accent2   = gold;
    const juce::Colour panelEdge = edge;
    const juce::Colour screenDim { 0xff101010 };
}

/** Square button that draws a small icon (used for view toggles and transport). */
class IconButton : public juce::Button
{
public:
    enum class Icon { Play, Stop, ChopPads, MpcPads, Piano, Gear, Reverse, Record };

    IconButton (const juce::String& name, Icon i) : juce::Button (name), icon (i) {}
    void setIcon (Icon i) { icon = i; repaint(); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const bool on = getToggleState();
        auto bgc = on ? Theme::gold : Theme::panel2;
        if (down) bgc = bgc.brighter (0.15f);
        else if (over) bgc = bgc.brighter (0.07f);
        g.setColour (bgc);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (on ? Theme::gold.brighter (0.3f) : Theme::edge.brighter (0.2f));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);

        const auto ink = on ? juce::Colour (0xff1a1a1a) : (isEnabled() ? Theme::text : Theme::textDim);
        g.setColour (ink);
        auto c = r.reduced (r.getHeight() * 0.24f);
        juce::Path p;
        switch (icon)
        {
            case Icon::Play:
                p.addTriangle (c.getX() + c.getWidth() * 0.2f, c.getY(), c.getX() + c.getWidth() * 0.2f, c.getBottom(), c.getRight(), c.getCentreY());
                g.fillPath (p);
                break;
            case Icon::Stop:
                g.fillRect (c.reduced (c.getWidth() * 0.1f));
                break;
            case Icon::Record:
                g.setColour (on ? juce::Colour (0xff1a1a1a) : Theme::rec);
                g.fillEllipse (c.reduced (c.getWidth() * 0.08f));
                break;
            case Icon::Reverse:
                p.addTriangle (c.getRight() - c.getWidth() * 0.15f, c.getY(), c.getRight() - c.getWidth() * 0.15f, c.getBottom(), c.getX(), c.getCentreY());
                g.fillPath (p);
                break;
            case Icon::ChopPads:
                for (int y = 0; y < 3; ++y)
                    for (int x = 0; x < 4; ++x)
                        g.fillRect (c.getX() + x * c.getWidth() / 4.0f + 1, c.getY() + y * c.getHeight() / 3.0f + 1,
                                    c.getWidth() / 4.0f - 2, c.getHeight() / 3.0f - 2);
                break;
            case Icon::MpcPads:
                for (int y = 0; y < 4; ++y)
                    for (int x = 0; x < 4; ++x)
                        g.fillRoundedRectangle (c.getX() + x * c.getWidth() / 4.0f + 1, c.getY() + y * c.getHeight() / 4.0f + 1,
                                                c.getWidth() / 4.0f - 2, c.getHeight() / 4.0f - 2, 1.0f);
                break;
            case Icon::Piano:
            {
                g.drawRect (c, 1.2f);
                for (int k = 1; k < 5; ++k)
                    g.drawVerticalLine ((int) (c.getX() + k * c.getWidth() / 5.0f), c.getY(), c.getBottom());
                for (int k : { 1, 2, 4 })
                    g.fillRect (c.getX() + k * c.getWidth() / 5.0f - c.getWidth() * 0.06f, c.getY(), c.getWidth() * 0.12f, c.getHeight() * 0.58f);
                break;
            }
            case Icon::Gear:
            {
                const auto cc = c.getCentre();
                const float R = c.getWidth() * 0.5f, r0 = R * 0.62f;
                for (int t = 0; t < 8; ++t)
                {
                    const float a = t * juce::MathConstants<float>::twoPi / 8.0f;
                    juce::Path tooth;
                    tooth.addRectangle (-R * 0.16f, -R, R * 0.32f, R * 0.5f);
                    g.fillPath (tooth, juce::AffineTransform::rotation (a).translated (cc));
                }
                g.fillEllipse (cc.x - r0, cc.y - r0, r0 * 2, r0 * 2);
                g.setColour (on ? Theme::gold : Theme::panel2);
                g.fillEllipse (cc.x - r0 * 0.45f, cc.y - r0 * 0.45f, r0 * 0.9f, r0 * 0.9f);
                break;
            }
        }
    }

private:
    Icon icon;
};

class ChopKeyLookAndFeel : public juce::LookAndFeel_V4
{
public:
    ChopKeyLookAndFeel()
    {
        setColour (juce::ResizableWindow::backgroundColourId, Theme::bg);
        setColour (juce::Label::textColourId, Theme::text);
        setColour (juce::Slider::textBoxTextColourId, Theme::text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::trackColourId, Theme::gold);
        setColour (juce::Slider::backgroundColourId, Theme::panel2);
        setColour (juce::Slider::thumbColourId, Theme::gold);
        setColour (juce::TextButton::buttonColourId, Theme::panel2);
        setColour (juce::TextButton::buttonOnColourId, Theme::gold);
        setColour (juce::TextButton::textColourOffId, Theme::text);
        setColour (juce::TextButton::textColourOnId, juce::Colour (0xff1a1a1a));
        setColour (juce::ComboBox::backgroundColourId, Theme::panel2);
        setColour (juce::ComboBox::outlineColourId, Theme::edge);
        setColour (juce::ComboBox::textColourId, Theme::text);
        setColour (juce::ComboBox::arrowColourId, Theme::gold);
        setColour (juce::PopupMenu::backgroundColourId, Theme::panel);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Theme::gold.darker (0.3f));
        setColour (juce::ToggleButton::textColourId, Theme::text);
        setColour (juce::ToggleButton::tickColourId, Theme::gold);
        setColour (juce::ToggleButton::tickDisabledColourId, Theme::textDim);
        setColour (juce::TextEditor::backgroundColourId, Theme::screen);
        setColour (juce::TextEditor::textColourId, Theme::text);
        setColour (juce::TextEditor::highlightColourId, Theme::gold.withAlpha (0.4f));
        setColour (juce::Label::textWhenEditingColourId, Theme::text);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (2.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        const float track = juce::jmax (2.5f, radius * 0.12f);

        juce::Path bgArc;
        bgArc.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, endAngle, true);
        g.setColour (Theme::edge);
        g.strokePath (bgArc, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
        juce::Path valArc;
        valArc.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f,
                              juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (s.isEnabled() ? Theme::gold : Theme::textDim);
        g.strokePath (valArc, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float knobR = radius - track * 2.2f;
        juce::ColourGradient grad (juce::Colour (0xff3a3a3a), centre.x, centre.y - knobR,
                                   juce::Colour (0xff141414), centre.x, centre.y + knobR, false);
        g.setGradientFill (grad);
        g.fillEllipse (centre.x - knobR, centre.y - knobR, knobR * 2, knobR * 2);
        g.setColour (juce::Colours::black);
        g.drawEllipse (centre.x - knobR, centre.y - knobR, knobR * 2, knobR * 2, 1.0f);
        juce::Path pointer;
        pointer.addRoundedRectangle (-1.6f, -knobR, 3.2f, knobR * 0.6f, 1.5f);
        g.setColour (s.isEnabled() ? Theme::gold : Theme::textDim);
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bgColour,
                               bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : bgColour;
        if (! b.isEnabled()) c = c.withMultipliedAlpha (0.5f);
        if (down) c = c.brighter (0.2f);
        else if (highlighted) c = c.brighter (0.08f);
        g.setColour (c);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (Theme::edge.brighter (0.25f));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override
    {
        return juce::Font (juce::FontOptions (juce::jmin (13.0f, h * 0.48f)).withStyle ("Bold"));
    }

    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearBar)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s);
            return;
        }
        auto r = juce::Rectangle<int> (x, y, w, h).toFloat();
        g.setColour (Theme::panel2);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (Theme::gold.withAlpha (0.75f));
        g.fillRoundedRectangle (r.withRight (pos), 4.0f);
        g.setColour (Theme::edge.brighter (0.2f));
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    }
};
