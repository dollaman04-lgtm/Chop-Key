#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>

/** High-quality offline tempo / key change (Rubber Band). */
namespace TimeStretch
{
    /** timeRatio: output length / input length (0.5 = twice as fast).
        pitchScale: 1.0 = same key, 2^(semis/12) to shift key.
        progress gets 0..1 and returns false to cancel. Returns an empty buffer if cancelled. */
    juce::AudioBuffer<float> process (const juce::AudioBuffer<float>& input, double sampleRate,
                                      double timeRatio, double pitchScale,
                                      const std::function<bool (float)>& progress);
}
