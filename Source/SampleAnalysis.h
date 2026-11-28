#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>
#include "SampleData.h"

/** Splits the sample into low / mid / high energy so the waveform and pads can be coloured
    by sound: bass = red/magenta, mids = orange/yellow, highs = green/blue. */
class SampleAnalysis
{
public:
    static constexpr int binSize = 128;

    void compute (const SampleData& s);
    bool isEmpty() const { return length == 0; }
    int getLength() const { return length; }

    void minMax (int s0, int s1, float& lo, float& hi) const;
    juce::Colour colourFor (int s0, int s1) const;
    static juce::Colour bandColour (float low, float mid, float high);

private:
    int length = 0;
    std::vector<float> mn, mx, lo, md, hi;
    float norm[3] { 1.0f, 1.0f, 1.0f };
};
