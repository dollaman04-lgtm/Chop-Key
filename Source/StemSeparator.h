#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <mutex>
#include "SampleData.h"

/** Splits a sample into vocals / drums / bass / melody with Demucs (runs as a helper process,
    installed once with install_stems.sh). Runs on its own thread. */
class StemSeparator : private juce::Thread
{
public:
    enum Stem { Vocals = 0, Drums, Bass, Other, NumStems };
    static const char* stemName (int s);

    struct Result
    {
        bool ok = false;
        juce::String error;
        std::array<SamplePtr, NumStems> stems;
        juce::String key;
    };

    StemSeparator() : juce::Thread ("ChopKey stems") {}
    ~StemSeparator() override { cancel(); }

    bool start (SamplePtr source, const juce::String& cacheKey);
    void cancel();
    bool isBusy() const              { return busy.load(); }
    float getProgress() const        { return progress.load(); }
    juce::String getStage() const;

    /** Returns true (once) when a run has finished; fills `out`. */
    bool takeResult (Result& out);

    /** Where the helper Python lives. */
    static juce::File supportDir();
    static juce::File findPython();
    static bool isInstalled()        { return findPython().existsAsFile(); }

    /** Cached stems for a sample, if they were made before. */
    static bool loadFromCache (const juce::String& key, double sampleRate, int length, std::array<SamplePtr, NumStems>& out);
    static void saveToCache (const juce::String& key, const std::array<SamplePtr, NumStems>& stems);
    static juce::String keyFor (const SampleData& s);

private:
    void run() override;
    void setStage (const juce::String&);
    static SamplePtr readStem (const juce::File&, double targetRate, int targetLength, const juce::String& name);

    SamplePtr input;
    juce::String key;
    std::atomic<bool> busy { false }, done { false };
    std::atomic<float> progress { 0.0f };
    mutable std::mutex mutex;
    std::mutex procMutex;
    juce::ChildProcess* activeProcess = nullptr;
    Result result;
    juce::String stage;
};
