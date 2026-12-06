#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <mutex>
#include <vector>
#include "SamplerEngine.h"
#include "StemSeparator.h"

/** ChopKey: sample a record, stretch it to tempo, split stems, chop it, play the chops on keys and pads. */
class ChopKeyProcessor : public juce::AudioProcessor,
                         public juce::ChangeBroadcaster,
                         private juce::Timer,
                         private juce::AudioProcessorValueTreeState::Listener
{
public:
    enum class RecState { Idle, Armed, Recording, Finished };
    enum Mode { ModeSlice = 0, ModeZones, ModeChromatic };   // Slice = pads and keys share one map
    enum ChopMethod { ChopTransient = 0, ChopGrid };

    static constexpr int maxChops = 128;
    static constexpr int numPads = 128;           // 8 banks x 16
    static constexpr double maxRecordSeconds = 180.0;
    static constexpr double maxLoadSeconds   = 600.0;

    ChopKeyProcessor();
    ~ChopKeyProcessor() override;

    //== AudioProcessor ===========================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "ChopKey"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //== Sample (message thread) ==================================================
    bool loadFile (const juce::File& file, juce::String& errorOut);
    void setSample (SamplePtr newSource, bool rechop);
    SamplePtr getSource() const;
    SamplePtr getSample() const;       // what you see: source, or the mix of the stems you left on
    SamplePtr getPlayed() const;       // what you hear: after tempo / key change
    double getPlayedRatio() const;     // played length / sample length

    //== Chops ====================================================================
    void autoChop();
    std::vector<int> getSlicePoints() const;
    int getNumSlices() const;
    int getSliceEnd (int index) const;
    void setSlicePoints (std::vector<int> points);
    void addSliceAt (int samplePos);
    void removeSlice (int index);
    void moveSlice (int index, int newSamplePos);
    void clearChops();

    int getSelectedSlice() const;
    void setSelectedSlice (int index);
    float getSliceTune (int index) const;
    void setSliceTune (int index, float semis);

    int getNoteForSlice (int index) const;
    juce::String describeSliceKeys (int index) const;
    juce::String shortKeyLabel (int index) const;
    int getSliceForNote (int note) const { return juce::isPositiveAndBelow (note, 128) ? noteToSlice[(size_t) note].load() : -1; }

    /** Play / stop a chop from the screen, whatever the key mode. */
    void triggerSlice (int index, bool on, float velocity = 0.9f);

    //== Pads (128 slots, shown as the colour grid and as MPC banks A-H) =========
    // Slot s plays on MIDI note (First Note + s): A01 = C1 (36) by default, so the
    // on-screen pads, the piano, a MIDI keyboard and MPC pads all hit the same slot.
    void pressSlot (int slot, bool down, float velocity = 0.9f);   // on-screen pad
    int getSlotNote (int slot) const;          // -1 if off the MIDI range
    int getLastSlot() const                    { return lastSlot.load(); }
    int getNumAssignedSlots() const;
    bool isLiveChopping()                      { return isPreviewPlaying(); }
    int getPadSlice (int pad) const;
    void assignPad (int pad, int slice);
    void clearPad (int pad);
    void movePad (int from, int to);     // swaps
    void fillPads (int firstPad);        // chops 1..n onto pads from here
    void clearAllPads();
    int getPadBank() const;
    void setPadBank (int bank);
    int getPadNote (int padInBank) const;
    void triggerPad (int pad, bool on, float velocity = 0.9f);

    //== Tempo / key ==============================================================
    double getSampleBpm() const;
    void setSampleBpm (double bpm);
    double getTargetBpm() const;
    double getHostBpm() const          { return hostBpm.load(); }
    bool isRendering() const           { return renderer.busy.load() || renderDirty.load(); }
    float getRenderProgress() const    { return renderer.progress.load(); }

    //== Stems ====================================================================
    void separateStems();
    bool hasStems() const;
    bool isSeparating() const          { return separator.isBusy(); }
    float getStemProgress() const      { return separator.getProgress(); }
    juce::String getStemStage() const  { return separator.getStage(); }
    juce::String takeMessage();        // one-off status text for the screen

    //== Preview / playhead =======================================================
    void previewPlay();
    void previewStop();
    void stopAllSound();               // hard stop: cuts one-shots too
    bool isPreviewPlaying()            { return synth.isPreviewPlaying(); }
    double getPlayheadSamplePos() const;  // in sample (unstretched) positions, -1 = none

    //== Misc =====================================================================
    void normalize();
    int exportSlices (const juce::File& folder, juce::String& errorOut);

    void armRecord();
    void stopRecord();
    RecState getRecState() const        { return recState.load(); }
    double getRecordedSeconds() const   { return recPos.load() / juce::jmax (1.0, hostRate.load()); }
    float getInputLevel() const         { return inputLevel.load(); }
    bool hasInputBus() const;

    int getLastTriggeredSlice() const   { return lastSlice.load(); }
    int getTriggerCount() const         { return triggerCount.load(); }

    bool getUiFlag (const juce::Identifier& id, bool def) const;
    void setUiFlag (const juce::Identifier& id, bool value);

    /** Runs on a timer: finishes recordings, renders, stems, mapping. Public for tests. */
    void handlePendingUpdates();
    /** For tests: wait until tempo/key rendering is done. */
    bool waitForRender (int timeoutMs);

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static juce::String noteName (int note);

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;

private:
    struct Renderer : public juce::Thread
    {
        Renderer() : juce::Thread ("ChopKey render") {}
        void request (SamplePtr in, double ratio, double pitch, int gen);
        bool takeResult (SamplePtr& out, int& gen);
        void run() override;

        std::mutex m;
        juce::WaitableEvent wake;
        SamplePtr pendingIn; double pendingRatio = 1.0, pendingPitch = 1.0; int pendingGen = 0; bool hasPending = false;
        SamplePtr result; int resultGen = 0; bool hasResult = false;
        std::atomic<bool> busy { false };
        std::atomic<float> progress { 0.0f };
    };

    void timerCallback() override { handlePendingUpdates(); }
    void parameterChanged (const juce::String& id, float) override;
    void rebuildSounds();
    void remix();
    void startRender();
    void computeRatio (double& timeRatio, double& pitchScale) const;
    void handleRecording (const juce::AudioBuffer<float>& input, int numSamples, bool hasInput);
    void finishRecording();
    void retire (SamplePtr p);
    void autoFillPadsIfEmpty();
    void applyTap (int slot, double playedPos);       // live chop: slot gets a new chop at the playhead
    int insertChopAt (int samplePos);                 // returns the chop index (re-uses a cut within 10 ms)
    struct TapEvent { int slot; double playedPos; };
    void postMessage (const juce::String&);
    int paramInt (const char* id) const { return (int) std::lround (apvts.getRawParameterValue (id)->load()); }
    float param (const char* id) const  { return apvts.getRawParameterValue (id)->load(); }

    EngineParams engineParams;
    ChopSynth synth { engineParams };
    juce::AudioFormatManager formatManager;
    Renderer renderer;
    StemSeparator separator;

    mutable juce::CriticalSection dataLock;
    SamplePtr source, mixed, played;
    std::array<SamplePtr, StemSeparator::NumStems> stems;
    juce::String stemKey;
    double playedRatio = 1.0;
    double sampleBpm = 0.0;
    std::vector<int> slicePoints;
    std::vector<float> sliceTunes;
    int selectedSlice = 0;
    std::array<int, numPads> padSlice;
    juce::ValueTree uiState { "UI" };
    std::vector<SamplePtr> retired;   // freed later on the message thread, never in the audio thread
    juce::String message;

    std::array<std::atomic<int>, 128> noteToSlice;
    std::array<std::atomic<int>, numPads> slotChop;   // audio-thread copy of padSlice
    juce::AbstractFifo tapFifo { 128 };
    std::array<TapEvent, 128> tapBuffer {};
    juce::MidiBuffer filteredMidi;
    std::atomic<int> lastSlot { -1 };
    std::atomic<bool> rebuildPending { false }, remixPending { false }, renderDirty { false };
    std::atomic<juce::uint32> renderDirtyTime { 0 };
    std::atomic<int> renderGen { 0 };
    double renderedHostBpm = 0.0;
    std::atomic<int> lastSlice { -1 }, triggerCount { 0 };
    std::atomic<double> hostBpm { 0.0 };

    // recording
    juce::AudioBuffer<float> recBuffer, inputCopy;
    std::atomic<RecState> recState { RecState::Idle };
    std::atomic<bool> stopRequested { false };
    std::atomic<int> recPos { 0 };
    std::atomic<double> hostRate { 44100.0 };
    std::atomic<float> inputLevel { 0.0f };

    juce::SmoothedValue<float> outGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChopKeyProcessor)
};
