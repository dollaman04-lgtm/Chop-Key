#include "Chopper.h"
#include <algorithm>
#include <cmath>

namespace
{
    float monoAt (const juce::AudioBuffer<float>& a, int i)
    {
        float s = 0.0f;
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            s += a.getSample (ch, i);
        return s / (float) juce::jmax (1, a.getNumChannels());
    }

    void tidy (std::vector<int>& pts, int length)
    {
        std::sort (pts.begin(), pts.end());
        std::vector<int> out;
        out.push_back (0);
        constexpr int minGap = 64;
        for (int p : pts)
            if (p > out.back() + minGap && p < length - minGap)
                out.push_back (p);
        pts.swap (out);
    }
}

int Chopper::snapToZeroCrossing (const juce::AudioBuffer<float>& audio, int position, int searchRadius)
{
    const int len = audio.getNumSamples();
    if (len < 2 || position <= 0)
        return juce::jlimit (0, juce::jmax (0, len - 1), position);

    // Prefer looking backwards first so we never cut off the front of a hit.
    for (int d = 0; d <= searchRadius; ++d)
    {
        for (int sign : { -1, 1 })
        {
            const int i = position + sign * d;
            if (i <= 0 || i >= len)
                continue;
            const float a = monoAt (audio, i - 1), b = monoAt (audio, i);
            if ((a <= 0.0f && b >= 0.0f) || (a >= 0.0f && b <= 0.0f))
                return i;
        }
    }
    return position;
}

std::vector<int> Chopper::grid (const juce::AudioBuffer<float>& audio, int numSlices)
{
    const int len = audio.getNumSamples();
    std::vector<int> pts;
    if (len <= 0)
        return pts;

    numSlices = juce::jlimit (1, 128, numSlices);
    for (int i = 0; i < numSlices; ++i)
    {
        const int raw = (int) ((juce::int64) len * i / numSlices);
        pts.push_back (i == 0 ? 0 : snapToZeroCrossing (audio, raw, 256));
    }
    tidy (pts, len);
    return pts;
}

std::vector<int> Chopper::transients (const juce::AudioBuffer<float>& audio, double sampleRate,
                                      float sensitivity, int maxSlices)
{
    const int len = audio.getNumSamples();
    if (len <= 0)
        return {};

    sampleRate = sampleRate > 0 ? sampleRate : 44100.0;
    const int hop = juce::jmax (32, (int) (sampleRate * 0.005));   // 5 ms frames
    const int win = hop * 2;
    const int numFrames = juce::jmax (1, (len - win) / hop + 1);

    // Energy envelope in dB
    std::vector<float> db ((size_t) numFrames);
    float peakDb = -200.0f;
    for (int f = 0; f < numFrames; ++f)
    {
        const int start = f * hop;
        const int end = juce::jmin (len, start + win);
        double e = 0.0;
        for (int i = start; i < end; ++i)
        {
            const float s = monoAt (audio, i);
            e += (double) s * s;
        }
        e /= juce::jmax (1, end - start);
        db[(size_t) f] = (float) (10.0 * std::log10 (e + 1.0e-12));
        peakDb = juce::jmax (peakDb, db[(size_t) f]);
    }

    // Onset strength: how much louder this frame is than the recent past
    std::vector<float> onset ((size_t) numFrames, 0.0f);
    for (int f = 1; f < numFrames; ++f)
    {
        float past = 0.0f;
        int n = 0;
        for (int k = juce::jmax (0, f - 4); k < f; ++k) { past += db[(size_t) k]; ++n; }
        past /= (float) juce::jmax (1, n);
        if (db[(size_t) f] > peakDb - 45.0f)
            onset[(size_t) f] = juce::jmax (0.0f, db[(size_t) f] - past);
    }

    sensitivity = juce::jlimit (0.0f, 1.0f, sensitivity);
    const float threshold = juce::jmap (sensitivity, 14.0f, 2.5f);         // dB rise needed
    const int minGapFrames = juce::jmax (1, (int) (0.07 * sampleRate / hop)); // 70 ms between chops

    struct Hit { int pos; float strength; };
    std::vector<Hit> hits;
    int lastFrame = -minGapFrames;
    for (int f = 1; f < numFrames - 1; ++f)
    {
        const float o = onset[(size_t) f];
        if (o >= threshold && o >= onset[(size_t) f - 1] && o >= onset[(size_t) f + 1])
        {
            if (f - lastFrame < minGapFrames)
            {
                if (! hits.empty() && o > hits.back().strength)
                    hits.back() = { f, o }, lastFrame = f;
                continue;
            }
            hits.push_back ({ f, o });
            lastFrame = f;
        }
    }

    // Keep the strongest hits if there are too many
    maxSlices = juce::jlimit (1, 128, maxSlices);
    if ((int) hits.size() > maxSlices - 1)
    {
        std::sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.strength > b.strength; });
        hits.resize ((size_t) (maxSlices - 1));
    }

    std::vector<int> pts { 0 };
    for (auto& h : hits)
    {
        // frame start, nudged back a little so the attack is kept
        const int pos = juce::jmax (0, h.pos * hop - hop / 2);
        pts.push_back (snapToZeroCrossing (audio, pos, (int) (sampleRate * 0.002)));
    }
    tidy (pts, len);
    return pts;
}

double Chopper::detectTempo (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    const int len = audio.getNumSamples();
    if (len < sampleRate * 1.5 || sampleRate <= 0)
        return 0.0;

    // Onset envelope at ~200 frames per second
    const int hop = juce::jmax (32, (int) (sampleRate / 200.0));
    const double frameRate = sampleRate / hop;
    const int frames = juce::jmin (len, (int) (sampleRate * 60.0)) / hop;   // first minute is plenty
    std::vector<float> env ((size_t) frames, 0.0f);
    float prev = -100.0f;
    for (int f = 0; f < frames; ++f)
    {
        double e = 0.0;
        for (int i = f * hop; i < juce::jmin (len, (f + 1) * hop); ++i)
        {
            const float s = monoAt (audio, i);
            e += (double) s * s;
        }
        const float db = (float) (10.0 * std::log10 (e / hop + 1.0e-12));
        env[(size_t) f] = juce::jmax (0.0f, db - prev);
        prev = db;
    }
    // remove the local mean so steady parts don't count
    std::vector<float> flux ((size_t) frames, 0.0f);
    for (int f = 0; f < frames; ++f)
    {
        float m = 0.0f; int n = 0;
        for (int k = juce::jmax (0, f - 10); k < juce::jmin (frames, f + 11); ++k) { m += env[(size_t) k]; ++n; }
        flux[(size_t) f] = juce::jmax (0.0f, env[(size_t) f] - m / (float) n);
    }

    // Autocorrelation over 60-190 BPM, gently preferring ~110 BPM
    auto score = [&] (double bpm)
    {
        const double lag = frameRate * 60.0 / bpm;
        const int l0 = (int) lag;
        const float frac = (float) (lag - l0);
        double acc = 0.0;
        for (int f = 0; f + l0 + 1 < frames; ++f)
            acc += flux[(size_t) f] * ((1.0f - frac) * flux[(size_t) f + l0] + frac * flux[(size_t) f + l0 + 1]);
        // reward the half-tempo beat too (bars line up)
        const int l2 = (int) (lag * 2.0);
        double acc2 = 0.0;
        for (int f = 0; f + l2 < frames; ++f)
            acc2 += flux[(size_t) f] * flux[(size_t) f + l2];
        return (acc + 0.5 * acc2) / juce::jmax (1, frames);
    };

    double best = 0.0, bestScore = -1.0;
    for (double bpm = 60.0; bpm <= 190.0; bpm += 0.25)
    {
        const double w = std::exp (-0.5 * std::pow (std::log2 (bpm / 110.0) / 0.9, 2.0));
        const double sc = score (bpm) * w;
        if (sc > bestScore) { bestScore = sc; best = bpm; }
    }
    if (bestScore <= 0.0)
        return 0.0;
    for (double bpm = best - 0.25; bpm <= best + 0.25; bpm += 0.01)   // refine
    {
        const double w = std::exp (-0.5 * std::pow (std::log2 (bpm / 110.0) / 0.9, 2.0));
        const double sc = score (bpm) * w;
        if (sc > bestScore) { bestScore = sc; best = bpm; }
    }

    // A trimmed loop is a whole number of beats long: snap to that if it's close.
    const double seconds = len / sampleRate;
    for (int beats : { 4, 8, 16, 32, 64 })
    {
        const double loopBpm = 60.0 * beats / seconds;
        for (double mult : { 0.5, 1.0, 2.0 })
            if (std::abs (loopBpm * mult - best) / best < 0.03 && loopBpm * mult >= 60.0 && loopBpm * mult <= 190.0)
                return std::round (loopBpm * mult * 100.0) / 100.0;
    }
    return std::round (best * 100.0) / 100.0;
}
