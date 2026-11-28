// Direct checks of the ChopKey MPC engine. Build natively against the MPC SDK framework:
//   c++ -std=c++17 -O2 -I<sdk>/framework -Impc/ChopKey/src mpc/tests/engine_test.cpp -o engine_test
//   MPC_PLUGIN_FOLDER=mpc/ChopKey ./engine_test
#define private public
#include "ChopKey.cpp"
#undef private
#include <cstdio>
static int fails = 0;
#define CHECK(c, m) do { std::printf("  %s  %s\n", (c) ? "PASS" : "FAIL", m); if (!(c)) ++fails; } while (0)

static std::vector<float> renderNote (ChopKey& p, int note, int frames, int vel = 110)
{
    std::vector<float> L ((size_t) frames, 0.0f), R ((size_t) frames, 0.0f);
    int done = 0; bool sent = false;
    while (done < frames)
    {
        const int n = std::min (128, frames - done);
        float* outs[2] = { L.data() + done, R.data() + done };
        mpc::MidiEvent ev = mpc::MidiEvent::noteOn (0, note, vel);
        mpc::ProcessContext ctx; ctx.outputs = outs; ctx.numOutputs = 2; ctx.numFrames = n; ctx.sampleRate = 44100;
        if (! sent) { ctx.midi = &ev; ctx.numMidiEvents = 1; sent = true; }
        p.process (ctx);
        done += n;
    }
    p.reset();
    return L;
}
static double rms (const std::vector<float>& v, int a = 0, int b = -1) { if (b < 0) b = (int) v.size(); double s = 0; for (int i = a; i < b; ++i) s += v[(size_t) i] * v[(size_t) i]; return std::sqrt (s / std::max (1, b - a)); }
static double freq (const std::vector<float>& d, int a, int n)
{
    float pk = 0; for (int i = a; i < a + n; ++i) pk = std::max (pk, std::fabs (d[(size_t) i]));
    const float h = pk * 0.25f; int c = 0, f = -1, l = -1; bool low = d[(size_t) a] < 0;
    for (int i = a + 1; i < a + n; ++i) { if (low && d[(size_t) i] > h) { low = false; ++c; if (f < 0) f = i; l = i; } else if (! low && d[(size_t) i] < -h) low = true; }
    return c < 2 ? 0 : (c - 1) * 44100.0 / (l - f);
}

int main()
{
    ChopKey p;
    p.prepare (44100, 128);
    std::printf ("samples loaded: %zu (%s, %s)\n", p.samples_.size(), p.samples_[0].name.c_str(), p.samples_.size() > 1 ? p.samples_[1].name.c_str() : "-");
    CHECK (p.samples_.size() == 2, "both demo WAVs load from Content/Samples");
    std::printf ("hit candidates in Demo Beat: %zu\n", p.samples_[0].candPos.size());

    p.updateChops();
    std::printf ("chops (Hits, 16, 50%%): %d\n", p.numChops_);
    CHECK (p.numChops_ == 16, "Demo Beat (16 hits) chops into 16 at default settings");
    const double step = 60.0 / 92 / 2 * 44100;
    bool aligned = true;
    for (int i = 0; i < p.numChops_; ++i) aligned = aligned && p.points_[i] <= i * step + 10 && i * step - p.points_[i] < 0.004 * 44100;
    CHECK (aligned, "every chop starts 0-4 ms before its hit (never cuts the attack)");

    p.set (kChops, 8); p.updateChops();
    CHECK (p.numChops_ == 8, "Chops = 8 keeps the 8 strongest hits");
    p.set (kChopBy, 1); p.set (kChops, 32); p.updateChops();
    CHECK (p.numChops_ == 32, "Grid 32 makes 32 equal chops");
    p.set (kChopBy, 0); p.set (kChops, 16); p.set (kSens, 0); p.updateChops();
    std::printf ("chops at 0%% sensitivity: %d\n", p.numChops_);
    CHECK (p.numChops_ < 16 && p.numChops_ >= 4, "Sensitivity 0% keeps only the big hits");
    p.set (kSens, 50); p.updateChops();

    auto a = renderNote (p, 36, 22050), b = renderNote (p, 37, 22050), off = renderNote (p, 35, 4410);
    auto pk = [] (const std::vector<float>& v) { float m = 0; for (float x : v) m = std::max (m, std::fabs (x)); return m; };
    CHECK (pk (a) > 0.1 && pk (b) > 0.03, "First Note C1 plays chop 1, C#1 plays chop 2");
    CHECK (rms (off) < 1e-6, "note below First Note is silent");

    p.set (kPadMap, 1); p.updateChops();
    auto pad1 = renderNote (p, 37, 8000), pad2 = renderNote (p, 36, 8000);
    CHECK (rms (pad1) > 0.02 && rms (pad2) > 0.02, "MPC Pads map: A01 (note 37) and A02 (note 36) both play");
    p.set (kPadMap, 0);

    // pitch: chromatic mode on Demo Keys, chord stab -> check a pure tone instead with the keys sample's first chop
    p.set (kSample, 1); p.set (kKeyMode, 1); p.set (kChop, 1); p.set (kRoot, 60); p.updateChops();
    auto root = renderNote (p, 60, 30000), up = renderNote (p, 72, 30000);
    CHECK (rms (root) > 0.02 && rms (up) > 0.02, "Chromatic mode plays the chosen chop on any key");
    const double fr = freq (root, 4000, 8000), fu = freq (up, 2000, 4000);
    std::printf ("  root period-freq %.1f Hz, +12 %.1f Hz\n", fr, fu);
    CHECK (fu > fr * 1.8 && fu < fr * 2.2, "an octave up plays twice as fast");

    // state: sample remembered by name
    std::vector<uint8_t> st; p.saveExtraState (st);
    p.set (kSample, 0); p.loadExtraState (st.data(), st.size());
    CHECK (p.getInt (kSample) == 1, "saved project remembers the sample by its file name");

    // mono / one-shot / reverse sanity
    p.set (kKeyMode, 0); p.set (kSample, 0); p.set (kReverse, 1); p.updateChops();
    auto rv = renderNote (p, 36, 22050);
    CHECK (rms (rv) > 0.02, "Reverse plays");
    p.set (kReverse, 0);

    std::printf (fails == 0 ? "\nALL MPC ENGINE TESTS PASSED\n" : "\nFAILURES: %d\n", fails);
    return fails ? 1 : 0;
}
