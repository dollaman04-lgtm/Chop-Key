#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Chopper.h"
#include "TimeStretch.h"
#include <algorithm>

namespace ID
{
    static const char* mode       = "mode";
    static const char* baseNote   = "baseNote";
    static const char* zoneWidth  = "zoneWidth";
    static const char* rootNote   = "rootNote";
    static const char* chopMethod = "chopMethod";
    static const char* numSlices  = "numSlices";
    static const char* sens       = "sensitivity";
    static const char* threshold  = "threshold";
    static const char* monitor    = "monitor";
    static const char* gain       = "gain";
    static const char* stretch    = "stretch";
    static const char* keyShift   = "keyShift";
    static const char* sync       = "sync";
    static const char* padBank    = "padBank";
    static const char* stemParams[] = { "stemVocals", "stemDrums", "stemBass", "stemOther" };
}

juce::String ChopKeyProcessor::noteName (int note)
{
    // Akai / Yamaha naming: middle C (60) = C3
    return juce::MidiMessage::getMidiNoteName (juce::jlimit (0, 127, note), true, true, 3);
}

juce::AudioProcessorValueTreeState::ParameterLayout ChopKeyProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto skewed = [] (float min, float max, float centre)
    {
        NormalisableRange<float> r (min, max);
        r.setSkewForCentre (centre);
        return r;
    };
    using Attr = AudioParameterFloatAttributes;
    auto fmt = [] (std::function<String (float)> f) { return Attr().withStringFromValueFunction ([f] (float v, int) { return f (v); }); };
    auto timeText = [] (float v)
    {
        if (v >= 1000.0f) return String (v / 1000.0f, 2) + " s";
        if (v < 10.0f)    return String (v, 1) + " ms";
        return String (roundToInt (v)) + " ms";
    };
    auto pct = [] (float v) { return String (roundToInt (v * 100.0f)) + "%"; };
    auto signedInt = [] (const String& unit) { return [unit] (float v) { return (v > 0 ? "+" : "") + String (roundToInt (v)) + unit; }; };
    auto db = [] (float v) { return String (v, 1) + " dB"; };
    auto noteAttr = AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return noteName (v); });

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ID::mode, 1 }, "Key Mode",
                                                        StringArray { "Pads + Keys", "Zones", "Chromatic" }, 0));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ID::baseNote, 1 }, "Pad A01 Note", 0, 127, 36, noteAttr));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ID::zoneWidth, 1 }, "Keys per Chop", 2, 24, 5));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ID::rootNote, 1 }, "Root Key", 0, 127, 60, noteAttr));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ID::chopMethod, 1 }, "Chop By",
                                                        StringArray { "Hits", "Grid" }, 0));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ID::numSlices, 1 }, "Chops", 2, maxChops, 16));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ID::sens, 1 }, "Sensitivity",
                                                       NormalisableRange<float> (0.0f, 1.0f), 0.5f, fmt (pct)));

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "attack", 1 }, "Attack", skewed (0.0f, 5000.0f, 100.0f), 1.0f, fmt (timeText)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "decay", 1 }, "Decay", skewed (1.0f, 5000.0f, 300.0f), 300.0f, fmt (timeText)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "sustain", 1 }, "Sustain", NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release", skewed (1.0f, 5000.0f, 200.0f), 40.0f, fmt (timeText)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "filter", 1 }, "Filter", NormalisableRange<float> (-100.0f, 100.0f, 0.5f), 0.0f,
                                                       fmt ([] (float v) { return std::abs (v) <= 1.0f ? String ("Off")
                                                                                 : (v < 0 ? "LP " : "HP ") + String (roundToInt (std::abs (v))); })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "resonance", 1 }, "Resonance", skewed (0.5f, 10.0f, 1.5f), 0.707f,
                                                       fmt ([] (float v) { return String (v, 2); })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "tune", 1 }, "Tune", NormalisableRange<float> (-24.0f, 24.0f, 1.0f), 0.0f, fmt (signedInt (" st"))));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "fine", 1 }, "Fine", NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f, fmt (signedInt (" ct"))));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "velocity", 1 }, "Velocity", NormalisableRange<float> (0.0f, 1.0f), 0.7f, fmt (pct)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "bendRange", 1 }, "Bend Range", NormalisableRange<float> (0.0f, 24.0f, 1.0f), 2.0f,
                                                       fmt ([] (float v) { return String (roundToInt (v)) + " st"; })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ID::gain, 1 }, "Level", NormalisableRange<float> (-36.0f, 12.0f, 0.1f), 0.0f, fmt (db)));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "reverse", 1 }, "Reverse", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "oneShot", 1 }, "One Shot", true));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "loop", 1 }, "Loop", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "choke", 1 }, "Mono", false));

    // Tempo / key (rendered offline, so tempo changes keep the pitch and key changes keep the tempo)
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ID::stretch, 1 }, "Time Stretch",
                                                       NormalisableRange<float> (-50.0f, 100.0f, 1.0f), 0.0f, fmt (signedInt ("%"))));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ID::keyShift, 1 }, "Key Shift", -12, 12, 0,
                                                     AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int)
                                                         { return (v > 0 ? "+" : "") + String (v); })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ID::sync, 1 }, "Sync To Host", false));

    const char* stemNames[] = { "Vocals", "Drums", "Bass", "Melody" };
    for (int i = 0; i < 4; ++i)
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { ID::stemParams[i], 1 }, String (stemNames[i]) + " Stem", true));

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ID::padBank, 1 }, "Pad Bank",
                                                        StringArray { "A", "B", "C", "D", "E", "F", "G", "H" }, 0));

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ID::threshold, 1 }, "Rec Threshold",
                                                       NormalisableRange<float> (-70.0f, 0.0f, 0.5f), -45.0f, fmt (db)));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ID::monitor, 1 }, "Monitor Input", true));
    return layout;
}

//==============================================================================
static const char* listenedParams[] = { ID::mode, ID::baseNote, ID::zoneWidth, ID::rootNote, ID::padBank,
                                        ID::stretch, ID::keyShift, ID::sync,
                                        "stemVocals", "stemDrums", "stemBass", "stemOther" };

ChopKeyProcessor::ChopKeyProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Sample In", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Params", createLayout())
{
    auto raw = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    engineParams.attack = raw ("attack");
    engineParams.decay = raw ("decay");
    engineParams.sustain = raw ("sustain");
    engineParams.release = raw ("release");
    engineParams.filter = raw ("filter");
    engineParams.reso = raw ("resonance");
    engineParams.tune = raw ("tune");
    engineParams.fine = raw ("fine");
    engineParams.velocity = raw ("velocity");
    engineParams.reverse = raw ("reverse");
    engineParams.oneShot = raw ("oneShot");
    engineParams.loop = raw ("loop");
    engineParams.choke = raw ("choke");
    engineParams.bendRange = raw ("bendRange");

    for (auto& n : noteToSlice) n.store (-1);
    for (auto& n : slotChop) n.store (-1);
    padSlice.fill (-1);

    for (int i = 0; i < 48; ++i)
        synth.addVoice (new SliceVoice (engineParams));
    synth.setNoteStealingEnabled (true);

    formatManager.registerBasicFormats();

    for (auto* id : listenedParams)
        apvts.addParameterListener (id, this);

    renderer.startThread();
    startTimerHz (30);
}

ChopKeyProcessor::~ChopKeyProcessor()
{
    stopTimer();
    separator.cancel();
    renderer.signalThreadShouldExit();
    renderer.wake.signal();
    renderer.stopThread (10000);
    for (auto* id : listenedParams)
        apvts.removeParameterListener (id, this);
}

bool ChopKeyProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    const auto in = layouts.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

bool ChopKeyProcessor::hasInputBus() const
{
    return getBusCount (true) > 0 && getBus (true, 0)->isEnabled() && getChannelCountOfBus (true, 0) > 0;
}

void ChopKeyProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    hostRate.store (sampleRate);
    synth.setCurrentPlaybackSampleRate (sampleRate);
    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* v = dynamic_cast<SliceVoice*> (synth.getVoice (i)))
            v->prepare (sampleRate, samplesPerBlock);

    inputCopy.setSize (2, juce::jmax (1, samplesPerBlock));
    filteredMidi.ensureSize (4096);
    outGain.reset (sampleRate, 0.02);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (param (ID::gain)));

    if (recState.load() == RecState::Armed || recState.load() == RecState::Recording)
        recState.store (RecState::Idle);
    keyboardState.reset();
}

//==============================================================================
void ChopKeyProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const bool input = hasInputBus();
    const int inChannels = input ? getChannelCountOfBus (true, 0) : 0;

    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
                hostBpm.store (*bpm);

    // The input and output share channels, so grab the input before we write anything.
    if (inputCopy.getNumSamples() < n)
        inputCopy.setSize (2, n, false, false, true);
    for (int ch = 0; ch < 2; ++ch)
    {
        if (inChannels > 0)
            inputCopy.copyFrom (ch, 0, buffer, juce::jmin (ch, inChannels - 1), 0, n);
        else
            inputCopy.clear (ch, 0, n);
    }

    float peak = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        peak = juce::jmax (peak, inputCopy.getMagnitude (ch, 0, n));
    inputLevel.store (juce::jmax (peak, inputLevel.load() * 0.85f));

    handleRecording (inputCopy, n, inChannels > 0);

    keyboardState.processNextMidiBuffer (midi, 0, n, true);

    // Pads + Keys: a key / pad whose slot is empty doesn't play, it chops the sample
    // at the playhead (or starts playback if nothing is playing yet).
    const bool padsMode = paramInt (ID::mode) == ModeSlice;
    const int firstNote = paramInt (ID::baseNote);
    bool consumed = false;
    filteredMidi.clear();
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        const int ch = msg.getChannel();
        if (msg.isNoteOn() && ch != Channels::preview && ch != Channels::audition && padsMode)
        {
            const int slot = msg.getNoteNumber() - firstNote;
            if (juce::isPositiveAndBelow (slot, numPads))
            {
                lastSlot.store (slot);
                triggerCount.fetch_add (1);
                if (slotChop[(size_t) slot].load() < 0)
                {
                    int start1, size1, start2, size2;
                    tapFifo.prepareToWrite (1, start1, size1, start2, size2);
                    if (size1 > 0)
                        tapBuffer[(size_t) start1] = { slot, engineParams.previewPosition.load() };
                    tapFifo.finishedWrite (size1 + size2);
                    consumed = true;
                    continue;   // no sound: it's a chop, not a hit
                }
                const int s = slotChop[(size_t) slot].load();
                if (s >= 0) lastSlice.store (s);
            }
        }
        else if (msg.isNoteOn())
        {
            int s = -1;
            if (ch == Channels::audition)     s = msg.getNoteNumber();
            else if (ch != Channels::preview) s = getSliceForNote (msg.getNoteNumber());
            if (s >= 0)
            {
                lastSlice.store (s);
                triggerCount.fetch_add (1);
            }
        }
        filteredMidi.addEvent (msg, m.samplePosition);
    }
    if (consumed)
        midi.swapWith (filteredMidi);

    buffer.clear();
    synth.renderNextBlock (buffer, midi, 0, n);

    outGain.setTargetValue (juce::Decibels::decibelsToGain (param (ID::gain)));
    if (outGain.isSmoothing())
    {
        for (int i = 0; i < n; ++i)
        {
            const float g = outGain.getNextValue();
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, buffer.getSample (ch, i) * g);
        }
    }
    else
        buffer.applyGain (outGain.getTargetValue());

    const auto rs = recState.load();
    if (inChannels > 0 && param (ID::monitor) > 0.5f && (rs == RecState::Armed || rs == RecState::Recording))
    {
        const int outCh = getTotalNumOutputChannels();
        for (int ch = 0; ch < juce::jmin (outCh, buffer.getNumChannels()); ++ch)
            buffer.addFrom (ch, 0, inputCopy, juce::jmin (ch, 1), 0, n);
    }
}

void ChopKeyProcessor::handleRecording (const juce::AudioBuffer<float>& in, int n, bool input)
{
    auto st = recState.load();
    if (stopRequested.exchange (false))
    {
        if (st == RecState::Recording)  recState.store (RecState::Finished);
        else if (st == RecState::Armed) recState.store (RecState::Idle);
        return;
    }

    int from = 0;
    if (st == RecState::Armed)
    {
        if (! input)
            return;
        const float thr = juce::Decibels::decibelsToGain (param (ID::threshold));
        int hit = -1;
        for (int i = 0; i < n && hit < 0; ++i)
            if (std::abs (in.getSample (0, i)) >= thr || std::abs (in.getSample (1, i)) >= thr)
                hit = i;
        if (hit < 0)
            return;
        from = hit;
        recPos.store (0);
        recState.store (RecState::Recording);
        st = RecState::Recording;
    }

    if (st == RecState::Recording)
    {
        const int pos = recPos.load();
        const int capacity = recBuffer.getNumSamples();
        const int count = juce::jmin (n - from, capacity - pos);
        if (count > 0)
        {
            for (int ch = 0; ch < 2; ++ch)
                recBuffer.copyFrom (ch, pos, in, ch, from, count);
            recPos.store (pos + count);
        }
        if (pos + count >= capacity)
            recState.store (RecState::Finished);
    }
}

void ChopKeyProcessor::armRecord()
{
    if (recState.load() != RecState::Idle)
        return;
    const int needed = (int) (hostRate.load() * maxRecordSeconds);
    if (recBuffer.getNumSamples() != needed)
        recBuffer.setSize (2, needed);   // safe: the audio thread ignores it while idle
    recPos.store (0);
    stopRequested.store (false);
    recState.store (RecState::Armed);
    sendChangeMessage();
}

void ChopKeyProcessor::stopRecord()
{
    if (recState.load() == RecState::Armed || recState.load() == RecState::Recording)
        stopRequested.store (true);
}

void ChopKeyProcessor::finishRecording()
{
    const int len = recPos.load();
    if (len > 256)
    {
        auto sd = std::make_shared<SampleData>();
        sd->audio.setSize (2, len);
        for (int ch = 0; ch < 2; ++ch)
            sd->audio.copyFrom (ch, 0, recBuffer, ch, 0, len);
        sd->sampleRate = hostRate.load();
        sd->name = "Sample " + juce::Time::getCurrentTime().formatted ("%H-%M-%S");
        setSample (sd, true);
    }
    recBuffer.setSize (0, 0);
    recPos.store (0);
    recState.store (RecState::Idle);
    sendChangeMessage();
}

//==============================================================================
void ChopKeyProcessor::handlePendingUpdates()
{
    if (recState.load() == RecState::Finished)
        finishRecording();

    StemSeparator::Result res;
    if (separator.takeResult (res))
    {
        if (res.ok && res.key == stemKey)
        {
            {
                const juce::ScopedLock sl (dataLock);
                stems = res.stems;
            }
            postMessage ("Stems ready - click VOX / DRUMS / BASS / MELODY to mute parts");
            remix();
        }
        else if (! res.ok)
            postMessage (res.error);
        sendChangeMessage();
    }

    if (remixPending.exchange (false))
        remix();

    // live chops from MIDI keys / MPC pads
    {
        int start1, size1, start2, size2;
        const int ready = tapFifo.getNumReady();
        if (ready > 0)
        {
            tapFifo.prepareToRead (ready, start1, size1, start2, size2);
            std::vector<TapEvent> taps;
            for (int i = 0; i < size1; ++i) taps.push_back (tapBuffer[(size_t) (start1 + i)]);
            for (int i = 0; i < size2; ++i) taps.push_back (tapBuffer[(size_t) (start2 + i)]);
            tapFifo.finishedRead (size1 + size2);
            for (auto& t : taps)
                applyTap (t.slot, t.playedPos);
        }
    }

    // Follow the host tempo
    if (param (ID::sync) > 0.5f && getSampleBpm() > 0.0)
    {
        const double hb = hostBpm.load();
        if (hb > 0.0 && std::abs (hb - renderedHostBpm) > 0.005)
        {
            renderedHostBpm = hb;
            renderDirty.store (true);
            renderDirtyTime.store (juce::Time::getMillisecondCounter());
        }
    }

    if (renderDirty.load() && juce::Time::getMillisecondCounter() - renderDirtyTime.load() > 220)
    {
        renderDirty.store (false);
        startRender();
    }

    SamplePtr result;
    int gen = 0;
    if (renderer.takeResult (result, gen) && gen == renderGen.load() && result != nullptr)
    {
        {
            const juce::ScopedLock sl (dataLock);
            retire (played);
            played = result;
            playedRatio = mixed != nullptr && mixed->length() > 0 ? (double) played->length() / mixed->length() : 1.0;
        }
        rebuildSounds();
    }

    if (rebuildPending.exchange (false))
        rebuildSounds();

    const juce::ScopedLock sl (dataLock);
    retired.erase (std::remove_if (retired.begin(), retired.end(),
                                   [] (const SamplePtr& p) { return p.use_count() <= 1; }),
                   retired.end());
}

bool ChopKeyProcessor::waitForRender (int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    renderDirtyTime.store (0);
    while (juce::Time::getMillisecondCounter() < end)
    {
        handlePendingUpdates();
        if (! renderDirty.load() && ! renderer.busy.load())
        {
            juce::Thread::sleep (5);
            handlePendingUpdates();
            if (! renderDirty.load() && ! renderer.busy.load())
                return true;
        }
        juce::Thread::sleep (10);
    }
    return false;
}

void ChopKeyProcessor::parameterChanged (const juce::String& id, float)
{
    // may arrive on the audio thread, so just flag it
    if (id == ID::stretch || id == ID::keyShift || id == ID::sync)
    {
        renderDirty.store (true);
        renderDirtyTime.store (juce::Time::getMillisecondCounter());
    }
    else if (id.startsWith ("stem"))
        remixPending.store (true);
    else
        rebuildPending.store (true);
}

void ChopKeyProcessor::retire (SamplePtr p)
{
    if (p != nullptr)
        retired.push_back (std::move (p));
}

void ChopKeyProcessor::postMessage (const juce::String& m)
{
    const juce::ScopedLock sl (dataLock);
    message = m;
}

juce::String ChopKeyProcessor::takeMessage()
{
    const juce::ScopedLock sl (dataLock);
    auto m = message;
    message.clear();
    return m;
}

//==============================================================================
// Tempo / key rendering

void ChopKeyProcessor::Renderer::request (SamplePtr in, double ratio, double pitch, int gen)
{
    {
        std::lock_guard<std::mutex> l (m);
        pendingIn = std::move (in);
        pendingRatio = ratio;
        pendingPitch = pitch;
        pendingGen = gen;
        hasPending = true;
        busy.store (true);
    }
    wake.signal();
}

bool ChopKeyProcessor::Renderer::takeResult (SamplePtr& out, int& gen)
{
    std::lock_guard<std::mutex> l (m);
    if (! hasResult)
        return false;
    out = std::move (result);
    gen = resultGen;
    hasResult = false;
    return true;
}

void ChopKeyProcessor::Renderer::run()
{
    while (! threadShouldExit())
    {
        wake.wait (500);
        SamplePtr in;
        double ratio, pitch;
        int gen;
        {
            std::lock_guard<std::mutex> l (m);
            if (! hasPending)
            {
                busy.store (false);
                continue;
            }
            in = std::move (pendingIn);
            ratio = pendingRatio; pitch = pendingPitch; gen = pendingGen;
            hasPending = false;
        }
        progress.store (0.0f);
        if (in == nullptr)
            continue;

        auto audio = TimeStretch::process (in->audio, in->sampleRate, ratio, pitch, [this] (float p)
        {
            progress.store (p);
            std::lock_guard<std::mutex> l (m);
            return ! threadShouldExit() && ! hasPending;   // a newer request cancels this one
        });
        if (audio.getNumSamples() == 0)
            continue;

        auto sd = std::make_shared<SampleData>();
        sd->audio = std::move (audio);
        sd->sampleRate = in->sampleRate;
        sd->name = in->name;
        {
            std::lock_guard<std::mutex> l (m);
            result = sd;
            resultGen = gen;
            hasResult = true;
            if (! hasPending)
                busy.store (false);
        }
        progress.store (1.0f);
    }
}

void ChopKeyProcessor::computeRatio (double& timeRatio, double& pitchScale) const
{
    pitchScale = std::pow (2.0, paramInt (ID::keyShift) / 12.0);
    double speed = 1.0 + param (ID::stretch) / 100.0;
    const double sb = getSampleBpm(), hb = hostBpm.load();
    if (param (ID::sync) > 0.5f && sb > 0.0 && hb > 0.0)
        speed = hb / sb;
    timeRatio = juce::jlimit (0.25, 4.0, 1.0 / juce::jmax (0.01, speed));
}

void ChopKeyProcessor::startRender()
{
    SamplePtr m = getSample();
    if (m == nullptr)
        return;
    double ratio, pitch;
    computeRatio (ratio, pitch);
    const int gen = renderGen.fetch_add (1) + 1;

    if (std::abs (ratio - 1.0) < 1.0e-4 && std::abs (pitch - 1.0) < 1.0e-4)
    {
        {
            const juce::ScopedLock sl (dataLock);
            retire (played);
            played = m;
            playedRatio = 1.0;
        }
        renderer.request (nullptr, 1.0, 1.0, gen);   // cancels any running job
        rebuildSounds();
        return;
    }
    renderer.request (m, ratio, pitch, gen);
    sendChangeMessage();
}

double ChopKeyProcessor::getSampleBpm() const
{
    const juce::ScopedLock sl (dataLock);
    return sampleBpm;
}

void ChopKeyProcessor::setSampleBpm (double bpm)
{
    {
        const juce::ScopedLock sl (dataLock);
        sampleBpm = bpm > 0.0 ? juce::jlimit (20.0, 400.0, bpm) : 0.0;
    }
    renderedHostBpm = 0.0;
    renderDirty.store (true);
    renderDirtyTime.store (juce::Time::getMillisecondCounter());
    sendChangeMessage();
}

double ChopKeyProcessor::getTargetBpm() const
{
    double ratio, pitch;
    computeRatio (ratio, pitch);
    const double sb = getSampleBpm();
    return sb > 0.0 ? sb / ratio : 0.0;
}

//==============================================================================
// Stems

void ChopKeyProcessor::separateStems()
{
    auto src = getSource();
    if (src == nullptr || separator.isBusy())
        return;

    if (stemKey.isEmpty())
        stemKey = StemSeparator::keyFor (*src);

    std::array<SamplePtr, StemSeparator::NumStems> cached;
    if (StemSeparator::loadFromCache (stemKey, src->sampleRate, src->length(), cached))
    {
        {
            const juce::ScopedLock sl (dataLock);
            stems = cached;
        }
        postMessage ("Stems loaded");
        remix();
        sendChangeMessage();
        return;
    }
    if (! StemSeparator::isInstalled())
    {
        postMessage ("Stem separation isn't installed yet - run install_stems.sh once (see README)");
        sendChangeMessage();
        return;
    }
    separator.start (src, stemKey);
    sendChangeMessage();
}

bool ChopKeyProcessor::hasStems() const
{
    const juce::ScopedLock sl (dataLock);
    return stems[0] != nullptr;
}

void ChopKeyProcessor::remix()
{
    SamplePtr src;
    std::array<SamplePtr, StemSeparator::NumStems> st;
    {
        const juce::ScopedLock sl (dataLock);
        src = source;
        st = stems;
    }
    if (src == nullptr)
        return;

    SamplePtr result = src;
    bool allOn = true;
    std::array<bool, 4> on {};
    for (int i = 0; i < 4; ++i)
    {
        on[(size_t) i] = param (ID::stemParams[i]) > 0.5f;
        allOn = allOn && on[(size_t) i];
    }

    if (st[0] != nullptr && ! allOn)
    {
        auto sd = std::make_shared<SampleData>();
        sd->sampleRate = src->sampleRate;
        sd->name = src->name;
        sd->audio.setSize (2, src->length());
        sd->audio.clear();
        for (int i = 0; i < 4; ++i)
            if (on[(size_t) i] && st[(size_t) i] != nullptr)
                for (int ch = 0; ch < 2; ++ch)
                    sd->audio.addFrom (ch, 0, st[(size_t) i]->audio, ch, 0, juce::jmin (src->length(), st[(size_t) i]->length()));
        result = sd;
    }

    {
        const juce::ScopedLock sl (dataLock);
        if (mixed != result)
            retire (mixed);
        mixed = result;
    }
    startRender();
    sendChangeMessage();
}

//==============================================================================
bool ChopKeyProcessor::loadFile (const juce::File& file, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr)
    {
        error = "Can't read " + file.getFileName();
        return false;
    }

    const auto maxLen = (juce::int64) (reader->sampleRate * maxLoadSeconds);
    const int len = (int) juce::jmin (reader->lengthInSamples, maxLen);
    const int channels = (int) juce::jlimit (1u, 2u, reader->numChannels);
    if (len <= 0)
    {
        error = file.getFileName() + " is empty";
        return false;
    }

    auto sd = std::make_shared<SampleData>();
    sd->audio.setSize (2, len);
    reader->read (&sd->audio, 0, len, 0, true, channels > 1);
    if (channels == 1)
        sd->audio.copyFrom (1, 0, sd->audio, 0, 0, len);
    sd->sampleRate = reader->sampleRate;
    sd->name = file.getFileNameWithoutExtension();
    setSample (sd, true);
    return true;
}

void ChopKeyProcessor::setSample (SamplePtr newSource, bool rechop)
{
    // Always work in stereo so stems line up
    if (newSource != nullptr && newSource->audio.getNumChannels() == 1)
    {
        auto st = std::make_shared<SampleData> (*newSource);
        st->audio.setSize (2, newSource->length(), true);
        st->audio.copyFrom (1, 0, st->audio, 0, 0, newSource->length());
        newSource = st;
    }

    const double bpm = newSource != nullptr ? Chopper::detectTempo (newSource->audio, newSource->sampleRate) : 0.0;
    separator.cancel();
    {
        const juce::ScopedLock sl (dataLock);
        retire (source);
        retire (mixed);
        retire (played);
        for (auto& s : stems) { retire (s); s = nullptr; }
        source = newSource;
        mixed = newSource;
        played = newSource;
        playedRatio = 1.0;
        stemKey = {};
        sampleBpm = bpm;
        if (rechop)
        {
            padSlice.fill (-1);              // new sample: empty pads, ready to chop
            slicePoints = newSource ? std::vector<int> { 0 } : std::vector<int> {};
            sliceTunes.assign (slicePoints.size(), 0.0f);
            selectedSlice = 0;
        }
        if (! rechop)
        {
            const int len = source ? source->length() : 0;
            std::vector<int> kept;
            for (int p : slicePoints)
                if (p < len) kept.push_back (p);
            if (kept.empty() || kept.front() != 0)
                kept.insert (kept.begin(), 0);
            slicePoints = kept;
            sliceTunes.resize (slicePoints.size(), 0.0f);
        }
    }

    rebuildSounds();
    startRender();
    if (rechop && newSource != nullptr)
        postMessage ("Press PLAY and tap pads or keys to chop - or press AUTO CHOP");
}

SamplePtr ChopKeyProcessor::getSource() const   { const juce::ScopedLock sl (dataLock); return source; }
SamplePtr ChopKeyProcessor::getSample() const   { const juce::ScopedLock sl (dataLock); return mixed; }
SamplePtr ChopKeyProcessor::getPlayed() const   { const juce::ScopedLock sl (dataLock); return played; }
double ChopKeyProcessor::getPlayedRatio() const { const juce::ScopedLock sl (dataLock); return playedRatio; }

//==============================================================================
// Chops

void ChopKeyProcessor::autoChop()
{
    auto s = getSample();
    std::vector<int> pts;
    if (s != nullptr && s->length() > 0)
    {
        const int count = paramInt (ID::numSlices);
        if (paramInt (ID::chopMethod) == ChopGrid)
            pts = Chopper::grid (s->audio, count);
        else
            pts = Chopper::transients (s->audio, s->sampleRate, param (ID::sens), count);
    }
    {
        const juce::ScopedLock sl (dataLock);
        slicePoints = pts;
        sliceTunes.assign (pts.size(), 0.0f);
        selectedSlice = 0;
        padSlice.fill (-1);
        for (size_t i = 0; i < padSlice.size() && i < pts.size(); ++i)
            padSlice[i] = (int) i;          // chop 1 on A01, chop 2 on A02...
    }
    rebuildSounds();
}

void ChopKeyProcessor::clearChops()
{
    {
        const juce::ScopedLock sl (dataLock);
        slicePoints = mixed ? std::vector<int> { 0 } : std::vector<int> {};
        sliceTunes.assign (slicePoints.size(), 0.0f);
        selectedSlice = 0;
        padSlice.fill (-1);
    }
    rebuildSounds();
}

void ChopKeyProcessor::autoFillPadsIfEmpty()
{
    const juce::ScopedLock sl (dataLock);
    if (std::any_of (padSlice.begin(), padSlice.end(), [] (int p) { return p >= 0; }))
        return;
    for (size_t i = 0; i < padSlice.size() && i < slicePoints.size(); ++i)
        padSlice[i] = (int) i;
}

std::vector<int> ChopKeyProcessor::getSlicePoints() const { const juce::ScopedLock sl (dataLock); return slicePoints; }
int ChopKeyProcessor::getNumSlices() const                { const juce::ScopedLock sl (dataLock); return (int) slicePoints.size(); }

int ChopKeyProcessor::getSliceEnd (int index) const
{
    const juce::ScopedLock sl (dataLock);
    if (index + 1 < (int) slicePoints.size())
        return slicePoints[(size_t) index + 1];
    return mixed ? mixed->length() : 0;
}

void ChopKeyProcessor::setSlicePoints (std::vector<int> pts)
{
    {
        const juce::ScopedLock sl (dataLock);
        const int len = mixed ? mixed->length() : 0;
        std::sort (pts.begin(), pts.end());
        pts.erase (std::unique (pts.begin(), pts.end()), pts.end());
        pts.erase (std::remove_if (pts.begin(), pts.end(), [len] (int p) { return p < 0 || p >= len; }), pts.end());
        if (len > 0 && (pts.empty() || pts.front() != 0))
            pts.insert (pts.begin(), 0);
        if ((int) pts.size() > maxChops)
            pts.resize (maxChops);
        slicePoints = pts;
        sliceTunes.resize (pts.size(), 0.0f);
        selectedSlice = juce::jlimit (0, juce::jmax (0, (int) pts.size() - 1), selectedSlice);
    }
    rebuildSounds();
}

void ChopKeyProcessor::addSliceAt (int pos)
{
    {
        const juce::ScopedLock sl (dataLock);
        if (mixed == nullptr || pos <= 32 || pos >= mixed->length() - 32 || (int) slicePoints.size() >= maxChops)
            return;
        auto it = std::upper_bound (slicePoints.begin(), slicePoints.end(), pos);
        const auto idx = (size_t) std::distance (slicePoints.begin(), it);
        if ((idx > 0 && pos - slicePoints[idx - 1] < 64) || (it != slicePoints.end() && *it - pos < 64))
            return;
        slicePoints.insert (it, pos);
        sliceTunes.insert (sliceTunes.begin() + (long) idx, idx > 0 ? sliceTunes[idx - 1] : 0.0f);
        selectedSlice = (int) idx;
        for (auto& p : padSlice)       // pads keep pointing at the same audio
            if (p >= (int) idx) ++p;
    }
    rebuildSounds();
}

void ChopKeyProcessor::removeSlice (int index)
{
    {
        const juce::ScopedLock sl (dataLock);
        if (index <= 0 || index >= (int) slicePoints.size())
            return;   // the first cut is always the start of the sample
        slicePoints.erase (slicePoints.begin() + index);
        sliceTunes.erase (sliceTunes.begin() + index);
        selectedSlice = juce::jlimit (0, (int) slicePoints.size() - 1, index - 1);
        for (auto& p : padSlice)
        {
            if (p == index) p = -1;
            else if (p > index) --p;
        }
    }
    rebuildSounds();
}

void ChopKeyProcessor::moveSlice (int index, int newPos)
{
    {
        const juce::ScopedLock sl (dataLock);
        if (mixed == nullptr || index <= 0 || index >= (int) slicePoints.size())
            return;
        const int lo = slicePoints[(size_t) index - 1] + 64;
        const int hi = (index + 1 < (int) slicePoints.size() ? slicePoints[(size_t) index + 1] : mixed->length()) - 64;
        if (lo >= hi)
            return;
        slicePoints[(size_t) index] = juce::jlimit (lo, hi, newPos);
    }
    rebuildSounds();
}

int ChopKeyProcessor::getSelectedSlice() const { const juce::ScopedLock sl (dataLock); return selectedSlice; }

void ChopKeyProcessor::setSelectedSlice (int index)
{
    {
        const juce::ScopedLock sl (dataLock);
        index = juce::jlimit (0, juce::jmax (0, (int) slicePoints.size() - 1), index);
        if (index == selectedSlice)
            return;
        selectedSlice = index;
    }
    if (paramInt (ID::mode) == ModeChromatic)
        rebuildSounds();
    else
        sendChangeMessage();
}

float ChopKeyProcessor::getSliceTune (int index) const
{
    const juce::ScopedLock sl (dataLock);
    return juce::isPositiveAndBelow (index, (int) sliceTunes.size()) ? sliceTunes[(size_t) index] : 0.0f;
}

void ChopKeyProcessor::setSliceTune (int index, float semis)
{
    {
        const juce::ScopedLock sl (dataLock);
        if (! juce::isPositiveAndBelow (index, (int) sliceTunes.size()))
            return;
        sliceTunes[(size_t) index] = semis;
    }
    rebuildSounds();
}

int ChopKeyProcessor::getNoteForSlice (int index) const
{
    switch (paramInt (ID::mode))
    {
        case ModeZones:     return juce::jmin (127, paramInt (ID::baseNote) + index * paramInt (ID::zoneWidth));
        case ModeChromatic: return paramInt (ID::rootNote);
        default:
            for (int p = 0; p < numPads; ++p)
                if (getPadSlice (p) == index)
                    return getSlotNote (p);
            return -1;
    }
}

juce::String ChopKeyProcessor::describeSliceKeys (int index) const
{
    const int mode = paramInt (ID::mode);
    if (mode == ModeChromatic)
        return index == getSelectedSlice() ? "all keys (root " + noteName (paramInt (ID::rootNote)) + ")" : "not on the keys";
    if (mode == ModeSlice)
    {
        juce::StringArray where;
        const char banks[] = "ABCDEFGH";
        for (int p = 0; p < numPads; ++p)
            if (getPadSlice (p) == index)
                where.add (juce::String::charToString (banks[p / 16]) + juce::String (p % 16 + 1).paddedLeft ('0', 2));
        return where.isEmpty() ? "no pad" : "pad " + where.joinIntoString (", ");
    }
    const int lo = getNoteForSlice (index);
    if (mode == ModeZones)
        return lo > 127 ? "off the keyboard" : noteName (lo) + " - " + noteName (juce::jmin (127, lo + paramInt (ID::zoneWidth) - 1));
    return noteName (lo);
}

juce::String ChopKeyProcessor::shortKeyLabel (int index) const
{
    const int mode = paramInt (ID::mode);
    if (mode == ModeChromatic)
        return {};
    const int lo = getNoteForSlice (index);
    return (lo < 0 || lo > 127) ? juce::String() : noteName (lo);
}

void ChopKeyProcessor::triggerSlice (int index, bool on, float velocity)
{
    if (! juce::isPositiveAndBelow (index, 128))
        return;
    if (on) keyboardState.noteOn (Channels::audition, index, velocity);
    else    keyboardState.noteOff (Channels::audition, index, 0.0f);
}

//==============================================================================
// Pads

int ChopKeyProcessor::getPadSlice (int pad) const
{
    const juce::ScopedLock sl (dataLock);
    return juce::isPositiveAndBelow (pad, numPads) ? padSlice[(size_t) pad] : -1;
}

void ChopKeyProcessor::assignPad (int pad, int slice)
{
    {
        const juce::ScopedLock sl (dataLock);
        if (! juce::isPositiveAndBelow (pad, numPads) || ! juce::isPositiveAndBelow (slice, (int) slicePoints.size()))
            return;
        padSlice[(size_t) pad] = slice;
    }
    rebuildSounds();
}

void ChopKeyProcessor::clearPad (int pad)
{
    {
        const juce::ScopedLock sl (dataLock);
        if (! juce::isPositiveAndBelow (pad, numPads))
            return;
        padSlice[(size_t) pad] = -1;
    }
    rebuildSounds();
}

void ChopKeyProcessor::movePad (int from, int to)
{
    {
        const juce::ScopedLock sl (dataLock);
        if (! juce::isPositiveAndBelow (from, numPads) || ! juce::isPositiveAndBelow (to, numPads) || from == to)
            return;
        std::swap (padSlice[(size_t) from], padSlice[(size_t) to]);
    }
    rebuildSounds();
}

void ChopKeyProcessor::fillPads (int firstPad)
{
    {
        const juce::ScopedLock sl (dataLock);
        for (int i = 0; i < (int) slicePoints.size() && firstPad + i < numPads; ++i)
            padSlice[(size_t) (firstPad + i)] = i;
    }
    rebuildSounds();
}

void ChopKeyProcessor::clearAllPads()
{
    {
        const juce::ScopedLock sl (dataLock);
        padSlice.fill (-1);
    }
    rebuildSounds();
}

int ChopKeyProcessor::getPadBank() const { return paramInt (ID::padBank); }

void ChopKeyProcessor::setPadBank (int bank)
{
    auto* p = apvts.getParameter (ID::padBank);
    p->setValueNotifyingHost (p->convertTo0to1 ((float) juce::jlimit (0, 7, bank)));
}

int ChopKeyProcessor::getPadNote (int padInBank) const { return getSlotNote (paramInt (ID::padBank) * 16 + padInBank); }

int ChopKeyProcessor::getSlotNote (int slot) const
{
    const int n = paramInt (ID::baseNote) + slot;
    return juce::isPositiveAndBelow (n, 128) ? n : -1;
}

int ChopKeyProcessor::getNumAssignedSlots() const
{
    const juce::ScopedLock sl (dataLock);
    return (int) std::count_if (padSlice.begin(), padSlice.end(), [] (int p) { return p >= 0; });
}

void ChopKeyProcessor::pressSlot (int slot, bool down, float velocity)
{
    if (! juce::isPositiveAndBelow (slot, numPads))
        return;
    const int chop = getPadSlice (slot);
    const int note = getSlotNote (slot);
    const bool padsMode = paramInt (ID::mode) == ModeSlice;
    if (down)
    {
        lastSlot.store (slot);
        triggerCount.fetch_add (1);
        if (chop < 0)
        {
            if (getSample() != nullptr)
                applyTap (slot, isPreviewPlaying() ? engineParams.previewPosition.load() : -1.0);
            return;
        }
        setSelectedSlice (chop);
    }
    // play it the same way a MIDI key would, so the piano lights up too
    if (padsMode && note >= 0)
    {
        if (down) keyboardState.noteOn (1, note, velocity);
        else      keyboardState.noteOff (1, note, 0.0f);
    }
    else if (chop >= 0)
        triggerSlice (chop, down, velocity);
}

int ChopKeyProcessor::insertChopAt (int pos)
{
    const juce::ScopedLock sl (dataLock);
    const int len = mixed ? mixed->length() : 0;
    if (len <= 0 || slicePoints.empty())
        return -1;
    pos = juce::jlimit (0, len - 1, pos);
    const int tolerance = (int) (mixed->sampleRate * 0.01);
    // re-use a cut that's already there
    for (size_t i = 0; i < slicePoints.size(); ++i)
        if (std::abs (slicePoints[i] - pos) <= tolerance)
            return (int) i;
    if (pos < 64 || (int) slicePoints.size() >= maxChops)
    {
        int idx = 0;     // too close to the start, or full: use the chop it falls in
        for (size_t i = 0; i < slicePoints.size(); ++i)
            if (slicePoints[i] <= pos) idx = (int) i;
        return idx;
    }
    auto it = std::upper_bound (slicePoints.begin(), slicePoints.end(), pos);
    const auto idx = (size_t) std::distance (slicePoints.begin(), it);
    slicePoints.insert (it, pos);
    sliceTunes.insert (sliceTunes.begin() + (long) idx, 0.0f);
    for (auto& p : padSlice)
        if (p >= (int) idx) ++p;      // pads keep pointing at the same audio
    return (int) idx;
}

void ChopKeyProcessor::applyTap (int slot, double playedPos)
{
    if (getSample() == nullptr || ! juce::isPositiveAndBelow (slot, numPads))
        return;

    int chop = -1;
    if (playedPos < 0.0)
    {
        // Nothing playing: start the sample. The very first tap also takes the start of the sample.
        const bool first = getNumAssignedSlots() == 0;
        previewPlay();
        if (! first)
            return;
        chop = 0;
        postMessage ("Chopping live - hit pads or keys while it plays");
    }
    else
    {
        const int pos = (int) std::lround (playedPos / juce::jmax (1.0e-6, getPlayedRatio()));
        // tiny pre-roll so the hit you tapped on isn't cut off
        const int preRoll = (int) (getSample()->sampleRate * 0.005);
        chop = insertChopAt (juce::jmax (0, pos - preRoll));
    }
    if (chop < 0)
        return;
    {
        const juce::ScopedLock sl (dataLock);
        padSlice[(size_t) slot] = chop;
        selectedSlice = chop;
    }
    rebuildSounds();
}

void ChopKeyProcessor::triggerPad (int pad, bool on, float velocity)
{
    const int s = getPadSlice (pad);
    if (s >= 0)
        triggerSlice (s, on, velocity);
}

//==============================================================================
void ChopKeyProcessor::previewPlay()
{
    keyboardState.allNotesOff (Channels::preview);
    keyboardState.noteOn (Channels::preview, 60, 1.0f);
}

void ChopKeyProcessor::previewStop()
{
    keyboardState.noteOff (Channels::preview, 60, 0.0f);
}

void ChopKeyProcessor::stopAllSound()
{
    for (int ch = 1; ch <= 16; ++ch)
        keyboardState.allNotesOff (ch);
    synth.allNotesOff (0, false);
    engineParams.playPosition.store (-1.0);
}

double ChopKeyProcessor::getPlayheadSamplePos() const
{
    const double p = engineParams.playPosition.load();
    if (p < 0.0)
        return -1.0;
    return p / juce::jmax (1.0e-6, getPlayedRatio());
}

//==============================================================================
void ChopKeyProcessor::rebuildSounds()
{
    SamplePtr s, base;
    std::vector<int> pts;
    std::vector<float> tunes;
    std::array<int, numPads> pads;
    int sel;
    double r;
    {
        const juce::ScopedLock sl (dataLock);
        s = played;
        base = mixed;
        pts = slicePoints;
        tunes = sliceTunes;
        sel = selectedSlice;
        pads = padSlice;
        r = playedRatio;
    }

    std::array<int, 128> map;
    map.fill (-1);
    juce::ReferenceCountedArray<juce::SynthesiserSound> newSounds;

    if (s != nullptr && s->length() > 1 && ! pts.empty() && base != nullptr)
    {
        const int len = s->length();
        auto startOf = [&] (size_t i) { return juce::jlimit (0, len - 1, (int) std::lround (pts[i] * r)); };
        auto endOf = [&] (size_t i) { return i + 1 < pts.size() ? juce::jlimit (1, len, (int) std::lround (pts[i + 1] * r)) : len; };
        auto add = [&] (size_t i, int lo, int hi, int root, SliceSound::Kind kind)
        {
            newSounds.add (new SliceSound (s, startOf (i), endOf (i), lo, hi, root, tunes[i], (int) i, kind));
        };

        const int mode = paramInt (ID::mode);
        const int baseNote = paramInt (ID::baseNote);
        const int width = paramInt (ID::zoneWidth);

        if (mode == ModeChromatic)
        {
            const auto i = (size_t) juce::jlimit (0, (int) pts.size() - 1, sel);
            add (i, 0, 127, paramInt (ID::rootNote), SliceSound::Kind::Normal);
            map.fill ((int) i);
        }
        else if (mode == ModeSlice)
        {
            for (int slot = 0; slot < numPads; ++slot)
            {
                const int sl = pads[(size_t) slot];
                const int note = baseNote + slot;
                if (note > 127)
                    break;
                if (sl >= 0 && sl < (int) pts.size())
                {
                    add ((size_t) sl, note, note, note, SliceSound::Kind::Normal);
                    map[(size_t) note] = sl;
                }
            }
        }
        else
        {
            for (size_t i = 0; i < pts.size(); ++i)
            {
                const int lo = mode == ModeZones ? baseNote + (int) i * width : baseNote + (int) i;
                if (lo > 127)
                    break;
                const int hi = juce::jmin (127, mode == ModeZones ? lo + width - 1 : lo);
                add (i, lo, hi, lo, SliceSound::Kind::Normal);
                for (int k = lo; k <= hi; ++k)
                    map[(size_t) k] = (int) i;
            }
        }

        // on-screen pads: chop n on note n of the audition channel
        for (size_t i = 0; i < pts.size() && i < 128; ++i)
            add (i, (int) i, (int) i, (int) i, SliceSound::Kind::Audition);

        // PLAY button
        newSounds.add (new SliceSound (s, 0, len, 0, 127, 60, 0.0f, -1, SliceSound::Kind::Preview));
    }

    synth.replaceSounds (newSounds);
    for (size_t k = 0; k < 128; ++k)
        noteToSlice[k].store (map[k]);
    for (size_t k = 0; k < (size_t) numPads; ++k)
        slotChop[k].store (k < pads.size() && pads[k] < (int) pts.size() ? pads[k] : -1);
    sendChangeMessage();
}

//==============================================================================
void ChopKeyProcessor::normalize()
{
    auto s = getSource();
    if (s == nullptr)
        return;
    float peak = 0.0f;
    for (int ch = 0; ch < s->audio.getNumChannels(); ++ch)
        peak = juce::jmax (peak, s->audio.getMagnitude (ch, 0, s->length()));
    if (peak <= 1.0e-6f)
        return;
    const float g = 0.989f / peak;   // about -0.1 dBFS

    auto copy = std::make_shared<SampleData> (*s);
    copy->audio.applyGain (g);
    std::array<SamplePtr, StemSeparator::NumStems> newStems;
    {
        const juce::ScopedLock sl (dataLock);
        for (size_t i = 0; i < stems.size(); ++i)
            if (stems[i] != nullptr)
            {
                auto c = std::make_shared<SampleData> (*stems[i]);
                c->audio.applyGain (g);
                newStems[i] = c;
            }
    }
    const double bpm = getSampleBpm();
    setSample (copy, false);
    const auto key = StemSeparator::keyFor (*copy);
    {
        const juce::ScopedLock sl (dataLock);
        stems = newStems;
        sampleBpm = bpm;
        stemKey = key;
    }
    if (newStems[0] != nullptr)
        StemSeparator::saveToCache (key, newStems);
    remix();
}

int ChopKeyProcessor::exportSlices (const juce::File& folder, juce::String& error)
{
    auto s = getPlayed();
    const auto pts = getSlicePoints();
    const double r = getPlayedRatio();
    if (s == nullptr || pts.empty())
    {
        error = "Nothing to export yet";
        return 0;
    }
    if (! folder.createDirectory())
    {
        error = "Can't write to " + folder.getFullPathName();
        return 0;
    }

    juce::WavAudioFormat wav;
    const auto base = juce::File::createLegalFileName (s->name.isEmpty() ? "chop" : s->name);
    int written = 0;
    for (size_t i = 0; i < pts.size(); ++i)
    {
        const int start = juce::jlimit (0, s->length() - 1, (int) std::lround (pts[i] * r));
        const int end = i + 1 < pts.size() ? juce::jlimit (start + 1, s->length(), (int) std::lround (pts[i + 1] * r)) : s->length();
        auto file = folder.getChildFile (base + "_" + juce::String ((int) i + 1).paddedLeft ('0', 3) + ".wav");
        file.deleteFile();
        std::unique_ptr<juce::FileOutputStream> stream (file.createOutputStream());
        if (stream == nullptr)
            continue;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), s->sampleRate,
                                                                              (unsigned) s->audio.getNumChannels(), 24, {}, 0));
        if (writer == nullptr)
            continue;
        stream.release();
        writer->writeFromAudioSampleBuffer (s->audio, start, end - start);
        ++written;
    }
    if (written == 0)
        error = "Couldn't write any files";
    return written;
}

bool ChopKeyProcessor::getUiFlag (const juce::Identifier& id, bool def) const
{
    return (bool) uiState.getProperty (id, def);
}

void ChopKeyProcessor::setUiFlag (const juce::Identifier& id, bool value)
{
    uiState.setProperty (id, value, nullptr);
}

//==============================================================================
void ChopKeyProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree root ("ChopKey");
    root.setProperty ("version", 2, nullptr);
    root.appendChild (apvts.copyState(), nullptr);
    root.appendChild (uiState.createCopy(), nullptr);

    juce::ValueTree smp ("Sample");
    SamplePtr s;
    std::vector<int> pts;
    std::vector<float> tunes;
    std::array<int, numPads> pads;
    int sel;
    double bpm;
    juce::String key;
    bool stemsOn;
    {
        const juce::ScopedLock sl (dataLock);
        s = source; pts = slicePoints; tunes = sliceTunes; sel = selectedSlice; pads = padSlice; bpm = sampleBpm;
        stemsOn = stems[0] != nullptr;
        key = stemKey;
    }

    if (s != nullptr && s->length() > 0)
    {
        juce::MemoryBlock audioData;
        {
            juce::FlacAudioFormat flac;
            auto* stream = new juce::MemoryOutputStream (audioData, false);
            std::unique_ptr<juce::AudioFormatWriter> writer (flac.createWriterFor (stream, s->sampleRate,
                                                                                   (unsigned) s->audio.getNumChannels(), 24, {}, 0));
            if (writer != nullptr)
                writer->writeFromAudioSampleBuffer (s->audio, 0, s->length());
            else
                delete stream;
        }
        juce::StringArray p, t, pd;
        for (int v : pts) p.add (juce::String (v));
        for (float v : tunes) t.add (juce::String (v));
        for (int v : pads) pd.add (juce::String (v));
        smp.setProperty ("name", s->name, nullptr);
        smp.setProperty ("flac", audioData, nullptr);
        smp.setProperty ("slices", p.joinIntoString (","), nullptr);
        smp.setProperty ("tunes", t.joinIntoString (","), nullptr);
        smp.setProperty ("pads", pd.joinIntoString (","), nullptr);
        smp.setProperty ("selected", sel, nullptr);
        smp.setProperty ("bpm", bpm, nullptr);
        if (stemsOn)
            smp.setProperty ("stemKey", key, nullptr);
    }
    root.appendChild (smp, nullptr);

    juce::MemoryOutputStream out (dest, false);
    root.writeToStream (out);
}

void ChopKeyProcessor::setStateInformation (const void* data, int size)
{
    auto root = juce::ValueTree::readFromData (data, (size_t) size);
    if (! root.hasType ("ChopKey"))
        return;

    auto params = root.getChildWithName (apvts.state.getType());
    if (params.isValid())
        apvts.replaceState (params);
    auto ui = root.getChildWithName ("UI");
    if (ui.isValid())
        uiState.copyPropertiesFrom (ui, nullptr);

    auto smp = root.getChildWithName ("Sample");
    const auto* mb = smp.getProperty ("flac").getBinaryData();
    const bool isFlac = mb != nullptr;
    if (mb == nullptr)
        mb = smp.getProperty ("audio").getBinaryData();   // first-version projects stored WAV
    if (mb != nullptr)
    {
        std::unique_ptr<juce::AudioFormatReader> reader;
        if (isFlac)
        {
            juce::FlacAudioFormat flac;
            reader.reset (flac.createReaderFor (new juce::MemoryInputStream (*mb, false), true));
        }
        else
        {
            juce::WavAudioFormat wav;
            reader.reset (wav.createReaderFor (new juce::MemoryInputStream (*mb, false), true));
        }
        if (reader != nullptr)
        {
            auto sd = std::make_shared<SampleData>();
            sd->audio.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&sd->audio, 0, (int) reader->lengthInSamples, 0, true, true);
            sd->sampleRate = reader->sampleRate;
            sd->name = smp.getProperty ("name").toString();

            setSample (sd, false);

            std::vector<int> pts;
            std::vector<float> tunes;
            for (auto& v : juce::StringArray::fromTokens (smp.getProperty ("slices").toString(), ",", ""))
                pts.push_back (v.getIntValue());
            for (auto& v : juce::StringArray::fromTokens (smp.getProperty ("tunes").toString(), ",", ""))
                tunes.push_back (v.getFloatValue());
            tunes.resize (pts.size(), 0.0f);
            auto padTokens = juce::StringArray::fromTokens (smp.getProperty ("pads").toString(), ",", "");
            {
                const juce::ScopedLock sl (dataLock);
                slicePoints = pts;
                sliceTunes = tunes;
                selectedSlice = (int) smp.getProperty ("selected", 0);
                padSlice.fill (-1);
                for (int i = 0; i < padTokens.size() && i < numPads; ++i)
                    padSlice[(size_t) i] = padTokens[i].getIntValue();
                if (smp.hasProperty ("bpm"))
                    sampleBpm = (double) smp.getProperty ("bpm");
            }
            const auto key = smp.getProperty ("stemKey").toString();
            std::array<SamplePtr, StemSeparator::NumStems> cached;
            if (key.isNotEmpty() && StemSeparator::loadFromCache (key, sd->sampleRate, sd->length(), cached))
            {
                const juce::ScopedLock sl (dataLock);
                stems = cached;
                stemKey = key;
            }
            remix();
        }
    }
    rebuildSounds();
}

juce::AudioProcessorEditor* ChopKeyProcessor::createEditor()
{
    return new ChopKeyEditor (*this);
}

#if ! CHOPKEY_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ChopKeyProcessor();
}
#endif
