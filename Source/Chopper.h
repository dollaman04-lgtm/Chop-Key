#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

/** Works out where to cut a sample into chops. Every result starts with 0 and is sorted. */
namespace Chopper
{
    /** Equal-length chops (like slicing a loop to the grid). */
    std::vector<int> grid (const juce::AudioBuffer<float>& audio, int numSlices);

    /** Cuts at each hit / attack it finds (like the Triton's Time Slice).
        sensitivity 0..1 (higher = more chops). */
    std::vector<int> transients (const juce::AudioBuffer<float>& audio, double sampleRate,
                                 float sensitivity, int maxSlices);

    /** Estimates the tempo of a beat or loop in BPM (0 if it can't tell). */
    double detectTempo (const juce::AudioBuffer<float>& audio, double sampleRate);

    /** Moves a cut to the nearest zero crossing so chops don't click. */
    int snapToZeroCrossing (const juce::AudioBuffer<float>& audio, int position, int searchRadius);
}
