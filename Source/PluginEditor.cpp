#include "PluginEditor.h"

namespace
{
    constexpr int margin = 10, gapY = 6;
    constexpr int headerH = 58, controlsH = 92, waveH = 236, optionsH = 100, chopBarH = 34, padsH = 268, keysH = 78;
    const juce::Identifier uiChops ("showChopPads"), uiMpc ("showMpcPads"), uiKeys ("showKeys"), uiOptions ("showOptions");
}

ChopKeyEditor::ChopKeyEditor (ChopKeyProcessor& p)
    : AudioProcessorEditor (p), proc (p), model (p),
      waveform (model), chopPads (model), mpcPads (model),
      keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setLookAndFeel (&lnf);

    //== header ====================================================================
    logo.setText ("CHOPKEY", juce::dontSendNotification);
    logo.setFont (juce::FontOptions (27.0f).withStyle ("Bold"));
    logo.setColour (juce::Label::textColourId, Theme::gold);
    logoSub.setText ("SAMPLE  CHOP  PLAY", juce::dontSendNotification);
    logoSub.setFont (juce::FontOptions (10.0f).withStyle ("Bold"));
    logoSub.setColour (juce::Label::textColourId, Theme::textDim);
    addAndMakeVisible (logo);
    addAndMakeVisible (logoSub);

    playBtn.setTooltip ("Play the sample. While it plays, hit empty pads or keys to chop it right there.");
    playBtn.onClick = [this]
    {
        if (proc.isPreviewPlaying()) proc.previewStop();
        else proc.previewPlay();
    };
    recBtn.setTooltip ("Arm recording: starts when the input passes the threshold");
    recBtn.onClick = [this]
    {
        proc.armRecord();
        setStatus (proc.hasInputBus() ? "Armed - recording starts when the signal arrives"
                                      : "No input routed to ChopKey - see the README for routing");
    };
    stopBtn.setTooltip ("Stop recording and cut off everything that's playing");
    stopBtn.onClick = [this] { proc.stopRecord(); proc.stopAllSound(); };
    loadBtn.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto f = fc.getResult();
                                  if (! f.existsAsFile()) return;
                                  juce::String err;
                                  setStatus (proc.loadFile (f, err) ? "Loaded " + f.getFileName() : err);
                              });
    };
    exportBtn.setTooltip ("Save every chop as its own WAV (at the current tempo and key)");
    exportBtn.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Pick a folder for the chops", juce::File());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto dir = fc.getResult();
                                  if (dir == juce::File()) return;
                                  juce::String err;
                                  const int n = proc.exportSlices (dir, err);
                                  setStatus (n > 0 ? "Exported " + juce::String (n) + " WAVs to " + dir.getFileName() : err);
                              });
    };
    for (juce::Component* c : { (juce::Component*) &playBtn, (juce::Component*) &recBtn, (juce::Component*) &loadBtn,
                                (juce::Component*) &stopBtn, (juce::Component*) &exportBtn })
        addAndMakeVisible (c);

    sampleName.setFont (juce::FontOptions (15.0f).withStyle ("Bold"));
    sampleMeta.setFont (juce::FontOptions (12.0f));
    sampleMeta.setColour (juce::Label::textColourId, Theme::textDim);
    addAndMakeVisible (sampleName);
    addAndMakeVisible (sampleMeta);

    styleCaption (bpmCaption, "SAMPLE BPM");
    styleCaption (tempoCaption, "TIME STRETCH");
    styleCaption (keyCaption, "KEY SHIFT");
    bpmValue.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    bpmValue.setColour (juce::Label::textColourId, Theme::gold);
    bpmValue.setEditable (false, true);
    bpmValue.setJustificationType (juce::Justification::centredLeft);
    bpmValue.setTooltip ("Detected tempo of the sample. Double-click to type the right one.");
    bpmValue.onTextChange = [this] { proc.setSampleBpm (bpmValue.getText().getDoubleValue()); };
    addAndMakeVisible (bpmValue);
    bpmDouble.setTooltip ("Sample tempo is double what was detected");
    bpmHalf.setTooltip ("Sample tempo is half what was detected");
    bpmDouble.onClick = [this] { if (proc.getSampleBpm() > 0) proc.setSampleBpm (proc.getSampleBpm() * 2.0); };
    bpmHalf.onClick = [this] { if (proc.getSampleBpm() > 0) proc.setSampleBpm (proc.getSampleBpm() * 0.5); };
    addAndMakeVisible (bpmDouble);
    addAndMakeVisible (bpmHalf);

    for (auto* s : { &stretchBox, &keyBox })
    {
        s->setIncDecButtonsMode (juce::Slider::incDecButtonsDraggable_Vertical);
        s->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 58, 26);
        s->setColour (juce::Slider::textBoxTextColourId, Theme::text);
        addAndMakeVisible (*s);
    }
    stretchBox.setTooltip ("Change the tempo without changing the pitch. Drag up/down or use the arrows.");
    keyBox.setTooltip ("Change the key (semitones) without changing the tempo");
    stretchAtt = std::make_unique<APVTS::SliderAttachment> (proc.apvts, "stretch", stretchBox);
    keyAtt = std::make_unique<APVTS::SliderAttachment> (proc.apvts, "keyShift", keyBox);

    targetBpm.setFont (juce::FontOptions (12.5f).withStyle ("Bold"));
    targetBpm.setColour (juce::Label::textColourId, Theme::text);
    targetBpm.setEditable (false, true);
    targetBpm.setTooltip ("Tempo you'll hear. Double-click to type a tempo.");
    targetBpm.onTextChange = [this]
    {
        const double want = targetBpm.getText().retainCharacters ("0123456789.").getDoubleValue();
        const double sb = proc.getSampleBpm();
        if (want > 0 && sb > 0)
        {
            auto* prm = proc.apvts.getParameter ("stretch");
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) juce::jlimit (-50.0, 100.0, (want / sb - 1.0) * 100.0)));
        }
        updateInfo();
    };
    addAndMakeVisible (targetBpm);
    syncBtn.setClickingTogglesState (true);
    syncBtn.setTooltip ("Follow the DAW / MPC tempo");
    attachToggle (syncBtn, "sync", buttonAtts);
    addAndMakeVisible (syncBtn);

    for (auto* b : { &viewChops, &viewMpc, &viewKeys, &viewOptions })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (*b);
    }
    viewChops.setTooltip ("Show / hide the 128 chop pads");
    viewMpc.setTooltip ("Show / hide the MPC pads (banks A-H)");
    viewKeys.setTooltip ("Show / hide the piano");
    viewOptions.setTooltip ("Show / hide more controls");
    showChops = proc.getUiFlag (uiChops, true);
    showMpc = proc.getUiFlag (uiMpc, true);
    showKeys = proc.getUiFlag (uiKeys, true);
    showOptions = proc.getUiFlag (uiOptions, false);
    viewChops.setToggleState (showChops, juce::dontSendNotification);
    viewMpc.setToggleState (showMpc, juce::dontSendNotification);
    viewKeys.setToggleState (showKeys, juce::dontSendNotification);
    viewOptions.setToggleState (showOptions, juce::dontSendNotification);
    auto viewClick = [this]
    {
        showChops = viewChops.getToggleState();
        showMpc = viewMpc.getToggleState();
        showKeys = viewKeys.getToggleState();
        showOptions = viewOptions.getToggleState();
        proc.setUiFlag (uiChops, showChops);
        proc.setUiFlag (uiMpc, showMpc);
        proc.setUiFlag (uiKeys, showKeys);
        proc.setUiFlag (uiOptions, showOptions);
        applyViews();
    };
    for (auto* b : { &viewChops, &viewMpc, &viewKeys, &viewOptions })
        b->onClick = viewClick;

    //== control row ===============================================================
    addKnob ("Level", "gain");
    addKnob ("Filter", "filter");
    addKnob ("Attack", "attack");
    addKnob ("Release", "release");
    knobById["filter"]->slider.setDoubleClickReturnValue (true, 0.0);

    reverseBtn.setClickingTogglesState (true);
    reverseBtn.setTooltip ("Reverse");
    attachToggle (reverseBtn, "reverse", buttonAtts);
    addAndMakeVisible (reverseBtn);
    for (auto* b : { &oneShotBtn, &loopBtn, &monoBtn })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (*b);
    }
    oneShotBtn.setTooltip ("Chops play to the end even if you let go (pad style)");
    loopBtn.setTooltip ("Chops loop while you hold the key");
    monoBtn.setTooltip ("Mono: each new hit cuts off the last one");
    attachToggle (oneShotBtn, "oneShot", buttonAtts);
    attachToggle (loopBtn, "loop", buttonAtts);
    attachToggle (monoBtn, "choke", buttonAtts);

    styleCaption (stemsCaption, "STEMS");
    stemsBtn.setTooltip ("Split the sample into vocals, drums, bass and melody");
    stemsBtn.onClick = [this] { proc.separateStems(); };
    addAndMakeVisible (stemsBtn);
    const char* stemIds[] = { "stemVocals", "stemDrums", "stemBass", "stemOther" };
    const juce::Colour stemCols[] = { juce::Colour (0xfff6c343), juce::Colour (0xff4fb0ff), juce::Colour (0xffff5a4f), juce::Colour (0xff5fd47a) };
    for (int i = 0; i < 4; ++i)
    {
        stemBtns[i].setClickingTogglesState (true);
        stemBtns[i].setColour (juce::TextButton::buttonOnColourId, stemCols[i]);
        stemBtns[i].setTooltip ("Turn this part on / off");
        attachToggle (stemBtns[i], stemIds[i], buttonAtts);
        addAndMakeVisible (stemBtns[i]);
    }
    status.setFont (juce::FontOptions (12.5f).withStyle ("Bold"));
    status.setColour (juce::Label::textColourId, Theme::gold);
    status.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (status);

    //== waveform / pads / keys ===================================================
    addAndMakeVisible (waveform);
    addAndMakeVisible (chopPads);
    addAndMakeVisible (mpcPads);

    keyboard.setAvailableRange (24, 108);
    keyboard.setOctaveForMiddleC (3);
    keyboard.setScrollButtonsVisible (false);
    keyboard.setMidiChannelsToDisplay (0x3fff);   // hide the internal pad / preview channels
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, Theme::gold.withAlpha (0.75f));
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, Theme::gold.withAlpha (0.25f));
    keyboard.setWantsKeyboardFocus (false);
    addAndMakeVisible (keyboard);

    //== chop bar ==================================================================
    styleCaption (modeCaption, "KEYS PLAY");
    styleCaption (methodCaption, "CHOP BY");
    styleCaption (chopsCaption, "CHOPS");
    styleCaption (sensCaption, "SENSITIVITY");
    setupCombo (modeBox, "mode");
    setupCombo (methodBox, "chopMethod");
    modeAtt = std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, "mode", modeBox);
    methodAtt = std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, "chopMethod", methodBox);
    chopsBox.setIncDecButtonsMode (juce::Slider::incDecButtonsDraggable_Vertical);
    chopsBox.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 40, 24);
    chopsAtt = std::make_unique<APVTS::SliderAttachment> (proc.apvts, "numSlices", chopsBox);
    sensAtt = std::make_unique<APVTS::SliderAttachment> (proc.apvts, "sensitivity", sensBar);
    sensBar.setTooltip ("Higher finds more (quieter) hits");
    addAndMakeVisible (chopsBox);
    addAndMakeVisible (sensBar);
    chopBtn.setColour (juce::TextButton::buttonColourId, Theme::gold);
    chopBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff1a1a1a));
    chopBtn.setTooltip ("Chop the whole sample automatically (at the hits, or on a grid) and lay the chops on pads A01 up");
    chopBtn.onClick = [this] { proc.autoChop(); setStatus (juce::String (proc.getNumSlices()) + " chops on pads A01 up"); };
    clearChopsBtn.setTooltip ("Remove all chops so you can chop again");
    clearChopsBtn.onClick = [this] { proc.clearChops(); };
    normBtn.onClick = [this] { proc.normalize(); setStatus ("Normalized"); };
    for (auto* b : { &chopBtn, &clearChopsBtn, &normBtn })
        addAndMakeVisible (*b);
    info.setFont (juce::FontOptions (12.5f));
    info.setColour (juce::Label::textColourId, Theme::textDim);
    info.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (info);

    //== options panel ============================================================
    for (auto [label, id] : std::initializer_list<std::pair<const char*, const char*>> {
             { "Decay", "decay" }, { "Sustain", "sustain" }, { "Resonance", "resonance" }, { "Tune", "tune" },
             { "Fine", "fine" }, { "Velocity", "velocity" }, { "Bend", "bendRange" }, { "Threshold", "threshold" },
             { "Pad A01 Note", "baseNote" }, { "Keys / Chop", "zoneWidth" }, { "Root Key", "rootNote" } })
        addKnob (label, id);
    sliceTune.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    sliceTune.setRange (-24.0, 24.0, 1.0);
    sliceTune.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 15);
    sliceTune.setDoubleClickReturnValue (true, 0.0);
    sliceTune.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String ((int) v) + " st"; };
    sliceTune.onValueChange = [this] { proc.setSliceTune (proc.getSelectedSlice(), (float) sliceTune.getValue()); };
    sliceTuneLabel.setText ("Chop Tune", juce::dontSendNotification);
    sliceTuneLabel.setJustificationType (juce::Justification::centred);
    sliceTuneLabel.setFont (juce::FontOptions (11.5f));
    sliceTuneLabel.setColour (juce::Label::textColourId, Theme::gold);
    addAndMakeVisible (sliceTune);
    addAndMakeVisible (sliceTuneLabel);
    attachToggle (monitorToggle, "monitor", buttonAtts);
    addAndMakeVisible (monitorToggle);

    proc.addChangeListener (this);
    model.refresh();
    waveform.refresh (true);
    setSize (editorW, computeHeight());
    applyViews();
    updateInfo();
    startTimerHz (30);
}

ChopKeyEditor::~ChopKeyEditor()
{
    proc.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

ChopKeyEditor::Knob& ChopKeyEditor::addKnob (const juce::String& label, const juce::String& paramID)
{
    auto k = std::make_unique<Knob>();
    k->slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 66, 15);
    k->label.setText (label, juce::dontSendNotification);
    k->label.setJustificationType (juce::Justification::centred);
    k->label.setFont (juce::FontOptions (11.5f));
    k->label.setColour (juce::Label::textColourId, Theme::textDim);
    k->attachment = std::make_unique<APVTS::SliderAttachment> (proc.apvts, paramID, k->slider);
    addAndMakeVisible (k->slider);
    addAndMakeVisible (k->label);
    knobById[paramID] = k.get();
    knobs.push_back (std::move (k));
    return *knobs.back();
}

void ChopKeyEditor::attachToggle (juce::Button& b, const juce::String& paramID, std::vector<std::unique_ptr<APVTS::ButtonAttachment>>& list)
{
    list.push_back (std::make_unique<APVTS::ButtonAttachment> (proc.apvts, paramID, b));
}

void ChopKeyEditor::setupCombo (juce::ComboBox& box, const juce::String& paramID)
{
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (paramID)))
        box.addItemList (choice->choices, 1);
    addAndMakeVisible (box);
}

void ChopKeyEditor::styleCaption (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setFont (juce::FontOptions (10.0f).withStyle ("Bold"));
    l.setColour (juce::Label::textColourId, Theme::textDim);
    addAndMakeVisible (l);
}

int ChopKeyEditor::computeHeight() const
{
    int h = margin + headerH + gapY + controlsH + gapY + waveH + gapY;
    if (showOptions) h += optionsH + gapY;
    h += chopBarH;
    if (showChops || showMpc) h += gapY + padsH;
    if (showKeys) h += gapY + keysH;
    return h + margin;
}

void ChopKeyEditor::applyViews()
{
    chopPads.setVisible (showChops);
    mpcPads.setVisible (showMpc);
    keyboard.setVisible (showKeys);
    for (auto* id : { "decay", "sustain", "resonance", "tune", "fine", "velocity", "bendRange", "threshold",
                      "baseNote", "zoneWidth", "rootNote" })
    {
        knobById[id]->slider.setVisible (showOptions);
        knobById[id]->label.setVisible (showOptions);
    }
    sliceTune.setVisible (showOptions);
    sliceTuneLabel.setVisible (showOptions);
    monitorToggle.setVisible (showOptions);
    setSize (editorW, computeHeight());
    resized();
}

//==============================================================================
void ChopKeyEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);
    for (auto& r : panels)
    {
        g.setColour (Theme::panel);
        g.fillRoundedRectangle (r.toFloat(), 5.0f);
        g.setColour (Theme::edge);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 5.0f, 1.0f);
    }
}

void ChopKeyEditor::placeKnob (Knob& k, juce::Rectangle<int> cell)
{
    k.label.setBounds (cell.removeFromTop (14));
    k.slider.setBounds (cell);
}

void ChopKeyEditor::resized()
{
    panels.clear();
    auto r = getLocalBounds().reduced (margin, 0).withTrimmedTop (margin).withTrimmedBottom (margin);

    //== header
    {
        auto h = r.removeFromTop (headerH);
        panels.push_back (h);
        h.reduce (10, 7);
        auto lg = h.removeFromLeft (128);
        logo.setBounds (lg.removeFromTop (30));
        logoSub.setBounds (lg.withTrimmedLeft (2));
        h.removeFromLeft (6);
        auto btn = [&h] (juce::Component& c, int w) { c.setBounds (h.removeFromLeft (w).reduced (2, 4)); h.removeFromLeft (2); };
        btn (playBtn, 44);
        btn (recBtn, 44);
        btn (stopBtn, 58);
        btn (loadBtn, 62);
        h.removeFromLeft (10);

        // right side: view squares + export
        auto sq = [&h] (juce::Component& c) { c.setBounds (h.removeFromRight (40).reduced (2, 3)); };
        sq (viewOptions);
        sq (viewKeys);
        sq (viewMpc);
        sq (viewChops);
        h.removeFromRight (10);
        exportBtn.setBounds (h.removeFromRight (72).reduced (2, 6));
        h.removeFromRight (12);

        auto key = h.removeFromRight (118);
        keyCaption.setBounds (key.removeFromTop (14));
        keyBox.setBounds (key.removeFromLeft (104).reduced (0, 2));
        h.removeFromRight (12);

        auto tempo = h.removeFromRight (232);
        tempoCaption.setBounds (tempo.removeFromTop (14));
        stretchBox.setBounds (tempo.removeFromLeft (100).reduced (0, 2));
        tempo.removeFromLeft (6);
        syncBtn.setBounds (tempo.removeFromRight (52).reduced (0, 4));
        targetBpm.setBounds (tempo);
        h.removeFromRight (12);

        auto bpm = h.removeFromRight (150);
        bpmCaption.setBounds (bpm.removeFromTop (14));
        bpmHalf.setBounds (bpm.removeFromRight (34).reduced (1, 4));
        bpmDouble.setBounds (bpm.removeFromRight (34).reduced (1, 4));
        bpmValue.setBounds (bpm);
        h.removeFromRight (12);

        sampleName.setBounds (h.removeFromTop (24));
        sampleMeta.setBounds (h);
    }
    r.removeFromTop (gapY);

    //== control row
    {
        auto c = r.removeFromTop (controlsH);
        panels.push_back (c);
        c.reduce (8, 6);
        for (auto* id : { "gain", "filter", "attack", "release" })
            placeKnob (*knobById[id], c.removeFromLeft (74));
        c.removeFromLeft (12);
        auto play = c.removeFromLeft (300).withSizeKeepingCentre (300, 36);
        reverseBtn.setBounds (play.removeFromLeft (44).reduced (2, 0));
        play.removeFromLeft (6);
        oneShotBtn.setBounds (play.removeFromLeft (84).reduced (2, 0));
        loopBtn.setBounds (play.removeFromLeft (70).reduced (2, 0));
        monoBtn.setBounds (play.removeFromLeft (70).reduced (2, 0));
        c.removeFromLeft (16);

        auto stems = c.removeFromLeft (430);
        stemsCaption.setBounds (stems.removeFromTop (16).withTrimmedTop (2));
        auto sRow = stems.withSizeKeepingCentre (stems.getWidth(), 34).withY (stems.getY() + 8);
        stemsBtn.setBounds (sRow.removeFromLeft (104).reduced (2, 0));
        sRow.removeFromLeft (8);
        for (auto& b : stemBtns)
            b.setBounds (sRow.removeFromLeft (76).reduced (2, 0));
        status.setBounds (c.reduced (4, 0));
    }
    r.removeFromTop (gapY);

    waveform.setBounds (r.removeFromTop (waveH));
    r.removeFromTop (gapY);

    //== options
    if (showOptions)
    {
        auto o = r.removeFromTop (optionsH);
        panels.push_back (o);
        o.reduce (8, 6);
        for (auto* id : { "decay", "sustain", "resonance", "tune", "fine", "velocity", "bendRange", "threshold",
                          "baseNote", "zoneWidth", "rootNote" })
            placeKnob (*knobById[id], o.removeFromLeft (80));
        auto st = o.removeFromLeft (80);
        sliceTuneLabel.setBounds (st.removeFromTop (14));
        sliceTune.setBounds (st);
        monitorToggle.setBounds (o.withSizeKeepingCentre (o.getWidth(), 26));
        r.removeFromTop (gapY);
    }

    //== chop bar
    {
        auto b = r.removeFromTop (chopBarH);
        auto cap = [] (juce::Label& l, juce::Rectangle<int>& area, int w) { l.setBounds (area.removeFromLeft (w)); };
        cap (modeCaption, b, 66);
        modeBox.setBounds (b.removeFromLeft (118).reduced (0, 4));
        b.removeFromLeft (14);
        cap (methodCaption, b, 54);
        methodBox.setBounds (b.removeFromLeft (84).reduced (0, 4));
        b.removeFromLeft (14);
        cap (chopsCaption, b, 46);
        chopsBox.setBounds (b.removeFromLeft (84).reduced (0, 4));
        b.removeFromLeft (14);
        cap (sensCaption, b, 76);
        sensBar.setBounds (b.removeFromLeft (110).reduced (0, 9));
        b.removeFromLeft (14);
        chopBtn.setBounds (b.removeFromLeft (100).reduced (0, 3));
        b.removeFromLeft (6);
        clearChopsBtn.setBounds (b.removeFromLeft (64).reduced (0, 3));
        b.removeFromLeft (6);
        normBtn.setBounds (b.removeFromLeft (94).reduced (0, 3));
        info.setBounds (b.reduced (6, 0));
    }

    //== pads
    if (showChops || showMpc)
    {
        r.removeFromTop (gapY);
        auto p = r.removeFromTop (padsH);
        if (showChops && showMpc)
        {
            mpcPads.setBounds (p.removeFromRight (380));
            p.removeFromRight (12);
            chopPads.setBounds (p);
        }
        else if (showChops)
            chopPads.setBounds (p);
        else
            mpcPads.setBounds (p.withSizeKeepingCentre (640, p.getHeight()));
    }

    //== piano
    if (showKeys)
    {
        r.removeFromTop (gapY);
        auto k = r.removeFromTop (keysH);
        keyboard.setBounds (k);
        keyboard.setKeyWidth ((float) k.getWidth() / 50.0f);   // 50 white keys from C0 to C7
    }
    repaint();
}

//==============================================================================
void ChopKeyEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    const bool changed = model.refresh();
    waveform.refresh (changed);
    chopPads.repaint();
    mpcPads.repaint();
    updateInfo();
}

void ChopKeyEditor::updateInfo()
{
    auto s = proc.getSample();
    const double bpm = proc.getSampleBpm();
    bpmValue.setText (bpm > 0 ? juce::String (bpm, 2) : juce::String ("--"), juce::dontSendNotification);
    const double target = proc.getTargetBpm();
    juce::String t = target > 0 ? juce::String (target, 2) + " BPM" : juce::String ("-- BPM");
    if (proc.apvts.getRawParameterValue ("sync")->load() > 0.5f)
        t << (proc.getHostBpm() > 0 ? "  (host)" : "  (no host tempo)");
    targetBpm.setText (t, juce::dontSendNotification);

    if (s == nullptr)
    {
        sampleName.setText ("No sample loaded", juce::dontSendNotification);
        sampleMeta.setText ("LOAD a file, drop one here, or press REC", juce::dontSendNotification);
        info.setText ({}, juce::dontSendNotification);
        sliceTune.setEnabled (false);
        stemsBtn.setEnabled (false);
        for (auto& b : stemBtns) b.setEnabled (false);
        return;
    }

    const int sel = proc.getSelectedSlice();
    const int n = proc.getNumSlices();
    const auto pts = proc.getSlicePoints();
    sampleName.setText (s->name, juce::dontSendNotification);
    const double secs = s->seconds();
    sampleMeta.setText (juce::String::formatted ("%d:%05.2f", (int) secs / 60, std::fmod (secs, 60.0))
                            + "  |  " + juce::String (s->sampleRate / 1000.0, 1) + " kHz"
                            + (proc.hasStems() ? "  |  stems ready" : ""),
                        juce::dontSendNotification);

    if (n > 0)
    {
        const double chopLen = (proc.getSliceEnd (sel) - pts[(size_t) juce::jmin (sel, n - 1)]) / s->sampleRate;
        info.setText (juce::String (n) + " chops   |   chop " + juce::String (sel + 1) + " (" + juce::String (chopLen, 2)
                          + " s) on " + proc.describeSliceKeys (sel),
                      juce::dontSendNotification);
    }
    else
        info.setText ("No chops - press CHOP", juce::dontSendNotification);

    sliceTune.setEnabled (n > 0);
    sliceTune.setValue (proc.getSliceTune (sel), juce::dontSendNotification);
    stemsBtn.setEnabled (! proc.isSeparating());
    for (auto& b : stemBtns) b.setEnabled (proc.hasStems());
}

void ChopKeyEditor::setStatus (const juce::String& text, int seconds)
{
    status.setText (text, juce::dontSendNotification);
    statusTicks = 30 * seconds;
}

void ChopKeyEditor::timerCallback()
{
    // record / preview buttons
    const auto st = proc.getRecState();
    const bool armed = st == ChopKeyProcessor::RecState::Armed, recording = st == ChopKeyProcessor::RecState::Recording;
    recBtn.setToggleState (recording || (armed && (juce::Time::getMillisecondCounter() / 400) % 2), juce::dontSendNotification);
    if (armed || recording)
        waveform.repaint();

    const bool playing = proc.isPreviewPlaying();
    playBtn.setIcon (playing ? IconButton::Icon::Stop : IconButton::Icon::Play);
    playBtn.setToggleState (playing, juce::dontSendNotification);

    // flash the chop that was just hit
    const int count = proc.getTriggerCount();
    if (count != lastTriggerCount) { lastTriggerCount = count; flash = 1.0f; }
    else flash *= 0.85f;
    const float f = flash > 0.03f ? flash : 0.0f;
    const bool hasPlayhead = proc.getPlayheadSamplePos() >= 0.0;
    if (f > 0.0f || model.flashAmount > 0.0f || hasPlayhead || wasPlaying)
    {
        model.flashSlice = proc.getLastTriggeredSlice();
        model.flashSlot = proc.getLastSlot();
        model.flashAmount = f;
        waveform.repaint();
        chopPads.repaint();
        mpcPads.repaint();
    }
    wasPlaying = hasPlayhead;

    // background jobs
    if (proc.isSeparating())
    {
        status.setText (proc.getStemStage() + "  " + juce::String (juce::roundToInt (proc.getStemProgress() * 100.0f)) + "%",
                        juce::dontSendNotification);
        statusTicks = 2;
        stemsBtn.setEnabled (false);
    }
    else if (proc.isRendering())
    {
        status.setText ("Stretching  " + juce::String (juce::roundToInt (proc.getRenderProgress() * 100.0f)) + "%", juce::dontSendNotification);
        statusTicks = 2;
    }
    const auto msg = proc.takeMessage();
    if (msg.isNotEmpty())
    {
        setStatus (msg, 7);
        updateInfo();
    }
    if (statusTicks > 0 && --statusTicks == 0)
        status.setText ({}, juce::dontSendNotification);

    // things the host can change
    const int bank = proc.getPadBank();
    const int mode = (int) proc.apvts.getRawParameterValue ("mode")->load();
    if (bank != lastBank || mode != lastMode)
    {
        lastBank = bank;
        lastMode = mode;
        mpcPads.bankChanged();
        chopPads.repaint();
        updateInfo();
    }
    sensBar.setEnabled ((int) proc.apvts.getRawParameterValue ("chopMethod")->load() == 0);
    if (! targetBpm.isBeingEdited() && ! bpmValue.isBeingEdited() && ++infoTick % 10 == 0)
        updateInfo();
}

//==============================================================================
bool ChopKeyEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return ! files.isEmpty();   // try anything (WAV, AIFF, FLAC, MP3, M4A, files dragged from a DAW...)
}

void ChopKeyEditor::filesDropped (const juce::StringArray& files, int, int)
{
    juce::String err;
    const juce::File f (files[0]);
    setStatus (proc.loadFile (f, err) ? "Loaded " + f.getFileName() : err);
}
