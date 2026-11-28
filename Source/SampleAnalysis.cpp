#include "SampleAnalysis.h"
#include <cmath>

void SampleAnalysis::compute (const SampleData& s)
{
    length = s.length();
    const int bins = (length + binSize - 1) / binSize;
    mn.assign ((size_t) bins, 0.0f);
    mx.assign ((size_t) bins, 0.0f);
    lo.assign ((size_t) bins, 0.0f);
    md.assign ((size_t) bins, 0.0f);
    hi.assign ((size_t) bins, 0.0f);
    if (length == 0)
        return;

    const auto& a = s.audio;
    const float* L = a.getReadPointer (0);
    const float* R = a.getNumChannels() > 1 ? a.getReadPointer (1) : L;
    const double sr = s.sampleRate > 0 ? s.sampleRate : 44100.0;
    const float k1 = 1.0f - (float) std::exp (-2.0 * juce::MathConstants<double>::pi * 220.0 / sr);
    const float k2 = 1.0f - (float) std::exp (-2.0 * juce::MathConstants<double>::pi * 2600.0 / sr);
    float lp1 = 0.0f, lp1b = 0.0f, lp2 = 0.0f;
    double tot[3] {};

    for (int b = 0; b < bins; ++b)
    {
        float bmn = 0.0f, bmx = 0.0f, el = 0.0f, em = 0.0f, eh = 0.0f;
        const int end = juce::jmin (length, (b + 1) * binSize);
        for (int i = b * binSize; i < end; ++i)
        {
            const float l = L[i], r = R[i];
            bmn = juce::jmin (bmn, l, r);
            bmx = juce::jmax (bmx, l, r);
            const float x = 0.5f * (l + r);
            lp1 += k1 * (x - lp1);
            lp1b += k1 * (lp1 - lp1b);     // 2-pole for a cleaner bass band
            lp2 += k2 * (x - lp2);
            const float bass = lp1b, mid = lp2 - lp1b, high = x - lp2;
            el += bass * bass; em += mid * mid; eh += high * high;
        }
        mn[(size_t) b] = bmn; mx[(size_t) b] = bmx;
        lo[(size_t) b] = el; md[(size_t) b] = em; hi[(size_t) b] = eh;
        tot[0] += el; tot[1] += em; tot[2] += eh;
    }
    // Normalise each band to this sample so colours spread nicely across red..blue
    for (int k = 0; k < 3; ++k)
        norm[k] = (float) (1.0 / juce::jmax (1.0e-12, tot[k] / bins));
}

void SampleAnalysis::minMax (int s0, int s1, float& outLo, float& outHi) const
{
    outLo = outHi = 0.0f;
    if (length == 0) return;
    const int b0 = juce::jlimit (0, (int) mn.size() - 1, s0 / binSize);
    const int b1 = juce::jlimit (b0, (int) mn.size() - 1, (juce::jmax (s0 + 1, s1) - 1) / binSize);
    for (int b = b0; b <= b1; ++b)
    {
        outLo = juce::jmin (outLo, mn[(size_t) b]);
        outHi = juce::jmax (outHi, mx[(size_t) b]);
    }
}

juce::Colour SampleAnalysis::bandColour (float low, float mid, float high)
{
    const float sum = low + mid + high + 1.0e-9f;
    // 0 = all bass, 0.5 = all mids, 1 = all highs
    const float c = (0.5f * mid + high) / sum;
    float hue;
    if (c < 0.5f) hue = juce::jmap (c, 0.0f, 0.5f, -0.07f, 0.13f);   // magenta/red -> orange/yellow
    else          hue = juce::jmap (c, 0.5f, 1.0f, 0.13f, 0.60f);    // yellow -> green -> blue
    if (hue < 0.0f) hue += 1.0f;
    return juce::Colour::fromHSV (hue, 0.86f, 0.97f, 1.0f);
}

juce::Colour SampleAnalysis::colourFor (int s0, int s1) const
{
    if (length == 0) return juce::Colours::grey;
    const int b0 = juce::jlimit (0, (int) lo.size() - 1, s0 / binSize);
    const int b1 = juce::jlimit (b0, (int) lo.size() - 1, (juce::jmax (s0 + 1, s1) - 1) / binSize);
    double l = 0, m = 0, h = 0;
    for (int b = b0; b <= b1; ++b) { l += lo[(size_t) b]; m += md[(size_t) b]; h += hi[(size_t) b]; }
    return bandColour ((float) l * norm[0], (float) m * norm[1], (float) h * norm[2]);
}
