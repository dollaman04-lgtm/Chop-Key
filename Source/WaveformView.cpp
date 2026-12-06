#include "WaveformView.h"

WaveformView::WaveformView (UiModel& m) : model (m), proc (m.proc)
{
    setRepaintsOnMouseActivity (false);
}

void WaveformView::refresh (bool sampleChanged)
{
    if (sampleChanged || model.shown == nullptr)
        setView (0.0, model.shown ? (double) model.shown->length() : 1.0);
    repaint();
}

void WaveformView::setView (double start, double len)
{
    const double total = model.shown ? (double) model.shown->length() : 1.0;
    len = juce::jlimit (juce::jmin (total, 2048.0), juce::jmax (1.0, total), len);
    start = juce::jlimit (0.0, juce::jmax (0.0, total - len), start);
    viewStart = start;
    viewLen = len;
    repaint();
}

int WaveformView::sampleToX (double s) const
{
    const auto a = mainArea();
    return a.getX() + (int) std::lround ((s - viewStart) / viewLen * a.getWidth());
}

int WaveformView::xToSample (int x) const
{
    const auto a = mainArea();
    const double s = viewStart + (double) (x - a.getX()) / juce::jmax (1, a.getWidth()) * viewLen;
    return (int) juce::jlimit (0.0, model.shown ? (double) model.shown->length() - 1 : 0.0, s);
}

int WaveformView::markerNear (int x) const
{
    int best = -1, bestDist = 6;
    for (size_t i = 1; i < model.points.size(); ++i)
    {
        const int d = std::abs (sampleToX (model.points[i]) - x);
        if (d < bestDist) { bestDist = d; best = (int) i; }
    }
    return best;
}

int WaveformView::sliceAt (int x) const
{
    const int s = xToSample (x);
    int idx = 0;
    for (size_t i = 0; i < model.points.size(); ++i)
        if (model.points[i] <= s) idx = (int) i;
    return idx;
}

void WaveformView::drawWave (juce::Graphics& g, juce::Rectangle<int> area, double start, double len, bool big)
{
    const auto& an = model.analysis;
    if (an.isEmpty())
        return;
    const float mid = (float) area.getCentreY();
    const float amp = area.getHeight() * 0.47f;
    for (int x = 0; x < area.getWidth(); ++x)
    {
        const int s0 = (int) (start + len * x / area.getWidth());
        const int s1 = juce::jmax (s0 + 1, (int) (start + len * (x + 1) / area.getWidth()));
        float lo, hi;
        an.minMax (s0, s1, lo, hi);
        const float peak = juce::jmax (hi, -lo);
        auto c = an.colourFor (s0, s1);
        // quiet parts get darker, loud parts brighter like a DJ waveform
        c = c.withMultipliedBrightness (juce::jlimit (0.35f, 1.0f, 0.35f + peak * 1.3f));
        g.setColour (c);
        const float top = mid - hi * amp, bot = mid - lo * amp;
        g.drawVerticalLine (area.getX() + x, top, juce::jmax (top + 1.0f, bot));
        if (big && peak > 0.02f)
        {
            g.setColour (c.brighter (0.6f).withAlpha (0.55f));
            g.drawVerticalLine (area.getX() + x, mid - hi * amp * 0.45f, juce::jmax (mid - hi * amp * 0.45f + 1.0f, mid - lo * amp * 0.45f));
        }
    }
}

void WaveformView::paint (juce::Graphics& g)
{
    const auto ov = overviewArea();
    const auto main = mainArea();
    g.setColour (Theme::screen);
    g.fillRect (ov);
    g.fillRect (main);

    if (model.shown != nullptr && ! model.analysis.isEmpty())
    {
        const double total = model.shown->length();
        const int sel = proc.getSelectedSlice();

        // ---- overview strip
        drawWave (g, ov.reduced (0, 3), 0.0, total, false);
        for (size_t i = 0; i < model.points.size(); ++i)
        {
            const float x = ov.getX() + (float) (model.points[i] / total * ov.getWidth());
            juce::Path flag;
            flag.addTriangle (x, (float) ov.getY(), x + 7.0f, (float) ov.getY(), x, ov.getY() + 9.0f);
            g.setColour (model.chopColour ((int) i));
            g.fillPath (flag);
        }
        const float vx = ov.getX() + (float) (viewStart / total * ov.getWidth());
        const float vw = juce::jmax (3.0f, (float) (viewLen / total * ov.getWidth()));
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillRect (vx, (float) ov.getY(), vw, (float) ov.getHeight());
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        g.drawRect (vx, (float) ov.getY(), vw, (float) ov.getHeight(), 1.0f);

        // ---- main view
        g.saveState();
        g.reduceClipRegion (main);

        // selected chop: gold block like the classic sample-selection look
        if (juce::isPositiveAndBelow (sel, (int) model.points.size()))
        {
            const int x0 = sampleToX (model.points[(size_t) sel]);
            const int x1 = sampleToX (proc.getSliceEnd (sel));
            auto selR = juce::Rectangle<int> (x0, main.getY() + 14, x1 - x0, main.getHeight() - 28);
            g.setColour (Theme::gold.withAlpha (0.28f));
            g.fillRect (selR);
            juce::Path a, b;
            a.addTriangle ((float) x0, (float) selR.getY(), x0 + 12.0f, (float) selR.getY(), (float) x0, selR.getY() + 12.0f);
            b.addTriangle ((float) x1, (float) selR.getBottom(), x1 - 12.0f, (float) selR.getBottom(), (float) x1, selR.getBottom() - 12.0f);
            g.setColour (Theme::gold);
            g.fillPath (a);
            g.fillPath (b);
            g.drawVerticalLine (x0, (float) selR.getY(), (float) selR.getBottom());
            g.drawVerticalLine (x1 - 1, (float) selR.getY(), (float) selR.getBottom());
        }
        if (juce::isPositiveAndBelow (model.flashSlice, (int) model.points.size()) && model.flashAmount > 0.0f)
        {
            const int x0 = sampleToX (model.points[(size_t) model.flashSlice]);
            const int x1 = sampleToX (proc.getSliceEnd (model.flashSlice));
            g.setColour (juce::Colours::white.withAlpha (0.12f * model.flashAmount));
            g.fillRect (x0, main.getY(), x1 - x0, main.getHeight());
        }

        drawWave (g, main.reduced (0, 16), viewStart, viewLen, true);

        // chop markers with coloured flags
        for (size_t i = 0; i < model.points.size(); ++i)
        {
            const int x = sampleToX (model.points[i]);
            if (x < main.getX() - 40 || x > main.getRight())
                continue;
            const auto c = model.chopColour ((int) i);
            g.setColour (((int) i == hoverMarker ? juce::Colours::white : c).withAlpha (0.85f));
            g.drawVerticalLine (x, (float) main.getY(), (float) main.getBottom());
            juce::Path flag;
            flag.addTriangle ((float) x, (float) main.getY(), x + 11.0f, (float) main.getY(), (float) x, main.getY() + 11.0f);
            g.setColour (c);
            g.fillPath (flag);

            const int nextX = i + 1 < model.points.size() ? sampleToX (model.points[i + 1]) : main.getRight();
            if (nextX - x >= 22)
            {
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                g.setFont (juce::FontOptions (11.0f).withStyle ("Bold"));
                g.drawText (juce::String ((int) i + 1), x + 3, main.getBottom() - 15, 30, 13, juce::Justification::left);
            }
        }

        // playhead
        const double ph = proc.getPlayheadSamplePos();
        if (ph >= 0.0)
        {
            const int x = sampleToX (ph);
            g.setColour (juce::Colours::white);
            g.fillRect (x - 1, main.getY(), 2, main.getHeight());
        }
        g.restoreState();
    }

    drawOverlay (g, main);
}

void WaveformView::drawOverlay (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto state = proc.getRecState();
    if (state == ChopKeyProcessor::RecState::Armed || state == ChopKeyProcessor::RecState::Recording)
    {
        auto box = r.withSizeKeepingCentre (juce::jmin (440, r.getWidth() - 20), 78);
        g.setColour (juce::Colour (0xee111111));
        g.fillRoundedRectangle (box.toFloat(), 8.0f);
        const bool recording = state == ChopKeyProcessor::RecState::Recording;
        g.setColour (recording ? Theme::rec : Theme::gold);
        g.setFont (juce::FontOptions (21.0f).withStyle ("Bold"));
        juce::String line;
        if (recording)
        {
            const double t = proc.getRecordedSeconds();
            line = juce::String::formatted ("REC  %d:%04.1f", (int) t / 60, std::fmod (t, 60.0));
        }
        else
            line = proc.hasInputBus() ? "WAITING FOR SIGNAL..." : "NO INPUT CONNECTED";
        g.drawText (line, box.removeFromTop (42), juce::Justification::centred);

        auto meter = box.reduced (24, 12).removeFromTop (12);
        g.setColour (Theme::edge);
        g.fillRoundedRectangle (meter.toFloat(), 3.0f);
        const float lvlDb = juce::Decibels::gainToDecibels (proc.getInputLevel(), -70.0f);
        const float frac = juce::jlimit (0.0f, 1.0f, (lvlDb + 70.0f) / 70.0f);
        g.setColour (lvlDb > -1.0f ? Theme::rec : juce::Colour (0xff57d36b));
        g.fillRoundedRectangle (meter.toFloat().withWidth (meter.getWidth() * frac), 3.0f);
        const float thr = proc.apvts.getRawParameterValue ("threshold")->load();
        const int tx = meter.getX() + (int) (meter.getWidth() * (thr + 70.0f) / 70.0f);
        g.setColour (Theme::gold);
        g.drawVerticalLine (tx, (float) meter.getY() - 3, (float) meter.getBottom() + 3);
        return;
    }

    if (model.shown != nullptr)
    {
        const bool playing = proc.isLiveChopping();
        const int assigned = proc.getNumAssignedSlots();
        if (assigned == 0 || playing)
        {
            const juce::String line = playing ? "LIVE CHOP  -  hit empty pads or keys to drop a chop at the playhead"
                                              : "Press PLAY (or hit any pad / key) and tap pads or keys to chop  -  or press AUTO CHOP";
            auto bar = r.removeFromTop (26).reduced (60, 3);
            g.setColour (juce::Colour (0xe0101010));
            g.fillRoundedRectangle (bar.toFloat(), 5.0f);
            g.setColour (playing ? Theme::rec : Theme::gold);
            g.setFont (juce::FontOptions (13.0f).withStyle ("Bold"));
            g.drawText (line, bar, juce::Justification::centred);
        }
    }

    if (model.shown == nullptr)
    {
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (17.0f));
        g.drawFittedText ("Drop a sound here, hit LOAD, or arm REC and play your record.\n"
                          "Click a chop to hear it  |  drag a line to move it  |  double-click to add a cut  |  right-click a line to remove it  |  scroll to zoom",
                          r.reduced (20), juce::Justification::centred, 3);
    }
}

void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    const int m = mainArea().contains (e.getPosition()) ? markerNear (e.x) : -1;
    setMouseCursor (m > 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    if (m != hoverMarker) { hoverMarker = m; repaint(); }
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    if (model.shown == nullptr)
        return;

    if (overviewArea().contains (e.getPosition()))
    {
        draggingOverview = true;
        const double total = model.shown->length();
        setView ((double) e.x / getWidth() * total - viewLen * 0.5, viewLen);
        return;
    }

    const int m = markerNear (e.x);
    if (e.mods.isPopupMenu())
    {
        if (m > 0)
            proc.removeSlice (m);
        return;
    }
    if (m > 0)
    {
        dragIndex = m;
        return;
    }

    const int slice = sliceAt (e.x);
    proc.setSelectedSlice (slice);
    proc.triggerSlice (slice, true);
    auditionSlice = slice;
    repaint();
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (draggingOverview && model.shown != nullptr)
    {
        setView ((double) e.x / getWidth() * model.shown->length() - viewLen * 0.5, viewLen);
        return;
    }
    if (dragIndex > 0)
        proc.moveSlice (dragIndex, xToSample (e.x));
}

void WaveformView::mouseUp (const juce::MouseEvent&)
{
    if (auditionSlice >= 0)
        proc.triggerSlice (auditionSlice, false);
    auditionSlice = -1;
    dragIndex = -1;
    draggingOverview = false;
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (model.shown == nullptr || ! mainArea().contains (e.getPosition()) || markerNear (e.x) > 0)
        return;
    proc.addSliceAt (xToSample (e.x));
}

void WaveformView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (model.shown == nullptr)
        return;
    if (std::abs (w.deltaX) > std::abs (w.deltaY) || e.mods.isShiftDown())
    {
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        setView (viewStart - d * viewLen * 0.5, viewLen);
        return;
    }
    const double anchor = viewStart + (double) (e.x - mainArea().getX()) / juce::jmax (1, mainArea().getWidth()) * viewLen;
    const double factor = std::pow (0.8, w.deltaY * 4.0);
    const double newLen = viewLen * factor;
    const double frac = (anchor - viewStart) / viewLen;
    setView (anchor - frac * newLen, newLen);
}
