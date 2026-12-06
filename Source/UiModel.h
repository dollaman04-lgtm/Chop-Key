#pragma once

#include "SampleAnalysis.h"
#include "PluginProcessor.h"
#include "Theme.h"

/** What the screens share: the analysed sample and a colour per chop. */
struct UiModel
{
    explicit UiModel (ChopKeyProcessor& p) : proc (p) {}

    /** Re-reads the sample / chops. Returns true if the sample itself changed. */
    bool refresh()
    {
        auto s = proc.getSample();
        const bool changed = s != shown;
        if (changed)
        {
            shown = s;
            analysis = {};
            if (s != nullptr)
                analysis.compute (*s);
        }
        points = proc.getSlicePoints();
        colours.clear();
        for (size_t i = 0; i < points.size(); ++i)
        {
            const int end = i + 1 < points.size() ? points[i + 1] : (shown ? shown->length() : 0);
            colours.push_back (analysis.colourFor (points[i], end));
        }
        return changed;
    }

    juce::Colour chopColour (int i) const
    {
        return juce::isPositiveAndBelow (i, (int) colours.size()) ? colours[(size_t) i] : Theme::padEmpty;
    }

    ChopKeyProcessor& proc;
    SamplePtr shown;
    SampleAnalysis analysis;
    std::vector<int> points;
    std::vector<juce::Colour> colours;

    int flashSlice = -1;
    int flashSlot = -1;          // the pad slot that was just hit (MIDI, MPC pads or screen)
    float flashAmount = 0.0f;
};
