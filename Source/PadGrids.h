#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include "UiModel.h"

/** 128 coloured chop pads (16 x 8). Click to play, drag one onto an MPC pad to assign it. */
class ChopPadGrid : public juce::Component, public juce::DragAndDropTarget
{
public:
    static constexpr int cols = 16, rows = 8;
    explicit ChopPadGrid (UiModel& m) : model (m), proc (m.proc) {}

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    juce::Rectangle<int> padBounds (int index) const;
    int padAt (juce::Point<int>) const;

    UiModel& model;
    ChopKeyProcessor& proc;
    int pressed = -1, hover = -1;
    bool dragStarted = false;
};

/** 16 MPC-style pads with banks A-H (128 pads). Drop chops on them, drag pads to move,
    right-click to clear. Pad 1 is bottom-left like on the MPC. */
class MpcPadPanel : public juce::Component, public juce::DragAndDropTarget
{
public:
    explicit MpcPadPanel (UiModel&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails& d) override { itemDragMove (d); }
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override { dropHover = -1; repaint(); }
    void itemDropped (const SourceDetails&) override;

    void bankChanged();

private:
    juce::Rectangle<int> padArea() const;
    juce::Rectangle<int> padBounds (int padInBank) const;
    int padAt (juce::Point<int>) const;    // pad in bank, or -1
    int globalPad (int padInBank) const { return proc.getPadBank() * 16 + padInBank; }

    UiModel& model;
    ChopKeyProcessor& proc;
    juce::OwnedArray<juce::TextButton> bankButtons;
    juce::TextButton fillBtn { "FILL" }, clearBtn { "CLEAR" };
    juce::Label title;
    int pressed = -1, dropHover = -1;
    bool dragStarted = false;
};
