#include "SamplerEngine.h"
#include <cmath>

//==============================================================================
void SliceVoice::prepare (double sampleRate, int maxBlockSize)
{
    adsr.setSampleRate (sampleRate);
    juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) juce::jmax (1, maxBlockSize), 2 };
    filter.prepare (spec);
    filter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
}

juce::ADSR::Parameters SliceVoice::currentEnvelope() const
{
    if (isPreview())
        return { 0.002f, 0.1f, 1.0f, 0.02f };
    return { params.attack->load() * 0.001f,
             params.decay->load() * 0.001f,
             params.sustain->load(),
             params.release->load() * 0.001f };
}

void SliceVoice::startNote (int midiNote, float velocity, juce::SynthesiserSound* s, int pitchWheel)
{
    sound = dynamic_cast<SliceSound*> (s);
    if (sound == nullptr || sound->sample == nullptr || sound->end <= sound->start)
    {
        sound = nullptr;
        clearCurrentNote();
        return;
    }

    note = midiNote;
    const bool preview = isPreview();
    const float velAmt = preview ? 0.0f : params.velocity->load();
    velGain = (1.0f - velAmt) + velAmt * velocity;

    reverse = ! preview && params.reverse->load() > 0.5f;
    oneShot = ! preview && params.oneShot->load() > 0.5f;
    looping = ! preview && params.loop->load() > 0.5f;

    position = reverse ? (double) (sound->end - 1) : (double) sound->start;
    pitchWheelMoved (pitchWheel);

    choking = false;
    chokeGain = 1.0f;
    filter.reset();
    adsr.setParameters (currentEnvelope());
    adsr.reset();
    adsr.noteOn();

    voiceId = params.voiceCounter.fetch_add (1) + 1;
    params.latestVoice.store (voiceId);
}

void SliceVoice::stopNote (float, bool allowTailOff)
{
    if (! allowTailOff)
    {
        finish();
        return;
    }
    // One-shot chops keep playing to the end after you let go (like MPC pads).
    if (oneShot && ! looping)
        return;
    adsr.noteOff();
}

void SliceVoice::choke()
{
    if (! isVoiceActive() || isPreview())
        return;
    choking = true;
    chokeGain = 1.0f;
    chokeStep = 1.0f / (float) juce::jmax (1.0, getSampleRate() * 0.004);   // 4 ms fade
}

void SliceVoice::pitchWheelMoved (int value)
{
    bend = (float) (value - 8192) / 8192.0f;
}

void SliceVoice::finish()
{
    if (voiceId != 0 && params.latestVoice.load() == voiceId)
        params.playPosition.store (-1.0);
    if (isPreview())
        params.previewPosition.store (-1.0);
    adsr.reset();
    sound = nullptr;
    choking = false;
    voiceId = 0;
    clearCurrentNote();
}

float SliceVoice::interpolate (const float* d, double pos, int start, int end) noexcept
{
    const int i = (int) std::floor (pos);
    const float f = (float) (pos - i);
    auto at = [&] (int k) { return d[juce::jlimit (start, end - 1, k)]; };
    const float xm1 = at (i - 1), x0 = at (i), x1 = at (i + 1), x2 = at (i + 2);
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

void SliceVoice::renderNextBlock (juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    if (sound == nullptr || ! isVoiceActive())
        return;

    const auto& data = *sound->sample;
    const auto& audio = data.audio;
    const float* left = audio.getReadPointer (0);
    const float* right = audio.getNumChannels() > 1 ? audio.getReadPointer (1) : left;
    const int s0 = sound->start, s1 = sound->end;
    const double span = (double) (s1 - s0);
    const bool preview = isPreview();

    adsr.setParameters (currentEnvelope());

    double semis = (note - sound->root) + sound->tune;
    if (! preview)
        semis += params.tune->load() + params.fine->load() * 0.01 + bend * params.bendRange->load();
    const double increment = std::pow (2.0, semis / 12.0) * data.sampleRate / getSampleRate();

    // Bipolar filter: left = low-pass, right = high-pass, middle = open
    const float f = preview ? 0.0f : params.filter->load();
    const bool filterOn = std::abs (f) > 1.0f;
    if (filterOn)
    {
        const float maxHz = (float) (getSampleRate() * 0.45);
        const float amount = std::abs (f) / 100.0f;
        float hz;
        if (f < 0)
        {
            filter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
            hz = 20000.0f * std::pow (2.0f, -amount * 9.5f);
        }
        else
        {
            filter.setType (juce::dsp::StateVariableTPTFilterType::highpass);
            hz = 20.0f * std::pow (2.0f, amount * 9.0f);
        }
        filter.setCutoffFrequency (juce::jlimit (20.0f, maxHz, hz));
        filter.setResonance (juce::jlimit (0.3f, 12.0f, params.reso->load()));
    }

    const int outChannels = out.getNumChannels();
    constexpr double edgeFade = 48.0;

    for (int n = 0; n < numSamples; ++n)
    {
        if (reverse ? position < s0 : position >= s1)
        {
            if (looping && span > 1.0)
                position += reverse ? span : -span;
            else
            {
                finish();
                return;
            }
        }

        float l = interpolate (left, position, s0, s1);
        float r = (right == left) ? l : interpolate (right, position, s0, s1);

        if (filterOn)
        {
            l = filter.processSample (0, l);
            r = filter.processSample (1, r);
        }

        float gain = adsr.getNextSample() * velGain;

        if (! looping)
        {
            const double remaining = (reverse ? position - s0 : s1 - position) / juce::jmax (1.0e-6, increment);
            if (remaining < edgeFade)
                gain *= (float) juce::jmax (0.0, remaining / edgeFade);
        }

        if (choking)
        {
            chokeGain -= chokeStep;
            if (chokeGain <= 0.0f)
            {
                finish();
                return;
            }
            gain *= chokeGain;
        }

        out.addSample (0, startSample + n, l * gain);
        if (outChannels > 1)
            out.addSample (1, startSample + n, r * gain);

        position += reverse ? -increment : increment;

        if (! adsr.isActive())
        {
            finish();
            return;
        }
    }

    if (params.latestVoice.load() == voiceId)
        params.playPosition.store (position);
    if (preview)
        params.previewPosition.store (position);
}

//==============================================================================
void ChopSynth::replaceSounds (const juce::ReferenceCountedArray<juce::SynthesiserSound>& newSounds)
{
    const juce::ScopedLock sl (lock);
    sounds.clear();
    sounds.addArray (newSounds);
}

void ChopSynth::noteOn (int midiChannel, int midiNoteNumber, float velocity)
{
    {
        const juce::ScopedLock sl (lock);
        if (midiChannel != Channels::preview && params.choke->load() > 0.5f)
            for (auto* v : voices)
                if (v->isVoiceActive())
                    static_cast<SliceVoice*> (v)->choke();
    }
    juce::Synthesiser::noteOn (midiChannel, midiNoteNumber, velocity);
}

bool ChopSynth::isPreviewPlaying()
{
    const juce::ScopedLock sl (lock);
    for (auto* v : voices)
        if (v->isVoiceActive() && static_cast<SliceVoice*> (v)->isPreview())
            return true;
    return false;
}
