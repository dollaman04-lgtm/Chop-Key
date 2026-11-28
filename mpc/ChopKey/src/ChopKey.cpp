// ChopKey for MPC - an MPC standalone instrument plugin by JR Audio
//
// The MPC version of the ChopKey sampler. It loads the WAV files you put in the plugin's
// Content/Samples folder, chops the chosen one automatically (at the hits, or on a grid)
// and plays the chops from the pads and keys.
//
// Signal flow (per voice):
//   sample chop -> 4-point interpolated playback (pitch from key + Tune/Fine/bend)
//               -> bipolar filter (left = low-pass, right = high-pass)
//               -> ADSR x velocity -> mix -> Volume
//
// Key modes:
//   Slice     - one chop per note. Pad Map "Keys": chop 1 on First Note, chop 2 one note up...
//               Pad Map "MPC Pads": chops 1-16 on the classic MPC pad notes (A01-A16).
//   Chromatic - the chop chosen with "Chop" plays across all notes, pitched from Root Note.
//
// MPC limits this version respects (see README): no recording (instruments get no audio input),
// samples come only from the plugin's Content/Samples folder, no tempo-stretch or stems.
//
// Realtime rules: all files are read and analysed in the constructor. process() never
// allocates, locks or touches files.

#include "mpc_plugin.h"
#include "dsp/adsr.h"
#include "dsp/svf.h"
#include "dsp/wav.h"

#include <algorithm>
#include <cmath>
#include <dirent.h>
#include <string>
#include <vector>

namespace {

enum ParamIndex
{
    kVolume = 0,   // dB (parameter 0: harmless when the MPC nudges it)
    kSample,       // which WAV from Content/Samples
    kChopBy,       // Hits / Grid
    kChops,        // how many chops (max for Hits, exact for Grid)
    kSens,         // hit detection sensitivity %
    kKeyMode,      // Slice / Chromatic
    kPadMap,       // Keys (chromatic from First Note) / MPC Pads (classic pad notes)
    kFirstNote,    // note of chop 1 in Slice + Keys
    kChop,         // chop played in Chromatic mode
    kRoot,         // original-pitch note in Chromatic mode
    kTune,         // semitones
    kFine,         // cents
    kAttack,       // ms
    kDecay,        // ms
    kSustain,      // %
    kRelease,      // ms
    kFilter,       // -100 low-pass .. 0 off .. +100 high-pass
    kReso,         // %
    kVelocity,     // velocity sensitivity %
    kOneShot,      // play to the end after note-off
    kReverse,
    kMono,         // a new hit cuts the previous one
    kLoop,         // loop the chop while held
    kNumParams
};

constexpr int kMaxChops      = 64;
constexpr int kMaxCandidates = 256;
constexpr int kNumVoices     = 16;
constexpr int kMaxSamples    = 64;
constexpr double kMaxSeconds = 90.0;            // per file
constexpr long kMaxTotalFrames = 44100L * 240;  // all files together (~4 min of audio)

// Classic MPC pad notes, pads A01..A16
constexpr int kMpcPadNotes[16] = { 37, 36, 42, 82, 40, 38, 46, 44, 48, 47, 45, 43, 49, 55, 51, 53 };

const char* kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

std::string noteName(int n)
{
    n = mpc::clamp(n, 0, 127);
    return std::string(kNoteNames[n % 12]) + std::to_string(n / 12 - 2);   // MPC naming: 60 = C3
}

struct Sample
{
    std::string name;
    std::vector<float> left, right;   // right empty for mono
    double rate = 44100.0;
    int frames = 0;
    // hit candidates found once at load (position order) and their strengths
    std::vector<int> candPos;
    std::vector<float> candStrength;
    std::vector<int> byStrength;      // candidate indices, strongest first
};

float monoAt (const Sample& s, int i)
{
    return s.right.empty() ? s.left[(size_t) i] : 0.5f * (s.left[(size_t) i] + s.right[(size_t) i]);
}

int snapToZero (const Sample& s, int pos, int radius)
{
    for (int d = 0; d <= radius; ++d)
        for (int sign : { -1, 1 })
        {
            const int i = pos + sign * d;
            if (i <= 0 || i >= s.frames) continue;
            const float a = monoAt (s, i - 1), b = monoAt (s, i);
            if ((a <= 0.0f && b >= 0.0f) || (a >= 0.0f && b <= 0.0f)) return i;
        }
    return pos;
}

// Finds every possible hit once (at the most sensitive setting); the Sensitivity and Chops
// knobs then pick from this list in real time.
void analyse (Sample& s)
{
    s.candPos.clear(); s.candStrength.clear(); s.byStrength.clear();
    if (s.frames < 64) return;
    const int hop = std::max (32, (int) (s.rate * 0.005));
    const int win = hop * 2;
    const int numFrames = std::max (1, (s.frames - win) / hop + 1);
    // Two energy curves: the full sound, and its high end (first difference), so quiet
    // hi-hats over a booming kick tail still count as hits.
    std::vector<float> db ((size_t) numFrames), dbHi ((size_t) numFrames);
    float peak = -200.0f, peakHi = -200.0f;
    for (int f = 0; f < numFrames; ++f)
    {
        double e = 0.0, eh = 0.0;
        const int st = f * hop, en = std::min (s.frames, st + win);
        float prev = st > 0 ? monoAt (s, st - 1) : 0.0f;
        for (int i = st; i < en; ++i)
        {
            const float x = monoAt (s, i);
            e += (double) x * x;
            eh += (double) (x - prev) * (x - prev);
            prev = x;
        }
        e /= std::max (1, en - st);
        eh /= std::max (1, en - st);
        db[(size_t) f] = (float) (10.0 * std::log10 (e + 1.0e-12));
        dbHi[(size_t) f] = (float) (10.0 * std::log10 (eh + 1.0e-12));
        peak = std::max (peak, db[(size_t) f]);
        peakHi = std::max (peakHi, dbHi[(size_t) f]);
    }
    auto rise = [&] (const std::vector<float>& curve, float top, int f)
    {
        float past = 0.0f; int n = 0;
        for (int k = std::max (0, f - 4); k < f; ++k) { past += curve[(size_t) k]; ++n; }
        past /= (float) std::max (1, n);
        return curve[(size_t) f] > top - 45.0f ? std::max (0.0f, curve[(size_t) f] - past) : 0.0f;
    };
    std::vector<float> onset ((size_t) numFrames, 0.0f);
    for (int f = 1; f < numFrames; ++f)
        onset[(size_t) f] = std::max (rise (db, peak, f), 0.8f * rise (dbHi, peakHi, f));
    const float minRise = 2.5f;   // most sensitive setting
    const int minGap = std::max (1, (int) (0.07 * s.rate / hop));
    struct Hit { int frame; float strength; };
    std::vector<Hit> hits;
    int last = -minGap;
    for (int f = 1; f + 1 < numFrames; ++f)
    {
        const float o = onset[(size_t) f];
        if (o < minRise || o < onset[(size_t) f - 1] || o < onset[(size_t) f + 1]) continue;
        if (f - last < minGap)
        {
            if (! hits.empty() && o > hits.back().strength) { hits.back() = { f, o }; last = f; }
            continue;
        }
        hits.push_back ({ f, o });
        last = f;
    }
    if ((int) hits.size() > kMaxCandidates)
    {
        std::sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.strength > b.strength; });
        hits.resize (kMaxCandidates);
        std::sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.frame < b.frame; });
    }
    for (auto& h : hits)
    {
        // The hit is somewhere in this frame's window: find where the sound actually starts
        // (first sample above 10% of the local peak), back off 1.5 ms, then snap to a zero crossing.
        const int lo = std::max (0, h.frame * hop - hop), hi = std::min (s.frames, h.frame * hop + 3 * hop);
        // Uses the sample-to-sample change, so a booming tail from the previous hit doesn't count.
        float localPeak = 0.0f;
        for (int i = std::max (1, lo); i < hi; ++i) localPeak = std::max (localPeak, std::fabs (monoAt (s, i) - monoAt (s, i - 1)));
        int startAt = h.frame * hop;
        for (int i = std::max (1, lo); i < hi; ++i)
            if (std::fabs (monoAt (s, i) - monoAt (s, i - 1)) >= 0.2f * localPeak) { startAt = i; break; }
        const int pos = snapToZero (s, std::max (0, startAt - (int) (s.rate * 0.0015)), (int) (s.rate * 0.001));
        if (pos > 64 && pos < s.frames - 64)
        {
            s.candPos.push_back (pos);
            s.candStrength.push_back (h.strength);
        }
    }
    s.byStrength.resize (s.candPos.size());
    for (size_t i = 0; i < s.byStrength.size(); ++i) s.byStrength[i] = (int) i;
    std::sort (s.byStrength.begin(), s.byStrength.end(),
               [&] (int a, int b) { return s.candStrength[(size_t) a] > s.candStrength[(size_t) b]; });
}

// A short built-in loop so the plugin still makes sound if Content/Samples is empty.
Sample makeFallback()
{
    Sample s;
    s.name = "Built-in Beat";
    s.rate = 44100.0;
    const double beat = 60.0 / 92.0;
    s.frames = (int) (s.rate * beat * 8);
    s.left.assign ((size_t) s.frames, 0.0f);
    uint32_t rng = 12345u;
    for (int b = 0; b < 8; ++b)
    {
        const int start = (int) (b * beat * s.rate);
        for (int i = 0; i < (int) (0.4 * s.rate) && start + i < s.frames; ++i)
        {
            const double t = i / s.rate;
            rng = rng * 1664525u + 1013904223u;
            const float noise = (float) ((rng >> 9) & 0xFFFF) / 32768.0f - 1.0f;
            float v;
            if (b % 2 == 0) v = (float) (0.9 * std::exp (-t * 8.0) * std::sin (2.0 * 3.14159265 * (48.0 + 90.0 * std::exp (-t * 25.0)) * t));
            else            v = 0.6f * (float) std::exp (-t * 18.0) * noise + 0.3f * (float) (std::exp (-t * 12.0) * std::sin (2.0 * 3.14159265 * 190.0 * t));
            s.left[(size_t) (start + i)] += v;
        }
    }
    analyse (s);
    return s;
}

struct Voice
{
    bool active = false;
    int note = -1;
    int sample = 0;
    int start = 0, end = 0;
    double pos = 0.0;
    float baseSemis = 0.0f;
    float velGain = 1.0f;
    bool reverse = false, oneShot = true, loop = false;
    bool choking = false;
    float chokeGain = 1.0f;
    uint32_t order = 0;
    mpc::dsp::ADSR env;
    mpc::dsp::SVF filtL, filtR;
};

float hermite (const float* d, double pos, int lo, int hi)
{
    const int i = (int) std::floor (pos);
    const float f = (float) (pos - i);
    auto at = [&] (int k) { return d[mpc::clamp (k, lo, hi - 1)]; };
    const float xm1 = at (i - 1), x0 = at (i), x1 = at (i + 1), x2 = at (i + 2);
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

} // namespace

class ChopKey : public mpc::Plugin
{
public:
    ChopKey() : mpc::Plugin (makeInfo())
    {
        loadSamples();

        std::vector<std::string> names;
        for (auto& s : samples_) names.push_back (s.name);

        addParam (mpc::floatParam ("volume",   "Volume",     -40.0f, 6.0f, -3.0f, "dB", 1));
        addParam (mpc::choiceParam ("sample",  "Sample",     names, 0));
        addParam (mpc::choiceParam ("chopby",  "Chop By",    { "Hits", "Grid" }, 0));
        addParam (mpc::intParam   ("chops",    "Chops",      2, kMaxChops, 16));
        addParam (mpc::floatParam ("sens",     "Sensitivity", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam (mpc::choiceParam ("keymode", "Key Mode",   { "Slice", "Chromatic" }, 0));
        addParam (mpc::choiceParam ("padmap",  "Pad Map",    { "Keys", "MPC Pads" }, 0));
        addParam (mpc::intParam   ("first",    "First Note", 0, 127, 36));
        addParam (mpc::intParam   ("chop",     "Chop",       1, kMaxChops, 1));
        addParam (mpc::intParam   ("root",     "Root Note",  0, 127, 60));
        addParam (mpc::intParam   ("tune",     "Tune",       -24, 24, 0, "st"));
        addParam (mpc::floatParam ("fine",     "Fine",       -100.0f, 100.0f, 0.0f, "ct", 0));
        addParam (mpc::logParam   ("attack",   "Attack",     0.5f, 2000.0f, 1.0f, "ms", 1));
        addParam (mpc::logParam   ("decay",    "Decay",      5.0f, 5000.0f, 500.0f, "ms", 0));
        addParam (mpc::floatParam ("sustain",  "Sustain",    0.0f, 100.0f, 100.0f, "%", 0));
        addParam (mpc::logParam   ("release",  "Release",    5.0f, 5000.0f, 30.0f, "ms", 0));
        addParam (mpc::floatParam ("filter",   "Filter",     -100.0f, 100.0f, 0.0f, "", 0));
        addParam (mpc::floatParam ("reso",     "Resonance",  0.0f, 100.0f, 10.0f, "%", 0));
        addParam (mpc::floatParam ("velocity", "Velocity",   0.0f, 100.0f, 70.0f, "%", 0));
        addParam (mpc::boolParam  ("oneshot",  "One Shot",   true));
        addParam (mpc::boolParam  ("reverse",  "Reverse",    false));
        addParam (mpc::boolParam  ("mono",     "Mono",       false));
        addParam (mpc::boolParam  ("loop",     "Loop",       false));

        //                vol  smp chopBy chops sens key pad first chop root tune fine att  dec  sus  rel  filt reso vel  one rev mono loop
        addProgram ("Init",          { -3, 0, 0, 16, 50, 0, 0, 36, 1, 60, 0, 0, 1,   500, 100, 30,  0,   10, 70, 1, 0, 0, 0 });
        addProgram ("MPC Pad Notes", { -3, 0, 0, 16, 50, 0, 1, 36, 1, 60, 0, 0, 1,   500, 100, 30,  0,   10, 70, 1, 0, 0, 0 });
        addProgram ("Chop On Keys",  { -3, 0, 0, 16, 50, 1, 0, 36, 1, 60, 0, 0, 2,   500, 100, 120, 0,   10, 70, 0, 0, 0, 0 });
        addProgram ("Dusty Lo-Fi",   { -3, 0, 0, 16, 50, 0, 0, 36, 1, 60, -2, 0, 1,  500, 100, 40,  -45, 25, 70, 1, 0, 1, 0 });
        addProgram ("Reverse Hits",  { -3, 0, 0, 16, 50, 0, 0, 36, 1, 60, 0, 0, 1,   500, 100, 30,  0,   10, 70, 1, 1, 0, 0 });
        addProgram ("Grid 32",       { -3, 0, 1, 32, 50, 0, 0, 36, 1, 60, 0, 0, 1,   500, 100, 30,  0,   10, 70, 1, 0, 1, 0 });
    }

    void prepare (double sampleRate, int) override
    {
        sampleRate_ = sampleRate;
        for (Voice& v : voices_)
        {
            v.env.setSampleRate (sampleRate);
            v.filtL.setSampleRate (sampleRate);
            v.filtR.setSampleRate (sampleRate);
        }
        reset();
    }

    void reset() override
    {
        for (Voice& v : voices_) { v.active = false; v.env.reset(); v.filtL.reset(); v.filtR.reset(); }
        bend_ = 0.0f;
        gain_ = dbToGain (get (kVolume));
        cacheKey_ = -1;   // re-chop on the next block
    }

    void process (mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        updateChops();

        int frame = 0, mi = 0;
        while (frame < n)
        {
            while (mi < ctx.numMidiEvents && ctx.midi[mi].sampleOffset <= frame)
                handleMidi (ctx.midi[mi++]);
            int segEnd = n;
            if (mi < ctx.numMidiEvents)
                segEnd = mpc::clamp (ctx.midi[mi].sampleOffset, frame + 1, n);
            render (outL, outR, frame, segEnd);
            frame = segEnd;
        }

        const float target = dbToGain (get (kVolume));
        for (int i = 0; i < n; ++i)
        {
            gain_ += 0.002f * (target - gain_);
            outL[i] = flush (outL[i] * gain_);
            if (outR) outR[i] = flush (outR[i] * gain_);
        }
    }

    bool formatValue (int index, float v, std::string& out) override
    {
        if (index == kFirstNote || index == kRoot) { out = noteName ((int) std::lround (v)); return true; }
        if (index == kFilter)
        {
            const int a = (int) std::lround (std::fabs (v));
            out = a <= 1 ? std::string ("Off") : (v < 0 ? "LP " : "HP ") + std::to_string (a);
            return true;
        }
        if (index == kTune) { const int t = (int) std::lround (v); out = (t > 0 ? "+" : "") + std::to_string (t) + " st"; return true; }
        return false;
    }

    // Remember the chosen file by name, so adding files to the folder later doesn't change it.
    void saveExtraState (std::vector<uint8_t>& out) override
    {
        const int idx = mpc::clamp (getInt (kSample), 0, (int) samples_.size() - 1);
        const std::string& name = samples_[(size_t) idx].name;
        out.assign (name.begin(), name.end());
    }

    void loadExtraState (const uint8_t* data, size_t size) override
    {
        const std::string name (reinterpret_cast<const char*> (data), size);
        for (size_t i = 0; i < samples_.size(); ++i)
            if (samples_[i].name == name) { set (kSample, (float) i); break; }
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name         = "ChopKey";
        info.vendor       = "JR Audio";
        info.uniqueId     = MPC_FOURCC ('J', 'R', 'C', 'k');
        info.version      = 1000;
        info.isInstrument = true;
        info.numInputs    = 0;
        info.numOutputs   = 2;
        return info;
    }

    static float dbToGain (float dB) { return std::pow (10.0f, dB / 20.0f); }
    // No denormals on the MPC, and a soft limiter above -1 dB so stacked pad hits never clip.
    static float flush (float x)
    {
        const float a = std::fabs (x);
        if (a < 1.0e-20f) return 0.0f;
        if (a <= 0.89f) return x;
        const float limited = 0.89f + 0.1f * std::tanh ((a - 0.89f) / 0.1f);
        return x < 0.0f ? -limited : limited;
    }

    void loadSamples()
    {
        std::vector<std::string> files;
        const std::string dir = mpc::contentPath ("Samples");
        if (DIR* d = opendir (dir.c_str()))
        {
            while (dirent* e = readdir (d))
            {
                std::string f = e->d_name;
                if (f.size() > 4 && f[0] != '.')
                {
                    std::string ext = f.substr (f.size() - 4);
                    for (auto& c : ext) c = (char) std::tolower ((unsigned char) c);
                    if (ext == ".wav") files.push_back (f);
                }
            }
            closedir (d);
        }
        std::sort (files.begin(), files.end());

        long total = 0;
        for (const auto& f : files)
        {
            if ((int) samples_.size() >= kMaxSamples) break;
            dsp::WavData w;
            if (! dsp::loadWav (dir + "/" + f, w) || w.numFrames() < 64) continue;
            Sample s;
            s.name = f.substr (0, f.size() - 4);
            if (s.name.size() > 24) s.name = s.name.substr (0, 24);
            s.rate = w.sampleRate > 0 ? w.sampleRate : 44100.0;
            s.frames = (int) std::min ((double) w.numFrames(), s.rate * kMaxSeconds);
            if (total + s.frames > kMaxTotalFrames) { mpc::log ("ChopKey: skipping %s (memory limit)", f.c_str()); continue; }
            s.left.assign (w.channels[0].begin(), w.channels[0].begin() + s.frames);
            if (w.numChannels() > 1)
                s.right.assign (w.channels[1].begin(), w.channels[1].begin() + s.frames);
            analyse (s);
            total += s.frames;
            samples_.push_back (std::move (s));
        }
        if (samples_.empty())
            samples_.push_back (makeFallback());
    }

    // Recompute the chop points when the sample / chop settings change. Fixed arrays only.
    void updateChops()
    {
        const int sIdx = mpc::clamp (getInt (kSample), 0, (int) samples_.size() - 1);
        const int by = getInt (kChopBy);
        const int count = mpc::clamp (getInt (kChops), 2, kMaxChops);
        const int sens = (int) std::lround (get (kSens));
        const int key = ((sIdx * 2 + by) * 128 + count) * 128 + sens;
        if (key == cacheKey_) return;
        cacheKey_ = key;
        chopSample_ = sIdx;

        const Sample& s = samples_[(size_t) sIdx];
        numChops_ = 0;
        points_[numChops_++] = 0;
        if (by == 1)
        {
            for (int i = 1; i < count; ++i)
                points_[numChops_++] = snapToZero (s, (int) ((long long) s.frames * i / count), 256);
        }
        else
        {
            const float x = 1.0f - (float) sens / 100.0f;
            const float threshold = 2.5f + 45.0f * x * x;   // 0% = only big hits, 100% = everything
            bool chosen[kMaxCandidates] = {};
            int picked = 0;
            for (int c : s.byStrength)
            {
                if (picked >= count - 1) break;
                if (s.candStrength[(size_t) c] < threshold) break;   // list is strongest first
                chosen[c] = true;
                ++picked;
            }
            for (size_t c = 0; c < s.candPos.size() && numChops_ < kMaxChops; ++c)
                if (chosen[c] && s.candPos[c] > points_[numChops_ - 1] + 64)
                    points_[numChops_++] = s.candPos[c];
        }
        points_[numChops_] = s.frames;   // end of the last chop
    }

    int chopForNote (int note, float& semis) const
    {
        semis = 0.0f;
        if (getInt (kKeyMode) == 1)   // Chromatic
        {
            semis = (float) (note - getInt (kRoot));
            return mpc::clamp (getInt (kChop) - 1, 0, numChops_ - 1);
        }
        if (getInt (kPadMap) == 1)    // MPC Pads
        {
            for (int k = 0; k < 16; ++k)
                if (kMpcPadNotes[k] == note) return k < numChops_ ? k : -1;
            return -1;
        }
        const int i = note - getInt (kFirstNote);
        return (i >= 0 && i < numChops_) ? i : -1;
    }

    void handleMidi (const mpc::MidiEvent& e)
    {
        if (e.isNoteOn())
        {
            float semis;
            const int chop = chopForNote (e.note(), semis);
            if (chop < 0) return;
            if (getBool (kMono))
                for (Voice& v : voices_) if (v.active) { v.choking = true; }

            Voice& v = freeVoice();
            const float velAmt = get (kVelocity) / 100.0f;
            v.active = true;
            v.note = e.note();
            v.sample = chopSample_;
            v.start = points_[chop];
            v.end = points_[chop + 1];
            v.reverse = getBool (kReverse);
            v.oneShot = getBool (kOneShot);
            v.loop = getBool (kLoop);
            v.pos = v.reverse ? (double) (v.end - 1) : (double) v.start;
            v.baseSemis = semis;
            v.velGain = (1.0f - velAmt) + velAmt * (float) e.velocity() / 127.0f;
            v.choking = false;
            v.chokeGain = 1.0f;
            v.order = ++counter_;
            v.filtL.reset(); v.filtR.reset();
            v.env.reset();
            v.env.set (get (kAttack), get (kDecay), get (kSustain) / 100.0f, get (kRelease));
            v.env.noteOn();
        }
        else if (e.isNoteOff())
        {
            for (Voice& v : voices_)
                if (v.active && v.note == e.note() && (! v.oneShot || v.loop))
                    v.env.noteOff();
        }
        else if (e.isAllNotesOff())
        {
            for (Voice& v : voices_) if (v.active) v.env.noteOff();
        }
        else if (e.isPitchBend())
            bend_ = (float) e.pitchBend() / 8192.0f;
    }

    Voice& freeVoice()
    {
        Voice* best = &voices_[0];
        for (Voice& v : voices_)
        {
            if (! v.active) return v;
            if (v.order < best->order) best = &v;
        }
        return *best;
    }

    void render (float* outL, float* outR, int from, int to)
    {
        const float tune = (float) getInt (kTune) + get (kFine) / 100.0f + bend_ * 2.0f;
        const float filt = get (kFilter);
        const bool filterOn = std::fabs (filt) > 1.0f;
        const float amount = std::fabs (filt) / 100.0f;
        const float cutoff = filt < 0 ? 20000.0f * std::exp2 (-amount * 9.5f) : 20.0f * std::exp2 (amount * 9.0f);
        const auto mode = filt < 0 ? mpc::dsp::SVF::Mode::Lowpass : mpc::dsp::SVF::Mode::Highpass;
        const float reso = get (kReso) / 100.0f * 0.9f;
        const float chokeStep = 1.0f / (float) (0.004 * sampleRate_);
        const float attack = get (kAttack), decay = get (kDecay), sustain = get (kSustain) / 100.0f, release = get (kRelease);

        for (Voice& v : voices_)
        {
            if (! v.active) continue;
            const Sample& s = samples_[(size_t) v.sample];
            const float* L = s.left.data();
            const float* R = s.right.empty() ? L : s.right.data();
            const double inc = std::exp2 ((v.baseSemis + tune) / 12.0) * s.rate / sampleRate_;
            const double span = (double) (v.end - v.start);
            v.env.set (attack, decay, sustain, release);
            if (filterOn) { v.filtL.set (cutoff, reso); v.filtR.set (cutoff, reso); }

            for (int i = from; i < to; ++i)
            {
                if (v.reverse ? v.pos < v.start : v.pos >= v.end)
                {
                    if (v.loop && span > 1.0) v.pos += v.reverse ? span : -span;
                    else { v.active = false; break; }
                }
                float l = hermite (L, v.pos, v.start, v.end);
                float r = (R == L) ? l : hermite (R, v.pos, v.start, v.end);
                if (filterOn)
                {
                    l = v.filtL.process (l, mode);
                    r = v.filtR.process (r, mode);
                }
                float g = v.env.process() * v.velGain;
                if (! v.loop)
                {
                    const double remain = (v.reverse ? v.pos - v.start : v.end - v.pos) / inc;
                    if (remain < 48.0) g *= (float) std::max (0.0, remain / 48.0);
                }
                if (v.choking)
                {
                    v.chokeGain -= chokeStep;
                    if (v.chokeGain <= 0.0f) { v.active = false; break; }
                    g *= v.chokeGain;
                }
                outL[i] += l * g;
                if (outR) outR[i] += r * g;
                v.pos += v.reverse ? -inc : inc;
                if (! v.env.isActive()) { v.active = false; break; }
            }
        }
    }

    std::vector<Sample> samples_;
    Voice voices_[kNumVoices];
    int points_[kMaxChops + 1] = {};
    int numChops_ = 1;
    int chopSample_ = 0;
    int cacheKey_ = -1;
    double sampleRate_ = 44100.0;
    float gain_ = 0.7f;
    float bend_ = 0.0f;
    uint32_t counter_ = 0;
};

MPC_PLUGIN_ENTRY (ChopKey)
