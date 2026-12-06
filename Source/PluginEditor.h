#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "UiModel.h"
#include "WaveformView.h"
#include "PadGrids.h"

class ChopKeyEditor : public juce::AudioProcessorEditor,
                      public juce::DragAndDropContainer,
                      public juce::FileDragAndDropTarget,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    explicit ChopKeyEditor (ChopKeyProcessor&);
    ~ChopKeyEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

    static constexpr int editorW = 1300;

private:
    using APVTS = juce::AudioProcessorValueTreeState;
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<APVTS::SliderAttachment> attachment;
    };

    Knob& addKnob (const juce::String& label, const juce::String& paramID);
    void attachToggle (juce::Button&, const juce::String& paramID, std::vector<std::unique_ptr<APVTS::ButtonAttachment>>&);
    void setupCombo (juce::ComboBox&, const juce::String& paramID);
    void styleCaption (juce::Label&, const juce::String&);
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void updateInfo();
    void setStatus (const juce::String&, int seconds = 5);
    int computeHeight() const;
    void applyViews();
    void placeKnob (Knob&, juce::Rectangle<int>);

    ChopKeyProcessor& proc;
    ChopKeyLookAndFeel lnf;
    UiModel model;
    juce::TooltipWindow tooltips { this, 500 };

    // header
    juce::Label logo, logoSub;
    IconButton playBtn { "Play", IconButton::Icon::Play }, recBtn { "Record", IconButton::Icon::Record };
    juce::TextButton loadBtn { "LOAD" }, stopBtn { "STOP" }, exportBtn { "EXPORT" };
    juce::Label sampleName, sampleMeta, bpmCaption, bpmValue, tempoCaption, targetBpm, keyCaption;
    juce::TextButton bpmDouble { "x2" }, bpmHalf { "1/2" }, syncBtn { "SYNC" };
    juce::Slider stretchBox { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    juce::Slider keyBox { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    IconButton viewChops { "Chop pads", IconButton::Icon::ChopPads }, viewMpc { "MPC pads", IconButton::Icon::MpcPads },
               viewKeys { "Piano", IconButton::Icon::Piano }, viewOptions { "More controls", IconButton::Icon::Gear };

    // control row
    IconButton reverseBtn { "Reverse", IconButton::Icon::Reverse };
    juce::TextButton oneShotBtn { "ONE SHOT" }, loopBtn { "LOOP" }, monoBtn { "MONO" };
    juce::TextButton stemsBtn { "SPLIT STEMS" };
    juce::TextButton stemBtns[4] { juce::TextButton ("VOX"), juce::TextButton ("DRUMS"), juce::TextButton ("BASS"), juce::TextButton ("MELODY") };
    juce::Label stemsCaption, status;

    // chop bar
    juce::ComboBox modeBox, methodBox;
    juce::Label modeCaption, methodCaption, chopsCaption, sensCaption, info;
    juce::Slider chopsBox { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    juce::Slider sensBar { juce::Slider::LinearBar, juce::Slider::NoTextBox };
    juce::TextButton chopBtn { "AUTO CHOP" }, clearChopsBtn { "CLEAR" }, normBtn { "NORMALIZE" };
    std::unique_ptr<APVTS::ComboBoxAttachment> modeAtt, methodAtt;
    std::unique_ptr<APVTS::SliderAttachment> stretchAtt, keyAtt, chopsAtt, sensAtt;

    // options
    juce::Slider sliceTune { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Label sliceTuneLabel;
    juce::ToggleButton monitorToggle { "Monitor" };

    WaveformView waveform;
    ChopPadGrid chopPads;
    MpcPadPanel mpcPads;
    juce::MidiKeyboardComponent keyboard;

    std::vector<std::unique_ptr<Knob>> knobs;
    std::map<juce::String, Knob*> knobById;
    std::vector<std::unique_ptr<APVTS::ButtonAttachment>> buttonAtts;
    std::vector<juce::Rectangle<int>> panels;

    std::unique_ptr<juce::FileChooser> chooser;
    int lastTriggerCount = 0, statusTicks = 0, lastBank = -1, lastMode = -1, infoTick = 0;
    float flash = 0.0f;
    bool showChops = true, showMpc = true, showKeys = true, showOptions = false;
    bool wasPlaying = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChopKeyEditor)
};
