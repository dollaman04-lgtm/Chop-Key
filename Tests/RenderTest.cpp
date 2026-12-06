// Offline checks for ChopKey.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Chopper.h"
#include <cmath>
#include <iostream>

static int failures = 0;
#define CHECK(cond, msg) do { if (cond) std::cout << "  PASS  " << msg << "\n"; \
                              else { std::cout << "  FAIL  " << msg << "\n"; ++failures; } } while (0)

constexpr double SR = 48000.0;
constexpr int BLOCK = 512;
static std::string str (double v, int d = 1) { return juce::String (v, d).toStdString(); }

static void setParam (ChopKeyProcessor& p, const char* id, float value)
{
    auto* param = p.apvts.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

// four hits half a second apart (= 120 BPM), each a different tone
static SamplePtr makeBeat (int hits = 4, double spacing = 0.5)
{
    auto sd = std::make_shared<SampleData>();
    sd->sampleRate = SR;
    sd->name = "beat";
    sd->audio.setSize (2, (int) (SR * spacing * hits));
    sd->audio.clear();
    juce::Random rng (42);
    const double freqs[] = { 60.0, 200.0, 90.0, 400.0 };
    for (int hit = 0; hit < hits; ++hit)
    {
        const int start = (int) (hit * spacing * SR);
        for (int i = 0; i < (int) (0.35 * SR) && start + i < sd->audio.getNumSamples(); ++i)
        {
            const double t = i / SR;
            const float env = (float) std::exp (-t * 12.0);
            const float v = env * (0.6f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * freqs[hit % 4] * t)
                                   + 0.3f * (rng.nextFloat() * 2.0f - 1.0f) * (float) std::exp (-t * 60.0));
            sd->audio.setSample (0, start + i, v);
            sd->audio.setSample (1, start + i, v);
        }
    }
    return sd;
}

static SamplePtr makeSine (double freq, double seconds)
{
    auto sd = std::make_shared<SampleData>();
    sd->sampleRate = SR;
    sd->name = "sine";
    sd->audio.setSize (2, (int) (SR * seconds));
    for (int i = 0; i < sd->audio.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            sd->audio.setSample (ch, i, 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * freq * i / SR));
    return sd;
}

static juce::AudioBuffer<float> play (ChopKeyProcessor& p, int note, double seconds, int channel = 1)
{
    const int total = (int) (seconds * SR);
    juce::AudioBuffer<float> out (1, total);
    out.clear();
    juce::AudioBuffer<float> buf (2, BLOCK);
    for (int pos = 0; pos < total; pos += BLOCK)
    {
        const int n = juce::jmin (BLOCK, total - pos);
        buf.setSize (2, n, false, false, true);
        buf.clear();
        juce::MidiBuffer midi;
        if (pos == 0 && note >= 0)
            midi.addEvent (juce::MidiMessage::noteOn (channel, note, (juce::uint8) 110), 0);
        p.processBlock (buf, midi);
        out.copyFrom (0, pos, buf, 0, 0, n);
    }
    p.stopAllSound();
    juce::AudioBuffer<float> tail (2, BLOCK);
    juce::MidiBuffer none;
    for (int i = 0; i < 4; ++i) { tail.clear(); p.processBlock (tail, none); }
    p.handlePendingUpdates();
    return out;
}

static double rms (const juce::AudioBuffer<float>& b, int start = 0, int len = -1)
{
    if (len < 0) len = b.getNumSamples() - start;
    return b.getRMSLevel (0, start, len);
}

// counts upward zero crossings with hysteresis so noise / ripple can't add fake ones
static double frequencyOf (const juce::AudioBuffer<float>& b, int start, int len)
{
    const float* d = b.getReadPointer (0);
    float peak = 0.0f;
    for (int i = start; i < start + len; ++i) peak = juce::jmax (peak, std::abs (d[i]));
    const float h = peak * 0.25f;
    int crossings = 0, first = -1, last = -1;
    bool low = d[start] < 0.0f;
    for (int i = start + 1; i < start + len; ++i)
    {
        if (low && d[i] > h) { low = false; ++crossings; if (first < 0) first = i; last = i; }
        else if (! low && d[i] < -h) low = true;
    }
    if (crossings < 2) return 0.0;
    return (crossings - 1) * SR / (last - first);
}

// time until the sound has decayed to 5% of its peak
static int soundLength (const juce::AudioBuffer<float>& b)
{
    const float thr = 0.05f * b.getMagnitude (0, 0, b.getNumSamples());
    int last = 0;
    for (int i = 0; i < b.getNumSamples(); ++i)
        if (std::abs (b.getSample (0, i)) > thr) last = i;
    return last;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    // keep stem cache / helper out of the real user folder
    auto tmpHome = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("chopkey_home");
    tmpHome.deleteRecursively();
    tmpHome.createDirectory();
    setenv ("HOME", tmpHome.getFullPathName().toRawUTF8(), 1);
    setenv ("XDG_CONFIG_HOME", tmpHome.getChildFile (".config").getFullPathName().toRawUTF8(), 1);

    ChopKeyProcessor proc;
    proc.setPlayConfigDetails (2, 2, SR, BLOCK);
    proc.prepareToPlay (SR, BLOCK);

    std::cout << "Chopping\n";
    proc.setSample (makeBeat(), true);
    proc.waitForRender (2000);
    CHECK (proc.getNumSlices() == 1 && proc.getNumAssignedSlots() == 0, "a new sample starts unchopped, pads empty (ready to chop live)");
    proc.autoChop();
    auto pts = proc.getSlicePoints();
    CHECK (pts.size() == 4, "hit detection finds the 4 hits (found " + std::to_string (pts.size()) + ")");
    setParam (proc, "chopMethod", 1.0f);
    setParam (proc, "numSlices", 128.0f);
    proc.autoChop();
    CHECK (proc.getNumSlices() == 128, "grid chop can make 128 chops");
    setParam (proc, "numSlices", 16.0f);
    setParam (proc, "chopMethod", 0.0f);
    proc.autoChop();

    std::cout << "Tempo detection\n";
    {
        auto loop = makeBeat (16, 60.0 / 92.0);   // 16 beats at 92 BPM
        const double bpm = Chopper::detectTempo (loop->audio, SR);
        CHECK (std::abs (bpm - 92.0) < 0.6, "92 BPM loop detected as " + str (bpm, 2));
        proc.setSample (makeBeat (8, 0.5), true);
        CHECK (std::abs (proc.getSampleBpm() - 120.0) < 0.6, "120 BPM loop detected as " + str (proc.getSampleBpm(), 2));
    }

    std::cout << "Time stretch keeps the pitch\n";
    {
        proc.setSample (makeSine (440.0, 4.0), true);
        proc.setSampleBpm (100.0);
        setParam (proc, "mode", 2.0f);   // chromatic, root C3
        setParam (proc, "rootNote", 60.0f);
        setParam (proc, "oneShot", 1.0f);
        proc.waitForRender (5000);
        const int baseLen = proc.getPlayed()->length();

        setParam (proc, "stretch", -25.0f);            // 25% slower
        CHECK (proc.waitForRender (60000), "slow-down renders");
        const int slowLen = proc.getPlayed()->length();
        const double expect = baseLen / 0.75;
        CHECK (std::abs (slowLen - expect) / expect < 0.01, "-25% makes it 1.33x longer (" + str (slowLen / (double) baseLen, 3) + "x)");
        CHECK (std::abs (proc.getTargetBpm() - 75.0) < 0.01, "shows 75 BPM target");
        auto out = play (proc, 60, 2.0);
        const double f = frequencyOf (out, 9600, 48000);
        CHECK (std::abs (f - 440.0) < 6.0, "pitch stays at 440 Hz after slowing down (" + str (f) + " Hz)");

        setParam (proc, "stretch", 50.0f);             // faster
        proc.waitForRender (60000);
        auto fast = play (proc, 60, 1.0);
        const double ff = frequencyOf (fast, 4800, 24000);
        CHECK (std::abs (ff - 440.0) < 6.0, "pitch stays at 440 Hz after speeding up (" + str (ff) + " Hz)");
        CHECK (std::abs (proc.getPlayed()->length() - baseLen / 1.5) / (baseLen / 1.5) < 0.01, "+50% makes it 1.5x shorter");

        setParam (proc, "stretch", 0.0f);
        setParam (proc, "keyShift", 7.0f);             // up a fifth, same tempo
        proc.waitForRender (60000);
        auto ks = play (proc, 60, 1.0);
        const double fk = frequencyOf (ks, 4800, 24000);
        CHECK (std::abs (fk - 440.0 * std::pow (2.0, 7.0 / 12.0)) < 8.0, "key shift +7 plays 659 Hz (" + str (fk) + " Hz)");
        CHECK (std::abs (proc.getPlayed()->length() - baseLen) < baseLen * 0.01, "key shift keeps the length");
        setParam (proc, "keyShift", 0.0f);
        proc.waitForRender (60000);
    }

    std::cout << "Chops follow the stretch\n";
    {
        proc.setSample (makeBeat (4, 0.5), true);
        proc.autoChop();
        setParam (proc, "mode", 0.0f);
        setParam (proc, "baseNote", 48.0f);
        proc.waitForRender (5000);
        auto before = play (proc, 49, 0.8);
        const int lenBefore = soundLength (before);
        setParam (proc, "stretch", -50.0f);  // half speed
        proc.waitForRender (60000);
        auto after = play (proc, 49, 1.4);
        const int lenAfter = soundLength (after);
        CHECK (std::abs (lenAfter / (double) lenBefore - 2.0) < 0.15, "chop 2 lasts twice as long at -50% (" + str (lenAfter / (double) lenBefore, 2) + "x)");
        const double f = frequencyOf (after, 2400, 9600);
        CHECK (std::abs (f - 200.0) < 12.0, "chop 2 still at 200 Hz (" + str (f) + " Hz)");
        setParam (proc, "stretch", 0.0f);
        proc.waitForRender (60000);
    }

    std::cout << "Sync to host tempo\n";
    {
        struct FakeHead : juce::AudioPlayHead
        {
            juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (90.0); return p; }
        } head;
        proc.setPlayHead (&head);
        proc.setSampleBpm (120.0);
        setParam (proc, "sync", 1.0f);
        play (proc, -1, 0.05);
        proc.waitForRender (60000);
        CHECK (std::abs (proc.getPlayedRatio() - 120.0 / 90.0) < 0.01, "120 BPM sample follows a 90 BPM host (ratio " + str (proc.getPlayedRatio(), 3) + ")");
        setParam (proc, "sync", 0.0f);
        proc.setPlayHead (nullptr);
        proc.waitForRender (60000);
    }

    std::cout << "Pads + keys share one map\n";
    {
        proc.setSample (makeBeat (4, 0.5), true);
        proc.waitForRender (5000);
        setParam (proc, "mode", 0.0f);
        setParam (proc, "baseNote", 36.0f);
        proc.handlePendingUpdates();
        proc.autoChop();
        CHECK (proc.getPadSlice (0) == 0 && proc.getPadSlice (3) == 3 && proc.getPadSlice (4) == -1, "AUTO CHOP lays chops 1-4 on pads A01-A04");
        CHECK (proc.getSlotNote (0) == 36 && proc.getSlotNote (15) == 51 && proc.getSlotNote (16) == 52, "A01 = C1 (36) ... A16 = 51, B01 = 52");
        CHECK (proc.getSliceForNote (38) == 2, "MIDI note 38 = pad A03 = chop 3");
        auto b = play (proc, 38, 0.3);
        CHECK (std::abs (frequencyOf (b, 2400, 4800) - 90.0) < 10.0, "playing note 38 sounds like chop 3 (90 Hz)");
        proc.movePad (2, 21);   // drag A03 onto B06
        proc.handlePendingUpdates();
        CHECK (proc.getSliceForNote (36 + 21) == 2 && proc.getSliceForNote (38) == -1, "moving a pad moves its note with it (B06 = note 57)");
        proc.pressSlot (21, true);
        auto c = play (proc, -1, 0.3);
        proc.pressSlot (21, false);
        CHECK (std::abs (frequencyOf (c, 2400, 4800) - 90.0) < 10.0 && proc.getLastSlot() == 21, "clicking pad B06 on screen plays the same chop");
        proc.clearPad (21);
        CHECK (proc.getPadSlice (21) == -1, "right-click clears a pad");
    }

    std::cout << "Live chop (PLAY, then hit pads / keys)\n";
    {
        // runs the plugin without stopping anything; optional note-on in the first block
        auto run = [&] (int note, double seconds)
        {
            const int total = juce::jmax (BLOCK, (int) (seconds * SR));
            juce::AudioBuffer<float> buf (2, BLOCK);
            for (int pos = 0; pos < total; pos += BLOCK)
            {
                buf.clear();
                juce::MidiBuffer midi;
                if (pos == 0 && note >= 0) midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
                if (pos == BLOCK && note >= 0) midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
                proc.processBlock (buf, midi);
                proc.handlePendingUpdates();
            }
        };
        proc.setSample (makeBeat (4, 0.5), true);
        proc.waitForRender (5000);
        run (36, 0.0);                       // first key: starts the sample and takes its start
        CHECK (proc.getPadSlice (0) == 0, "first key (A01) starts playback and gets the start of the sample");
        run (-1, 0.0);
        CHECK (proc.isPreviewPlaying(), "the sample is playing");
        run (-1, 0.48);
        run (37, 0.5);                       // tap A02 at about 0.5 s
        run (38, 0.5);                       // tap A03 at about 1.0 s
        const auto pts = proc.getSlicePoints();
        CHECK (pts.size() == 3, "two taps made two new chops (" + std::to_string (pts.size()) + " chops)");
        if (pts.size() == 3)
        {
            const double t1 = pts[1] / SR, t2 = pts[2] / SR;
            std::cout << "    taps landed at " << t1 << " s and " << t2 << " s\n";
            CHECK (std::abs (t1 - 0.5) < 0.04 && std::abs (t2 - 1.0) < 0.04, "each chop lands where it was tapped");
        }
        CHECK (proc.getPadSlice (1) == 1 && proc.getPadSlice (2) == 2, "the tapped pads hold their new chops");
        proc.stopAllSound();
        auto a2 = play (proc, 37, 0.4);
        const double f2 = frequencyOf (a2, 2400 + (int) (0.03 * SR), 4800);
        CHECK (std::abs (f2 - 200.0) < 15.0, "A02 now plays the chop tapped at 0.5 s (200 Hz, got " + str (f2) + ")");

        proc.pressSlot (5, true);            // on-screen pad while stopped: starts playback, no chop yet
        proc.pressSlot (5, false);
        CHECK (proc.getPadSlice (5) == -1, "screen pad while stopped just starts playback");
        run (-1, 1.6);
        proc.pressSlot (5, true);            // ...then tapping it chops at ~1.5 s
        proc.pressSlot (5, false);
        CHECK (proc.getPadSlice (5) >= 0 && proc.getNumSlices() == 4, "tapping a screen pad while it plays chops too");
        proc.stopAllSound();
        proc.autoChop();
    }

    std::cout << "On-screen pads + preview\n";
    {
        proc.triggerSlice (1, true);
        auto a = play (proc, -1, 0.3);
        proc.triggerSlice (1, false);
        CHECK (rms (a) > 0.03, "clicking a chop pad plays it");
        proc.previewPlay();
        auto pv = play (proc, -1, 1.5);
        CHECK (rms (pv, 0, (int) (1.5 * SR)) > 0.03 && rms (pv, (int) (1.05 * SR), 4800) > 0.01, "PLAY runs through the whole sample");
        proc.previewStop();
        play (proc, -1, 0.1);
        CHECK (! proc.isPreviewPlaying(), "STOP ends the preview");
    }

    std::cout << "Stems (with a stand-in separator)\n";
    {
        // A fake 'demucs' that writes 4 band-split stems, to test the plumbing end to end.
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("chopkey_fake_stems");
        dir.createDirectory();
        auto runner = dir.getChildFile ("fake_demucs.py");
        runner.replaceWithText (R"PY(
import sys, os, wave, struct, math
inp, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
w = wave.open(inp, 'rb'); ch = w.getnchannels(); sr = w.getframerate(); n = w.getnframes(); sw = w.getsampwidth()
raw = w.readframes(n); w.close()
vals = [int.from_bytes(raw[i:i+3], 'little', signed=True) / 8388608.0 for i in range(0, len(raw), 3)]
mono = [sum(vals[i*ch:(i+1)*ch]) / ch for i in range(n)]
print("STAGE separating", flush=True)
a = 1 - math.exp(-2 * math.pi * 150 / sr); lp = 0.0; low = []
for i, x in enumerate(mono):
    lp += a * (x - lp); low.append(lp)
    if i % (n // 4 + 1) == 0: print(f" {int(100*i/n)}%|", file=sys.stderr, flush=True)
rest = [x - l for x, l in zip(mono, low)]
stems = {"bass": low, "drums": rest, "vocals": [0.0]*n, "other": [0.0]*n}
for name, data in stems.items():
    o = wave.open(os.path.join(out, name + ".wav"), 'wb'); o.setnchannels(2); o.setsampwidth(2); o.setframerate(sr)
    o.writeframes(b''.join(struct.pack('<hh', int(max(-1,min(1,v))*32767), int(max(-1,min(1,v))*32767)) for v in data)); o.close()
print("STAGE done", flush=True)
)PY");
        setenv ("CHOPKEY_PYTHON", "/usr/bin/python3", 1);
        setenv ("CHOPKEY_STEMS_RUNNER", runner.getFullPathName().toRawUTF8(), 1);

        // bass tone + high tone mixed
        auto mix = std::make_shared<SampleData>();
        mix->sampleRate = SR; mix->name = "mix";
        mix->audio.setSize (2, (int) SR);
        for (int i = 0; i < (int) SR; ++i)
            for (int c = 0; c < 2; ++c)
                mix->audio.setSample (c, i, 0.3f * (float) std::sin (2 * juce::MathConstants<double>::pi * 55 * i / SR)
                                          + 0.3f * (float) std::sin (2 * juce::MathConstants<double>::pi * 3000 * i / SR));
        proc.setSample (mix, true);
        proc.waitForRender (5000);
        proc.separateStems();
        const auto end = juce::Time::getMillisecondCounter() + 60000;
        while (! proc.hasStems() && juce::Time::getMillisecondCounter() < end)
        {
            juce::Thread::sleep (50);
            proc.handlePendingUpdates();
        }
        CHECK (proc.hasStems(), "stems come back from the separator");
        setParam (proc, "stemDrums", 0.0f);
        setParam (proc, "stemVocals", 0.0f);
        setParam (proc, "stemOther", 0.0f);
        proc.handlePendingUpdates();
        proc.waitForRender (5000);
        setParam (proc, "mode", 2.0f);
        proc.setSelectedSlice (0);
        proc.handlePendingUpdates();
        auto bass = play (proc, 60, 0.5);
        const double fb = frequencyOf (bass, 4800, 9600);
        CHECK (std::abs (fb - 55.0) < 8.0, "bass-only plays just the 55 Hz part (" + str (fb) + " Hz)");
        for (auto* id : { "stemDrums", "stemVocals", "stemOther" }) setParam (proc, id, 1.0f);
        proc.handlePendingUpdates();

        // cached: a second processor with the same project gets the stems without running again
        juce::MemoryBlock st;
        proc.getStateInformation (st);
        ChopKeyProcessor p3;
        p3.setPlayConfigDetails (2, 2, SR, BLOCK);
        p3.prepareToPlay (SR, BLOCK);
        p3.setStateInformation (st.getData(), (int) st.getSize());
        CHECK (p3.hasStems(), "stems reload from the cache with the project");
        unsetenv ("CHOPKEY_STEMS_RUNNER");
        setParam (proc, "mode", 0.0f);
    }

    std::cout << "Save / reload\n";
    {
        proc.setSample (makeBeat(), true);
        proc.autoChop();
        proc.setSliceTune (2, -3.0f);
        proc.assignPad (40, 1);
        setParam (proc, "stretch", 10.0f);
        proc.waitForRender (60000);
        juce::MemoryBlock state;
        proc.getStateInformation (state);
        ChopKeyProcessor proc2;
        proc2.setPlayConfigDetails (2, 2, SR, BLOCK);
        proc2.prepareToPlay (SR, BLOCK);
        proc2.setStateInformation (state.getData(), (int) state.getSize());
        proc2.waitForRender (60000);
        CHECK (proc2.getSample() != nullptr && proc2.getSample()->length() == proc.getSample()->length(), "sample saved with the project");
        CHECK (proc2.getSlicePoints() == proc.getSlicePoints(), "chops saved");
        CHECK (std::abs (proc2.getSliceTune (2) + 3.0f) < 0.01f, "per-chop tune saved");
        CHECK (proc2.getPadSlice (40) == 1, "pad assignments saved (C09)");
        CHECK (std::abs (proc2.getPlayedRatio() - proc.getPlayedRatio()) < 0.001, "tempo stretch restored");
        CHECK (rms (play (proc2, proc2.getSlotNote (0), 0.3)) > 0.05 && proc2.getNumSlices() == proc.getNumSlices(), "reloaded project plays pad A01");
        setParam (proc, "stretch", 0.0f);
        proc.waitForRender (60000);
    }

    std::cout << "Export\n";
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("chopkey_export");
        dir.deleteRecursively();
        juce::String err;
        const int want = proc.getNumSlices();
        CHECK (proc.exportSlices (dir, err) == want && dir.getNumberOfChildFiles (juce::File::findFiles) == want,
               "exports one WAV per chop (" + std::to_string (want) + ")");
    }

    std::cout << "UI snapshots\n";
    {
        // a busier, more colourful sample for the pictures
        auto pic = std::make_shared<SampleData>();
        pic->sampleRate = SR;
        pic->name = "Valley Loop";
        const int len = (int) (SR * 8.0);
        pic->audio.setSize (2, len);
        pic->audio.clear();
        juce::Random rng (7);
        for (int beat = 0; beat < 16; ++beat)
        {
            const int start = (int) (beat * 0.5 * SR);
            const int kind = beat % 4;
            for (int i = 0; i < (int) (0.45 * SR) && start + i < len; ++i)
            {
                const double t = i / SR;
                float v = 0;
                if (kind == 0) v = 0.8f * (float) (std::exp (-t * 9) * std::sin (2 * juce::MathConstants<double>::pi * (50 + 80 * std::exp (-t * 30)) * t));
                if (kind == 1) v = 0.5f * (float) std::exp (-t * 25) * (rng.nextFloat() * 2 - 1);
                if (kind == 2) v = 0.45f * (float) (std::exp (-t * 3) * (std::sin (2 * juce::MathConstants<double>::pi * 330 * t) + 0.5 * std::sin (2 * juce::MathConstants<double>::pi * 495 * t)));
                if (kind == 3) v = 0.35f * (float) std::exp (-t * 40) * (rng.nextFloat() * 2 - 1) * (float) std::sin (2 * juce::MathConstants<double>::pi * 7000 * t);
                for (int c = 0; c < 2; ++c) pic->audio.addSample (c, start + i, v);
            }
        }
        setParam (proc, "numSlices", 32.0f);
        proc.setSample (pic, true);
        proc.autoChop();
        proc.waitForRender (5000);
        proc.setSelectedSlice (5);
        setParam (proc, "stretch", -25.0f);
        proc.waitForRender (60000);

        auto shoot = [&] (const char* envName, const char* def)
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
            ed->setVisible (true);
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            juce::File out (juce::SystemStats::getEnvironmentVariable (envName, def));
            out.deleteFile();
            juce::FileOutputStream os (out);
            juce::PNGImageFormat png;
            return png.writeImageToStream (img, os) ? out.getFullPathName() : juce::String();
        };
        auto full = shoot ("CHOPKEY_SNAPSHOT", "/tmp/chopkey_ui.png");
        CHECK (full.isNotEmpty(), "full UI rendered to " + full.toStdString());

        proc.setUiFlag ("showChopPads", false);
        proc.setUiFlag ("showKeys", false);
        proc.setUiFlag ("showOptions", true);
        auto alt = shoot ("CHOPKEY_SNAPSHOT2", "/tmp/chopkey_ui2.png");
        CHECK (alt.isNotEmpty(), "MPC-only + options view rendered to " + alt.toStdString());
        proc.setUiFlag ("showChopPads", true);
        proc.setUiFlag ("showKeys", true);
        proc.setUiFlag ("showOptions", false);
    }

    std::cout << (failures == 0 ? "\nALL TESTS PASSED\n" : "\nFAILURES: " + std::to_string (failures) + "\n");
    return failures == 0 ? 0 : 1;
}
