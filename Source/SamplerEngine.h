#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include "SampleData.h"

/** MIDI channels used internally by the on-screen pads and the sample preview. */
namespace Channels
{
    constexpr int preview  = 15;   // PLAY button: whole sample
    constexpr int audition = 16;   // on-screen pads: note number = chop number
}

/** Live parameter values the voices read (pointers into the plugin's parameter tree). */
struct EngineParams
{
    std::atomic<float>* attack   = nullptr;   // ms
    std::atomic<float>* decay    = nullptr;   // ms
    std::atomic<float>* sustain  = nullptr;   // 0..1
    std::atomic<float>* release  = nullptr;   // ms
    std::atomic<float>* filter   = nullptr;   // -100 (low-pass) .. 0 (open) .. +100 (high-pass)
    std::atomic<float>* reso     = nullptr;   // Q
    std::atomic<float>* tune     = nullptr;   // semitones (resample, changes speed)
    std::atomic<float>* fine     = nullptr;   // cents
    std::atomic<float>* velocity = nullptr;   // 0..1 sensitivity
    std::atomic<float>* reverse  = nullptr;   // bool
    std::atomic<float>* oneShot  = nullptr;   // bool
    std::atomic<float>* loop     = nullptr;   // bool
    std::atomic<float>* choke    = nullptr;   // bool (mono)
    std::atomic<float>* bendRange = nullptr;  // semitones

    // Playhead for the screen (position in the played sample, -1 = nothing playing)
    std::atomic<int> voiceCounter { 0 };
    std::atomic<int> latestVoice { 0 };
    std::atomic<double> playPosition { -1.0 };
    std::atomic<double> previewPosition { -1.0 };   // where the PLAY button's playback is (played samples)
};

/** One chop of the sample mapped to a range of keys. */
class SliceSound : public juce::SynthesiserSound
{
public:
    enum class Kind { Normal, Audition, Preview };

    SliceSound (SamplePtr s, int startSample, int endSample, int lowNote, int highNote,
                int rootNote, float tuneSemis, int sliceIndex, Kind k = Kind::Normal)
        : sample (std::move (s)), start (startSample), end (endSample),
          low (lowNote), high (highNote), root (rootNote), tune (tuneSemis), index (sliceIndex), kind (k) {}

    bool appliesToNote (int note) override    { return note >= low && note <= high; }
    bool appliesToChannel (int ch) override
    {
        switch (kind)
        {
            case Kind::Preview:  return ch == Channels::preview;
            case Kind::Audition: return ch == Channels::audition;
            default:             return ch != Channels::preview && ch != Channels::audition;
        }
    }

    const SamplePtr sample;
    const int start, end, low, high, root;
    const float tune;
    const int index;
    const Kind kind;
};

/** Plays a chop: pitch from the key, envelope, filter. */
class SliceVoice : public juce::SynthesiserVoice
{
public:
    explicit SliceVoice (EngineParams& p) : params (p) {}

    void prepare (double sampleRate, int maxBlockSize);
    void choke();

    bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<SliceSound*> (s) != nullptr; }
    void startNote (int midiNote, float velocity, juce::SynthesiserSound*, int pitchWheel) override;
    void stopNote (float velocity, bool allowTailOff) override;
    void pitchWheelMoved (int value) override;
    void controllerMoved (int, int) override {}
    using juce::SynthesiserVoice::renderNextBlock;
    void renderNextBlock (juce::AudioBuffer<float>&, int startSample, int numSamples) override;

    bool isPreview() const { return sound != nullptr && sound->kind == SliceSound::Kind::Preview; }

private:
    void finish();
    juce::ADSR::Parameters currentEnvelope() const;
    static float interpolate (const float* data, double pos, int start, int end) noexcept;

    EngineParams& params;
    SliceSound* sound = nullptr;   // kept alive by SynthesiserVoice's own reference
    juce::ADSR adsr;
    juce::dsp::StateVariableTPTFilter<float> filter;

    double position = 0.0;
    int note = 60, voiceId = 0;
    float velGain = 1.0f;
    float bend = 0.0f;            // -1..1
    bool reverse = false, oneShot = true, looping = false;
    bool choking = false;
    float chokeGain = 1.0f, chokeStep = 0.0f;
};

/** Synth that can swap its whole set of chops in one go and supports choke (mono). */
class ChopSynth : public juce::Synthesiser
{
public:
    explicit ChopSynth (const EngineParams& p) : params (p) {}

    void replaceSounds (const juce::ReferenceCountedArray<juce::SynthesiserSound>& newSounds);
    void noteOn (int midiChannel, int midiNoteNumber, float velocity) override;
    bool isPreviewPlaying();

private:
    const EngineParams& params;
};
