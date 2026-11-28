#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include "UiModel.h"

/** Overview strip + zoomable, frequency-coloured waveform with chop markers.
    Click a chop to hear it, drag a marker to move it, double-click to add a cut,
    right-click a marker to remove it, mouse wheel to zoom, click the overview to jump. */
class WaveformView : public juce::Component
{
public:
    explicit WaveformView (UiModel&);

    void refresh (bool sampleChanged);
    void paint (juce::Graphics&) override;
    void resized() override {}
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr int overviewH = 26;

private:
    juce::Rectangle<int> mainArea() const { return getLocalBounds().withTrimmedTop (overviewH + 4); }
    juce::Rectangle<int> overviewArea() const { return getLocalBounds().removeFromTop (overviewH); }
    int sampleToX (double s) const;
    int xToSample (int x) const;
    int markerNear (int x) const;
    int sliceAt (int x) const;
    void setView (double start, double len);
    void drawWave (juce::Graphics&, juce::Rectangle<int> area, double start, double len, bool big);
    void drawOverlay (juce::Graphics&, juce::Rectangle<int>);

    UiModel& model;
    ChopKeyProcessor& proc;
    double viewStart = 0.0, viewLen = 1.0;
    int dragIndex = -1, auditionSlice = -1, hoverMarker = -1;
    bool draggingOverview = false;
};
