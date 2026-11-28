#include "StemSeparator.h"

namespace
{
    // The helper script that talks to Demucs. Written next to the Python install at run time.
    const char* runnerScript = R"PY(
import sys, os
os.environ.setdefault("PYTORCH_ENABLE_MPS_FALLBACK", "1")
import numpy as np
import soundfile as sf
import torch
from demucs.pretrained import get_model
from demucs.apply import apply_model

inp, outdir = sys.argv[1], sys.argv[2]
model_name = sys.argv[3] if len(sys.argv) > 3 else "htdemucs"
print("STAGE loading model", flush=True)
model = get_model(model_name)
model.eval()

wav, sr = sf.read(inp, dtype="float32", always_2d=True)
x = torch.from_numpy(wav.T.copy())
if x.shape[0] == 1:
    x = x.repeat(2, 1)
if sr != model.samplerate:
    import julius
    x = julius.resample_frac(x, int(sr), int(model.samplerate))

ref = x.mean(0)
mean, std = ref.mean(), ref.std() + 1e-8
x = (x - mean) / std

device = "cpu"
if torch.backends.mps.is_available():
    device = "mps"
elif torch.cuda.is_available():
    device = "cuda"

print("STAGE separating", flush=True)
def run(dev):
    with torch.no_grad():
        return apply_model(model, x[None], device=dev, split=True, overlap=0.25, progress=True)[0]
try:
    out = run(device)
except Exception as e:
    if device == "cpu":
        raise
    print("STAGE separating (cpu)", flush=True)
    out = run("cpu")

out = out * std + mean
os.makedirs(outdir, exist_ok=True)
for name, src in zip(model.sources, out):
    sf.write(os.path.join(outdir, name + ".wav"), src.cpu().numpy().T, model.samplerate, subtype="FLOAT")
print("STAGE done", flush=True)
)PY";
}

const char* StemSeparator::stemName (int s)
{
    static const char* names[] = { "vocals", "drums", "bass", "other" };
    return names[juce::jlimit (0, 3, s)];
}

juce::File StemSeparator::supportDir()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
   #if JUCE_MAC
        .getChildFile ("Application Support")
   #endif
        .getChildFile ("ChopKey");
}

juce::File StemSeparator::findPython()
{
    const auto env = juce::SystemStats::getEnvironmentVariable ("CHOPKEY_PYTHON", {});
    if (env.isNotEmpty() && juce::File::isAbsolutePath (env))
        return juce::File (env);
   #if JUCE_WINDOWS
    return supportDir().getChildFile ("stems-env").getChildFile ("Scripts").getChildFile ("python.exe");
   #else
    return supportDir().getChildFile ("stems-env").getChildFile ("bin").getChildFile ("python3");
   #endif
}

juce::String StemSeparator::keyFor (const SampleData& s)
{
    // Cheap fingerprint of the audio: length, rate and a sparse checksum.
    juce::int64 h = (juce::int64) s.length() * 1000003 + (juce::int64) s.sampleRate;
    const int step = juce::jmax (1, s.length() / 4096);
    for (int ch = 0; ch < s.audio.getNumChannels(); ++ch)
        for (int i = 0; i < s.length(); i += step)
            h = h * 31 + (juce::int64) std::lround (s.audio.getSample (ch, i) * 1.0e6);
    return juce::String::toHexString (h);
}

bool StemSeparator::start (SamplePtr source, const juce::String& cacheKey)
{
    if (busy.load() || source == nullptr || source->length() == 0)
        return false;
    stopThread (2000);
    input = std::move (source);
    key = cacheKey;
    progress.store (0.0f);
    done.store (false);
    busy.store (true);
    setStage ("Starting");
    startThread();
    return true;
}

void StemSeparator::cancel()
{
    signalThreadShouldExit();
    {
        std::lock_guard<std::mutex> l (procMutex);
        if (activeProcess != nullptr)
            activeProcess->kill();   // unblocks the reader
    }
    stopThread (5000);
    busy.store (false);
}

juce::String StemSeparator::getStage() const
{
    std::lock_guard<std::mutex> l (mutex);
    return stage;
}

void StemSeparator::setStage (const juce::String& s)
{
    std::lock_guard<std::mutex> l (mutex);
    stage = s;
}

bool StemSeparator::takeResult (Result& out)
{
    if (! done.exchange (false))
        return false;
    std::lock_guard<std::mutex> l (mutex);
    out = result;
    result = {};
    return true;
}

SamplePtr StemSeparator::readStem (const juce::File& f, double targetRate, int targetLength, const juce::String& name)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
    if (reader == nullptr)
        return nullptr;

    const int len = (int) reader->lengthInSamples;
    const int chans = (int) juce::jlimit (1u, 2u, reader->numChannels);
    juce::AudioBuffer<float> raw (chans, len);
    reader->read (&raw, 0, len, 0, true, chans > 1);

    auto sd = std::make_shared<SampleData>();
    sd->sampleRate = targetRate;
    sd->name = name;
    sd->audio.setSize (2, targetLength);
    sd->audio.clear();

    if (std::abs (reader->sampleRate - targetRate) < 0.5)
    {
        for (int ch = 0; ch < 2; ++ch)
            sd->audio.copyFrom (ch, 0, raw, juce::jmin (ch, chans - 1), 0, juce::jmin (len, targetLength));
    }
    else
    {
        const double ratio = reader->sampleRate / targetRate;   // input samples per output sample
        for (int ch = 0; ch < 2; ++ch)
        {
            juce::WindowedSincInterpolator interp;
            const int srcCh = juce::jmin (ch, chans - 1);
            const int avail = (int) std::floor ((len - 8) / ratio);
            interp.process (ratio, raw.getReadPointer (srcCh), sd->audio.getWritePointer (ch), juce::jmin (targetLength, juce::jmax (0, avail)));
        }
    }
    return sd;
}

void StemSeparator::run()
{
    Result res;
    res.key = key;
    auto finish = [&] (Result r)
    {
        {
            std::lock_guard<std::mutex> l (mutex);
            result = std::move (r);
        }
        busy.store (false);
        done.store (true);
    };

    const auto python = findPython();
    if (! python.existsAsFile())
    {
        res.error = "Stem separation isn't installed yet. Run install_stems.sh once (see README).";
        finish (res);
        return;
    }

    auto work = juce::File::getSpecialLocation (juce::File::tempDirectory)
                    .getChildFile ("ChopKeyStems_" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    work.createDirectory();
    const auto inFile = work.getChildFile ("input.wav");
    const auto outDir = work.getChildFile ("out");

    // write the input
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::FileOutputStream> os (inFile.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> w (os ? wav.createWriterFor (os.get(), input->sampleRate,
                                                                          (unsigned) input->audio.getNumChannels(), 24, {}, 0) : nullptr);
        if (w == nullptr)
        {
            res.error = "Couldn't write a temp file for separation";
            finish (res);
            return;
        }
        os.release();
        w->writeFromAudioSampleBuffer (input->audio, 0, input->length());
    }

    auto runner = juce::SystemStats::getEnvironmentVariable ("CHOPKEY_STEMS_RUNNER", {});
    juce::File runnerFile = runner.isNotEmpty() ? juce::File (runner) : work.getChildFile ("chopkey_stems.py");
    if (runner.isEmpty())
        runnerFile.replaceWithText (runnerScript);

    juce::ChildProcess proc;
    juce::StringArray args { python.getFullPathName(), "-u", runnerFile.getFullPathName(),
                             inFile.getFullPathName(), outDir.getFullPathName() };
    if (! proc.start (args, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
    {
        res.error = "Couldn't start the stem separator";
        work.deleteRecursively();
        finish (res);
        return;
    }
    {
        std::lock_guard<std::mutex> l (procMutex);
        activeProcess = &proc;
    }
    auto detach = [this] { std::lock_guard<std::mutex> l (procMutex); activeProcess = nullptr; };

    setStage ("Loading model");
    juce::String log;
    std::string line;
    auto handleLine = [&] (const juce::String& ln)
    {
        log += ln + "\n";
        if (log.length() > 20000)
            log = log.getLastCharacters (8000);
        if (ln.startsWith ("STAGE "))
        {
            auto st = ln.fromFirstOccurrenceOf ("STAGE ", false, false).trim();
            setStage (st.substring (0, 1).toUpperCase() + st.substring (1));
        }
        const int pct = ln.indexOf ("%|");   // tqdm progress like " 37%|####"
        if (pct > 0)
        {
            int s = pct;
            while (s > 0 && juce::CharacterFunctions::isDigit (ln[s - 1])) --s;
            progress.store (juce::jlimit (0.0f, 0.99f, ln.substring (s, pct).getFloatValue() / 100.0f));
        }
    };

    for (;;)
    {
        char c = 0;
        const int n = proc.readProcessOutput (&c, 1);   // returns as soon as a byte is there
        if (threadShouldExit())
        {
            proc.kill();
            detach();
            work.deleteRecursively();
            busy.store (false);
            return;
        }
        if (n <= 0)
        {
            if (! proc.isRunning())
                break;
            juce::Thread::sleep (20);
            continue;
        }
        if (c == '\n' || c == '\r')
        {
            if (! line.empty())
                handleLine (juce::String::fromUTF8 (line.c_str()));
            line.clear();
        }
        else
            line.push_back (c);
    }
    if (! line.empty())
        handleLine (juce::String::fromUTF8 (line.c_str()));
    detach();

    const auto exitCode = proc.getExitCode();
    if (exitCode != 0)
    {
        auto lines = juce::StringArray::fromLines (log.trim());
        res.error = "Stem separation failed: " + (lines.isEmpty() ? juce::String ("exit code ") + juce::String ((int) exitCode)
                                                                 : lines[lines.size() - 1]);
        work.deleteRecursively();
        finish (res);
        return;
    }

    setStage ("Loading stems");
    for (int s = 0; s < NumStems; ++s)
    {
        res.stems[(size_t) s] = readStem (outDir.getChildFile (juce::String (stemName (s)) + ".wav"),
                                          input->sampleRate, input->length(), stemName (s));
        if (res.stems[(size_t) s] == nullptr)
        {
            res.error = "The separator didn't produce " + juce::String (stemName (s)) + ".wav";
            work.deleteRecursively();
            finish (res);
            return;
        }
    }
    work.deleteRecursively();

    saveToCache (key, res.stems);
    progress.store (1.0f);
    res.ok = true;
    finish (res);
}

bool StemSeparator::loadFromCache (const juce::String& key, double sampleRate, int length, std::array<SamplePtr, NumStems>& out)
{
    if (key.isEmpty())
        return false;
    auto dir = supportDir().getChildFile ("StemCache").getChildFile (key);
    for (int s = 0; s < NumStems; ++s)
    {
        auto f = dir.getChildFile (juce::String (stemName (s)) + ".flac");
        if (! f.existsAsFile())
            return false;
        out[(size_t) s] = readStem (f, sampleRate, length, stemName (s));
        if (out[(size_t) s] == nullptr)
            return false;
    }
    return true;
}

void StemSeparator::saveToCache (const juce::String& key, const std::array<SamplePtr, NumStems>& stems)
{
    if (key.isEmpty())
        return;
    auto dir = supportDir().getChildFile ("StemCache").getChildFile (key);
    dir.createDirectory();
    juce::FlacAudioFormat flac;
    for (int s = 0; s < NumStems; ++s)
    {
        if (stems[(size_t) s] == nullptr)
            continue;
        auto f = dir.getChildFile (juce::String (stemName (s)) + ".flac");
        f.deleteFile();
        std::unique_ptr<juce::FileOutputStream> os (f.createOutputStream());
        if (os == nullptr)
            continue;
        std::unique_ptr<juce::AudioFormatWriter> w (flac.createWriterFor (os.get(), stems[(size_t) s]->sampleRate, 2, 24, {}, 0));
        if (w == nullptr)
            continue;
        os.release();
        w->writeFromAudioSampleBuffer (stems[(size_t) s]->audio, 0, stems[(size_t) s]->length());
    }
}
