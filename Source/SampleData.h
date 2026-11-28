#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>

/** An immutable recorded or loaded sample. Shared between the UI and the voices. */
struct SampleData
{
    juce::AudioBuffer<float> audio;   // 1 or 2 channels
    double sampleRate = 44100.0;
    juce::String name;

    int length() const noexcept { return audio.getNumSamples(); }
    double seconds() const noexcept { return sampleRate > 0 ? length() / sampleRate : 0.0; }
};

using SamplePtr = std::shared_ptr<const SampleData>;
