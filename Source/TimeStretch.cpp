#include "TimeStretch.h"
#include <rubberband/RubberBandStretcher.h>
#include <vector>

juce::AudioBuffer<float> TimeStretch::process (const juce::AudioBuffer<float>& input, double sampleRate,
                                               double timeRatio, double pitchScale,
                                               const std::function<bool (float)>& progress)
{
    using RB = RubberBand::RubberBandStretcher;
    const int channels = input.getNumChannels();
    const int len = input.getNumSamples();
    if (channels == 0 || len == 0)
        return {};

    if (std::abs (timeRatio - 1.0) < 1.0e-4 && std::abs (pitchScale - 1.0) < 1.0e-4)
        return input;   // nothing to do

    const RB::Options options = RB::OptionProcessOffline
                              | RB::OptionEngineFiner
                              | RB::OptionChannelsTogether
                              | RB::OptionFormantShifted;
    RB rb ((size_t) sampleRate, (size_t) channels, options, timeRatio, pitchScale);
    rb.setExpectedInputDuration ((size_t) len);
    constexpr int block = 4096;
    rb.setMaxProcessSize (block);

    std::vector<const float*> in ((size_t) channels);
    auto feed = [&] (int pos) { for (int ch = 0; ch < channels; ++ch) in[(size_t) ch] = input.getReadPointer (ch, pos); };

    // Pass 1: study the whole sample (offline mode gives the best transients)
    for (int pos = 0; pos < len; pos += block)
    {
        const int n = juce::jmin (block, len - pos);
        feed (pos);
        rb.study (in.data(), (size_t) n, pos + n >= len);
        if (progress && ! progress (0.15f * (float) (pos + n) / (float) len))
            return {};
    }

    const int expectedOut = (int) std::ceil (len * timeRatio) + block;
    juce::AudioBuffer<float> out (channels, expectedOut);
    out.clear();
    int written = 0;
    std::vector<float*> outPtrs ((size_t) channels);
    std::vector<std::vector<float>> scratch ((size_t) channels, std::vector<float> ((size_t) block * 4));

    auto drain = [&]
    {
        int avail;
        while ((avail = (int) rb.available()) > 0)
        {
            const int n = juce::jmin (avail, block * 4);
            for (int ch = 0; ch < channels; ++ch) outPtrs[(size_t) ch] = scratch[(size_t) ch].data();
            const int got = (int) rb.retrieve (outPtrs.data(), (size_t) n);
            if (written + got > out.getNumSamples())
                out.setSize (channels, written + got + block, true, true);
            for (int ch = 0; ch < channels; ++ch)
                out.copyFrom (ch, written, scratch[(size_t) ch].data(), got);
            written += got;
        }
    };

    // Pass 2: process
    for (int pos = 0; pos < len; pos += block)
    {
        const int n = juce::jmin (block, len - pos);
        feed (pos);
        rb.process (in.data(), (size_t) n, pos + n >= len);
        drain();
        if (progress && ! progress (0.15f + 0.85f * (float) (pos + n) / (float) len))
            return {};
    }
    for (int guard = 0; guard < 2000 && rb.available() >= 0; ++guard)
    {
        drain();
        if (rb.available() == 0)
            juce::Thread::sleep (1);
    }

    out.setSize (channels, written, true);
    return out;
}
