#include "LoopEditor.h"
#include "../Model/LoopTemplates.h"
#include <map>

#include <numeric>

namespace kaia
{

namespace
{
    constexpr int kRulerHeight = 20;
    constexpr int kHeaderWidth = 128;
    constexpr int kLaneGap = 6;
    constexpr int kMinCellWidth = 14, kMaxCellWidth = 44;
    constexpr int kBeatGap = 6;   // extra space between beats, so they stand apart

    // Steps from one beat line on a step boundary to the next (more than a beat with triplet grids)
    int stepsPerGap (const Loop& loop)
    {
        auto stepTicks = juce::jmax (1, loop.stepTicks()), beatTicks = kLoopPpq * 4 / loop.denominator;
        return juce::jmax (1, beatTicks / std::gcd (stepTicks, beatTicks));
    }

    // Vertical layout shared by the grid and the row headers: ruler, 16 rows, velocity lane
    struct GridLayout
    {
        float rowHeight;
        int rowsBottom, laneTop, laneHeight;

        explicit GridLayout (int height)
        {
            laneHeight = juce::jlimit (34, 64, height / 8);
            laneTop = height - laneHeight;
            rowsBottom = laneTop - kLaneGap;
            rowHeight = (float) juce::jmax (kPadsPerBank, rowsBottom - kRulerHeight) / (float) kPadsPerBank;
        }

        int rowTop (int row) const noexcept     { return kRulerHeight + (int) std::round ((float) row * rowHeight); }
        int rowAt (int y) const noexcept        { return juce::jlimit (0, kPadsPerBank - 1, (int) ((float) (y - kRulerHeight) / rowHeight)); }
        juce::Rectangle<int> lane (int x, int w) const   { return { x, laneTop, w, laneHeight }; }
    };

    int padNoteForAudition (const Pad& pad)
    {
        return pad.isKeygroup() ? juce::jlimit (pad.noteLow, pad.noteHigh, 60) : pad.note;
    }

    juce::String padLabel (const Kit& kit, int padIndex)
    {
        if (padIndex < 0 || padIndex >= (int) kit.pads.size())
            return {};
        auto& pad = kit.pads[(size_t) padIndex];
        if (pad.name.isNotEmpty())
            return pad.name;
        for (auto& l : pad.layers)
            if (l.hasSample())
                return l.sample.displayName();
        return {};
    }

    juce::String bpmText (double bpm)
    {
        return juce::String (bpm, std::abs (bpm - std::round (bpm)) < 0.05 ? 0 : 1);
    }
}

//==============================================================================
class LoopEditor::Grid : public juce::Component
{
public:
    explicit Grid (LoopEditor& o) : owner (o) {}

    int cellWidth = 24;
    int gapSteps = 4;   // a gap of kBeatGap after every gapSteps cells (where a beat starts)
    int playStep = -1;

    int stepX (int step) const noexcept     { return step * cellWidth + (step / gapSteps) * kBeatGap; }
    int gridWidth (int steps) const noexcept { return steps > 0 ? stepX (steps - 1) + cellWidth : 0; }

    // The step under x (a gap belongs half to each neighbour)
    int stepAt (int x) const noexcept
    {
        auto period = gapSteps * cellWidth + kBeatGap;
        auto group = juce::jmax (0, x) / period, within = juce::jmax (0, x) - group * period;
        auto inGroup = within >= gapSteps * cellWidth + kBeatGap / 2 ? gapSteps : juce::jmin (gapSteps - 1, within / juce::jmax (1, cellWidth));
        return group * gapSteps + inGroup;
    }

    // Where a tick lies: in the middle of the gap on a beat boundary, else inside its step
    float tickX (int tick, int stepTicks) const noexcept
    {
        auto step = tick / stepTicks, rest = tick % stepTicks;
        if (rest == 0 && step > 0 && step % gapSteps == 0)
            return (float) stepX (step) - (float) kBeatGap * 0.5f;
        return (float) stepX (step) + (float) rest / (float) stepTicks * (float) cellWidth;
    }

    GridLayout layout() const               { return GridLayout (getHeight()); }

    juce::Rectangle<int> cellBounds (int row, int step) const
    {
        auto l = layout();
        auto y0 = l.rowTop (row), y1 = l.rowTop (row + 1);
        return { stepX (step), y0, cellWidth, y1 - y0 };
    }

    juce::Rectangle<int> columnBounds (int step) const   { return { stepX (step), 0, cellWidth, getHeight() }; }

    bool cellAt (juce::Point<int> p, int& row, int& step) const
    {
        auto l = layout();
        if (p.y < kRulerHeight || p.y >= l.rowsBottom || p.x < 0)
            return false;
        row = l.rowAt (p.y);
        step = stepAt (p.x);
        return step < owner.processor.getLoop().numSteps();
    }

    void paint (juce::Graphics& g) override
    {
        auto& loop = owner.processor.getLoop();
        auto& kit = owner.processor.getKit();
        const auto l = layout();
        const auto steps = loop.numSteps(), stepTicks = loop.stepTicks();
        const auto barTicks = loop.ticksPerBar(), beatTicks = kLoopPpq * 4 / loop.denominator;
        auto clip = g.getClipBounds();
        auto firstStep = juce::jlimit (0, juce::jmax (0, steps - 1), stepAt (clip.getX())), endStep = juce::jmin (steps - 1, stepAt (clip.getRight()));

        // Ruler: bar numbers, and beats where there is room
        for (int s = firstStep; s <= endStep; ++s)
        {
            auto tick = s * stepTicks;
            auto area = juce::Rectangle<int> (stepX (s) + 3, 0, 60, kRulerHeight);
            if (tick % barTicks == 0)
            {
                g.setColour (Colours::text);
                g.setFont (uiFont (12.0f, true));
                g.drawText (juce::String (tick / barTicks + 1), area, juce::Justification::centredLeft);
            }
            else if (tick % beatTicks == 0 && cellWidth * loop.stepsPerBeat() >= 22)
            {
                g.setColour (Colours::textDim);
                g.setFont (uiFont (10.0f));
                g.drawText (juce::String (tick / barTicks + 1) + "." + juce::String ((tick % barTicks) / beatTicks + 1),
                            area, juce::Justification::centredLeft);
            }
        }

        // Playhead column
        if (playStep >= firstStep && playStep <= endStep)
        {
            g.setColour (Colours::text.withAlpha (0.07f));
            g.fillRect (columnBounds (playStep).withBottom (l.rowsBottom));
            setInk (g, columnBounds (playStep).toFloat());
            g.fillRect (columnBounds (playStep).withHeight (3));
        }

        auto disabledPads = owner.processor.getDisabledPads();
        for (int row = 0; row < kPadsPerBank; ++row)
        {
            auto pad = owner.rowToPad (row);
            auto loaded = pad < (int) kit.pads.size() && ! kit.pads[(size_t) pad].layers.empty();
            auto rowOff = ! kit.isKeygroupProgram && isPadInMask (disabledPads, pad);
            auto rowAlpha = rowOff ? 0.35f : 1.0f;

            for (int s = firstStep; s <= endStep; ++s)
            {
                auto tick = s * stepTicks;
                auto r = cellBounds (row, s).toFloat().reduced (cellWidth < 20 ? 1.0f : 1.5f, 1.5f);
                auto shade = ((tick / beatTicks) % 2) == 0;
                bool offGrid = false;
                auto velocity = loop.cellVelocity (pad, s, &offGrid);

                if (velocity > 0)
                {
                    auto alpha = (velocity >= Loop::kAccentVelocity ? 1.0f : 0.3f + 0.55f * (float) velocity / 127.0f) * rowAlpha;
                    setInk (g, r, alpha);
                    g.fillRoundedRectangle (r, 3.0f);
                    if (s == playStep)
                    {
                        g.setColour (juce::Colours::white.withAlpha (0.35f * rowAlpha));
                        g.fillRoundedRectangle (r, 3.0f);
                    }
                    if (velocity >= Loop::kAccentVelocity)
                    {
                        g.setColour (juce::Colours::white.withAlpha (0.8f * rowAlpha));
                        g.drawRoundedRectangle (r.reduced (1.0f), 2.5f, 1.2f);
                    }
                    if (offGrid)
                    {
                        // Written with another grid: a notch shows the hit isn't on the step's start
                        g.setColour (Colours::background.withAlpha (0.7f));
                        g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (r.getCentre()));
                    }
                }
                else
                {
                    auto base = loaded ? Colours::padLoaded : Colours::padEmpty;
                    g.setColour ((shade ? base.brighter (0.12f) : base).withMultipliedAlpha (rowAlpha));
                    g.fillRoundedRectangle (r, 3.0f);
                }
            }
        }

        paintLane (g, l, firstStep, endStep);

        // Beat lines: thin and faint, in the gaps between beats (a beat can fall inside a step with triplet grids)
        g.setColour (Colours::textDim.withAlpha (0.3f));
        for (auto beat = (firstStep * stepTicks) / beatTicks; beat * beatTicks <= (endStep + 1) * stepTicks; ++beat)
        {
            auto tick = beat * beatTicks;
            if (tick % barTicks == 0)
                continue;
            auto x = tickX (tick, stepTicks);
            g.fillRect (juce::Rectangle<float> (x - 0.5f, (float) kRulerHeight, 1.0f, (float) (getHeight() - kRulerHeight)));
        }

        // Bar lines
        g.setColour (Colours::outline.brighter (0.4f));
        for (int s = firstStep; s <= endStep + 1; ++s)
            if ((s * stepTicks) % barTicks == 0 && s > 0)
                g.fillRect (juce::Rectangle<float> (tickX (s * stepTicks, stepTicks) - 1.0f, (float) kRulerHeight, 2.0f, (float) (getHeight() - kRulerHeight)));
    }

    // Velocities of the selected pad's hits, as bars
    void paintLane (juce::Graphics& g, const GridLayout& l, int firstStep, int endStep)
    {
        auto& loop = owner.processor.getLoop();
        auto pad = owner.processor.selectedPad;
        const auto stepTicks = loop.stepTicks(), beatTicks = kLoopPpq * 4 / loop.denominator;
        auto lane = l.lane (stepX (firstStep), stepX (endStep) + cellWidth - stepX (firstStep)).toFloat();

        g.setColour (Colours::panelRaised);
        g.fillRect (lane);
        for (int s = firstStep; s <= endStep; ++s)
        {
            auto column = juce::Rectangle<float> ((float) stepX (s), lane.getY(), (float) cellWidth, lane.getHeight());
            if (((s * stepTicks / beatTicks) % 2) == 0)
            {
                g.setColour (Colours::text.withAlpha (0.025f));
                g.fillRect (column);
            }
            auto velocity = loop.cellVelocity (pad, s);
            if (velocity <= 0)
                continue;
            auto bar = column.reduced (cellWidth < 20 ? 2.0f : 3.0f, 2.0f);
            bar = bar.withTop (bar.getBottom() - juce::jmax (2.0f, bar.getHeight() * (float) velocity / 127.0f));
            setInk (g, bar, 0.45f + 0.55f * (float) velocity / 127.0f);
            g.fillRoundedRectangle (bar, 1.5f);
            if (s == editedStep)
            {
                g.setColour (Colours::text);
                g.setFont (uiFont (10.0f, true));
                g.drawText (juce::String (velocity), column.withHeight (12.0f).translated (0.0f, 1.0f).toNearestInt(),
                            juce::Justification::centred, false);
            }
        }
        // The normal velocity, for reference
        g.setColour (Colours::text.withAlpha (0.12f));
        auto inner = lane.reduced (0.0f, 2.0f);
        g.fillRect (lane.getX(), inner.getBottom() - inner.getHeight() * (float) Loop::kNormalVelocity / 127.0f, lane.getWidth(), 1.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        lastRow = lastStep = -1;
        paintVelocity = -1;
        laneEditing = false;

        auto l = layout();
        if (e.y >= l.laneTop)
        {
            laneEditing = true;
            editLane (e.getPosition(), true);
            return;
        }

        int row, step;
        if (! cellAt (e.getPosition(), row, step))
            return;

        auto pad = owner.rowToPad (row);
        auto current = owner.processor.getLoop().cellVelocity (pad, step);
        if (e.mods.isPopupMenu() || e.mods.isShiftDown())
            paintVelocity = current >= Loop::kAccentVelocity ? Loop::kNormalVelocity : Loop::kAccentVelocity;
        else
            paintVelocity = current > 0 ? 0 : Loop::kNormalVelocity;
        apply (row, step);

        // Hear the pad when a hit is set
        auto& kit = owner.processor.getKit();
        if (paintVelocity > 0 && pad < (int) kit.pads.size())
        {
            auditionNote = padNoteForAudition (kit.pads[(size_t) pad]);
            if (auditionNote >= 0)
                owner.processor.getEngine().auditionNoteOn (auditionNote, paintVelocity);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (laneEditing)
        {
            editLane (e.getPosition(), false);
            return;
        }
        int row, step;
        if (paintVelocity >= 0 && cellAt (e.getPosition(), row, step) && (row != lastRow || step != lastStep))
            apply (row, step);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (auditionNote >= 0)
            owner.processor.getEngine().auditionNoteOff (auditionNote);
        auditionNote = -1;
        paintVelocity = -1;
        laneEditing = false;
        if (editedStep >= 0)
        {
            editedStep = -1;
            repaint (layout().lane (0, getWidth()));
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (e.y >= layout().laneTop ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    }

private:
    void apply (int row, int step);

    // Sets the velocity of the selected pad's hit under the mouse (and the steps passed since the
    // last drag position, so quick drags draw a line)
    void editLane (juce::Point<int> p, bool first)
    {
        auto& loop = owner.processor.getLoop();
        auto l = layout();
        auto step = juce::jlimit (0, loop.numSteps() - 1, stepAt (p.x));
        auto inner = l.lane (0, getWidth()).reduced (0, 2);
        auto velocity = juce::jlimit (1, 127, juce::roundToInt (127.0f * (float) (inner.getBottom() - p.y) / (float) juce::jmax (1, inner.getHeight())));
        auto pad = owner.processor.selectedPad;

        auto from = first || lastStep < 0 ? step : lastStep;
        auto fromVelocity = first || lastStep < 0 ? velocity : lastVelocity;
        owner.processor.editLoop ([=] (Loop& lp)
        {
            auto lo = juce::jmin (from, step), hi = juce::jmax (from, step);
            for (int s = lo; s <= hi; ++s)
            {
                auto t = hi == lo ? 1.0f : (float) (s - from) / (float) (step - from);
                lp.setCellVelocity (pad, s, juce::roundToInt ((float) fromVelocity + t * (float) (velocity - fromVelocity)));
            }
        });
        lastStep = step;
        lastVelocity = velocity;
        editedStep = step;
        repaint();
    }

    LoopEditor& owner;
    int paintVelocity = -1, lastRow = -1, lastStep = -1, lastVelocity = 0, auditionNote = -1, editedStep = -1;
    bool laneEditing = false;
};

//==============================================================================
class LoopEditor::RowHeaders : public juce::Component
{
public:
    explicit RowHeaders (LoopEditor& o) : owner (o) {}

    void paint (juce::Graphics& g) override
    {
        auto& kit = owner.processor.getKit();
        auto& loop = owner.processor.getLoop();
        auto disabledPads = owner.processor.getDisabledPads();
        const GridLayout l (getHeight());

        // The bank shown, and the other banks this pattern plays
        auto top = juce::Rectangle<int> (6, 0, getWidth() - 10, kRulerHeight);
        g.setColour (Colours::textDim);
        g.setFont (uiFont (11.0f, true));
        g.drawText ("BANK " + juce::String::charToString ((juce::juce_wchar) ('A' + owner.processor.selectedBank)),
                    top, juce::Justification::centredLeft);
        std::array<bool, kNumBanks> used {};
        auto length = loop.lengthTicks();
        for (auto& h : loop.pattern().hits)
            if (h.tick < length)
                used[(size_t) (h.pad / kPadsPerBank)] = true;
        juce::String others;
        for (int b = 0; b < kNumBanks; ++b)
            if (used[(size_t) b] && b != owner.processor.selectedBank)
                others << (others.isEmpty() ? "+" : " ") << juce::String::charToString ((juce::juce_wchar) ('A' + b));
        if (others.isNotEmpty())
        {
            g.setFont (uiFont (10.0f));
            g.drawText (others, top, juce::Justification::centredRight);
        }

        for (int row = 0; row < kPadsPerBank; ++row)
        {
            auto pad = owner.rowToPad (row);
            auto y0 = (float) l.rowTop (row), y1 = (float) l.rowTop (row + 1);
            auto r = juce::Rectangle<float> (0.0f, y0, (float) getWidth() - 4.0f, y1 - y0).reduced (0.0f, 1.5f);
            auto loaded = pad < (int) kit.pads.size() && ! kit.pads[(size_t) pad].layers.empty();
            auto rowOff = ! kit.isKeygroupProgram && isPadInMask (disabledPads, pad);
            auto selected = pad == owner.processor.selectedPad;

            g.setColour (selected ? Colours::panelRaised.brighter (0.08f) : Colours::panelRaised);
            g.fillRoundedRectangle (r, 3.0f);
            if (selected)
                drawInkOutline (g, r.reduced (0.5f), 3.0f);

            auto text = r.toNearestInt().reduced (6, 0);
            auto alpha = rowOff ? 0.4f : 1.0f;
            auto small = r.getHeight() < 18.0f;
            g.setFont (uiFont (small ? 11.0f : 12.0f, true));
            g.setColour ((loop.padHasHits (pad) ? Colours::text : Colours::textDim).withMultipliedAlpha (alpha));
            g.drawText (padName (pad), text.removeFromLeft (30), juce::Justification::centredLeft);
            g.setFont (uiFont (small ? 10.0f : 11.0f));
            g.setColour ((loaded ? Colours::text : Colours::textDim).withMultipliedAlpha (alpha * 0.85f));
            g.drawText (loaded ? padLabel (kit, pad) : juce::String ("empty"), text, juce::Justification::centredLeft, true);
        }

        // Velocity lane caption: which pad it shows
        auto lane = l.lane (0, getWidth() - 4).toFloat();
        g.setColour (Colours::panelRaised);
        g.fillRoundedRectangle (lane, 3.0f);
        auto text = lane.toNearestInt().reduced (6, 3);
        g.setColour (Colours::textDim);
        g.setFont (uiFont (10.0f, true));
        g.drawText ("VELOCITY", text.removeFromTop (text.getHeight() / 2), juce::Justification::bottomLeft);
        g.setColour (Colours::text);
        g.setFont (uiFont (11.0f));
        auto pad = owner.processor.selectedPad;
        g.drawText (padName (pad) + "  " + padLabel (kit, pad), text, juce::Justification::topLeft, true);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const GridLayout l (getHeight());
        if (e.y < kRulerHeight || e.y >= l.rowsBottom)
            return;
        auto row = l.rowAt (e.y);
        auto pad = owner.rowToPad (row);
        auto& kit = owner.processor.getKit();

        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addSectionHeader ("Pad " + padName (pad));
            menu.addItem (1, "Clear this row", owner.processor.getLoop().padHasHits (pad));
            menu.showMenuAsync (juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<LoopEditor> (&owner), pad] (int result)
            {
                if (result == 1 && safe != nullptr)
                {
                    safe->processor.editLoop ([pad] (Loop& lp) { lp.clearPad (pad); });
                    safe->refresh();
                }
            });
            return;
        }

        if (owner.onPadSelected)
            owner.onPadSelected (pad);
        if (pad < (int) kit.pads.size())
        {
            auditionNote = padNoteForAudition (kit.pads[(size_t) pad]);
            if (auditionNote >= 0)
                owner.processor.getEngine().auditionNoteOn (auditionNote, 110);
        }
        repaint();
        owner.grid->repaint();      // the velocity lane follows the selected pad
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (auditionNote >= 0)
            owner.processor.getEngine().auditionNoteOff (auditionNote);
        auditionNote = -1;
    }

private:
    LoopEditor& owner;
    int auditionNote = -1;
};

//==============================================================================
// The eight patterns: click one to edit and play it (while playing, it takes over at the end of
// the playing pattern); right-click to copy or clear
class LoopEditor::PatternBar : public juce::Component,
                               public juce::SettableTooltipClient
{
public:
    explicit PatternBar (LoopEditor& o) : owner (o)
    {
        setTooltip ("Patterns: click one to edit and play it. While the loop plays, the next pattern starts when the playing one ends. "
                    "Right-click to copy or clear.");
    }

    int playing = -1;
    bool blink = false;

    juce::Rectangle<float> cell (int i) const
    {
        auto w = (float) getWidth() / (float) kLoopPatterns;
        return juce::Rectangle<float> ((float) i * w, 0.0f, w, (float) getHeight()).reduced (1.5f, 0.0f);
    }

    void paint (juce::Graphics& g) override
    {
        auto& loop = owner.processor.getLoop();
        for (int i = 0; i < kLoopPatterns; ++i)
        {
            auto r = cell (i);
            auto selected = i == loop.current;
            auto queued = selected && playing >= 0 && playing != i;
            auto used = ! loop.patterns[(size_t) i].isEmpty();

            if (selected && ! (queued && blink))
            {
                setInk (g, r, Colours::gradient ? 0.35f : 1.0f);
                g.fillRoundedRectangle (r, 4.0f);
                if (Colours::gradient)
                    drawInkOutline (g, r.reduced (0.5f), 4.0f);
            }
            else
            {
                g.setColour (Colours::panelRaised);
                g.fillRoundedRectangle (r, 4.0f);
                g.setColour (Colours::outline);
                g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
            }

            g.setColour (selected && ! Colours::gradient && ! (queued && blink) ? juce::Colours::white
                                                                               : (used ? Colours::text : Colours::textDim));
            g.setFont (uiFont (12.0f, used));
            g.drawText (juce::String (i + 1), r.toNearestInt(), juce::Justification::centred);

            if (i == playing)
            {
                // The pattern that plays now
                auto bar = r.reduced (5.0f, 0.0f).removeFromBottom (3.0f).translated (0.0f, -2.0f);
                if (selected && ! Colours::gradient)
                    g.setColour (juce::Colours::white);
                else
                    setInk (g, bar);
                g.fillRoundedRectangle (bar, 1.5f);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto index = juce::jlimit (0, kLoopPatterns - 1, (int) ((float) e.x / ((float) getWidth() / (float) kLoopPatterns)));
        if (e.mods.isPopupMenu())
        {
            showMenu (index);
            return;
        }
        owner.processor.editLoop ([index] (Loop& l) { l.current = index; });
        owner.refresh();
    }

private:
    void showMenu (int index)
    {
        auto& loop = owner.processor.getLoop();
        juce::PopupMenu copyTo;
        for (int i = 0; i < kLoopPatterns; ++i)
            if (i != index)
                copyTo.addItem (100 + i, "Pattern " + juce::String (i + 1) + (loop.patterns[(size_t) i].isEmpty() ? "" : " (replace)"));
        juce::PopupMenu menu;
        menu.addSectionHeader ("Pattern " + juce::String (index + 1));
        menu.addSubMenu ("Copy to", copyTo, ! loop.patterns[(size_t) index].isEmpty());
        menu.addItem (1, "Clear", ! loop.patterns[(size_t) index].isEmpty() || loop.patterns[(size_t) index].bars != 1);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                            [safe = juce::Component::SafePointer<LoopEditor> (&owner), index] (int result)
        {
            if (safe == nullptr || result == 0)
                return;
            if (result == 1)
                safe->processor.editLoop ([index] (Loop& l) { l.patterns[(size_t) index] = {}; });
            else if (result >= 100 && result < 100 + kLoopPatterns)
                safe->processor.editLoop ([index, target = result - 100] (Loop& l)
                                          { l.patterns[(size_t) target] = l.patterns[(size_t) index]; });
            safe->refresh();
        });
    }

    LoopEditor& owner;
};

void LoopEditor::Grid::apply (int row, int step)
{
    lastRow = row;
    lastStep = step;
    auto pad = owner.rowToPad (row);
    auto velocity = paintVelocity;
    owner.processor.editLoop ([=] (Loop& l) { l.setCell (pad, step, velocity); });
    repaint (cellBounds (row, step));
    repaint (layout().lane (stepX (step), cellWidth));
    owner.headers->repaint();
    owner.patternBar->repaint();
}

//==============================================================================
// Drag it into the DAW: the pattern as a MIDI file. A click opens the MIDI menu (MIDI out, save).
class LoopEditor::MidiButton : public juce::TextButton
{
public:
    explicit MidiButton (LoopEditor& o) : juce::TextButton ("Drag MIDI"), owner (o)
    {
        setTooltip ("Drag this into your DAW: the pattern as a MIDI clip (swing included). "
                    "Click for MIDI out (lit while the loop sends MIDI) and saving a MIDI file.");
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragged = false;
        juce::TextButton::mouseDown (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged || e.getDistanceFromDragStart() < 6)
            return;
        dragged = true;
        juce::String error;
        auto file = owner.processor.writeLoopMidiFile (owner.processor.getLoop().current, error);
        if (! file.existsAsFile())
        {
            owner.showMessage (error.isNotEmpty() ? error : juce::String ("Couldn't write the MIDI file"));
            return;
        }
        owner.showMessage ("Drop it on a track of your DAW");
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
    }

    void clicked() override
    {
        if (! dragged)
            owner.showMidiMenu();
    }

private:
    LoopEditor& owner;
    bool dragged = false;
};

//==============================================================================
LoopEditor::LoopEditor (KaiaProcessor& p) : processor (p)
{
    grid = std::make_unique<Grid> (*this);
    headers = std::make_unique<RowHeaders> (*this);
    patternBar = std::make_unique<PatternBar> (*this);
    midiButton = std::make_unique<MidiButton> (*this);

    playButton.setClickingTogglesState (false);
    playButton.setTooltip ("Play or stop the loop. With Sync to DAW it plays along while the DAW's transport runs.");
    playButton.onClick = [this]
    {
        processor.setLoopPlaying (! processor.isLoopPlaying());
        updateControls();
    };
    addAndMakeVisible (playButton);

    syncButton.setTooltip ("Follow the DAW's tempo and song position (the loop lines up with its bars). Off: the tempo set here.");
    syncButton.onClick = [this]
    {
        auto sync = syncButton.getToggleState();
        processor.editLoop ([sync] (Loop& l) { l.syncToHost = sync; });
        updateControls();
    };
    addAndMakeVisible (syncButton);

    auto styleBar = [] (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::LinearBar);
        s.setTextBoxIsEditable (true);
        s.setVelocityBasedMode (false);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::textBoxTextColourId, Colours::text);
    };

    styleBar (bpmSlider);
    bpmSlider.setRange (20.0, 300.0, 0.1);
    bpmSlider.textFromValueFunction = [] (double v) { return bpmText (v); };
    bpmSlider.setMouseDragSensitivity (600);
    bpmSlider.setDoubleClickReturnValue (true, 120.0);
    bpmSlider.setTooltip ("Tempo in beats per minute (drag, or double-click to type)");
    bpmSlider.onValueChange = [this]
    {
        auto bpm = bpmSlider.getValue();
        if (! processor.getEngine().isTempoFromHost() || ! processor.getLoop().syncToHost)
            processor.editLoop ([bpm] (Loop& l) { l.bpm = bpm; });
    };
    addAndMakeVisible (bpmSlider);

    styleBar (swingSlider);
    swingSlider.setRange (50.0, (double) Loop::kMaxSwing, 1.0);
    swingSlider.textFromValueFunction = [] (double v) { return v <= 50.0 ? juce::String ("Off") : juce::String ((int) v) + "%"; };
    swingSlider.valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("0123456789").isEmpty() ? 50.0 : t.getDoubleValue(); };
    swingSlider.setMouseDragSensitivity (300);
    swingSlider.setDoubleClickReturnValue (true, 50.0);
    swingSlider.setTooltip ("Swing: moves every second 8th or 16th note later (50% = straight, 66% = triplet feel). "
                            "Double-click to switch it off.");
    swingSlider.onValueChange = [this]
    {
        auto swing = (int) swingSlider.getValue();
        processor.editLoop ([swing] (Loop& l) { l.swing = swing; });
    };
    addAndMakeVisible (swingSlider);

    swingUnitBox.addItem ("8th", (int) LoopGrid::Eighth + 1);
    swingUnitBox.addItem ("16th", (int) LoopGrid::Sixteenth + 1);
    swingUnitBox.setTooltip ("Which notes swing: pairs of 8th or of 16th notes");
    swingUnitBox.onChange = [this]
    {
        auto v = swingUnitBox.getSelectedId() - 1;
        if (v >= 0)
            processor.editLoop ([v] (Loop& l) { l.swingUnit = (LoopGrid) v; });
    };
    addAndMakeVisible (swingUnitBox);

    for (int n = 1; n <= 16; ++n)
        numeratorBox.addItem (juce::String (n), n);
    for (int d : { 2, 4, 8, 16 })
        denominatorBox.addItem (juce::String (d), d);
    for (auto g : gridsInMenuOrder())
        gridBox.addItem (gridName (g), (int) g + 1);
    for (int b : { 1, 2, 3, 4, 6, 8 })
        barsBox.addItem (juce::String (b), b);

    numeratorBox.setTooltip ("Beats per bar");
    denominatorBox.setTooltip ("Beat value");
    gridBox.setTooltip ("Step length: quarter to 32nd notes, straight or triplets. Hits are kept when the grid changes.");
    barsBox.setTooltip ("Length of this pattern in bars");
    numeratorBox.onChange = [this] { auto v = numeratorBox.getSelectedId(); if (v > 0) processor.editLoop ([v] (Loop& l) { l.numerator = v; }); updateGridSize(); };
    denominatorBox.onChange = [this] { auto v = denominatorBox.getSelectedId(); if (v > 0) processor.editLoop ([v] (Loop& l) { l.denominator = v; }); updateGridSize(); };
    gridBox.onChange = [this] { auto v = gridBox.getSelectedId() - 1; if (v >= 0) processor.editLoop ([v] (Loop& l) { l.grid = (LoopGrid) v; }); updateGridSize(); };
    barsBox.onChange = [this] { auto v = barsBox.getSelectedId(); if (v > 0) processor.editLoop ([v] (Loop& l) { l.pattern().bars = v; }); updateGridSize(); };
    for (auto* c : { &numeratorBox, &denominatorBox, &gridBox, &barsBox })
        addAndMakeVisible (c);

    templatesButton.setTooltip ("Start from a basic beat: kick, snare and closed hi-hat patterns of common styles");
    templatesButton.onClick = [this] { showTemplateMenu(); };
    addAndMakeVisible (templatesButton);

    beatsButton.setTooltip ("Your own beats: save this pattern as a MIDI file, or recall one (MIDI files in "
                            + LoopBeats::defaultDirectory().getFullPathName() + ")");
    beatsButton.onClick = [this] { showBeatsMenu(); };
    addAndMakeVisible (beatsButton);

    clearButton.setTooltip ("Remove every hit of this pattern (all banks)");
    clearButton.onClick = [this]
    {
        auto number = juce::String (processor.getLoop().current + 1);
        auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, "Clear pattern " + number,
                                                                    "Remove every hit of pattern " + number + ", in all banks?",
                                                                    "Clear", "Cancel", this);
        juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer<LoopEditor> (this)] (int r)
        {
            if (r == 1 && safe != nullptr)
            {
                safe->processor.editLoop ([] (Loop& l) { l.pattern().hits.clear(); });
                safe->refresh();
            }
        });
    };
    addAndMakeVisible (clearButton);

    auto styleCaption = [this] (juce::Label& l, const juce::String& text)
    {
        l.setText (text, juce::dontSendNotification);
        l.setFont (uiFont (12.0f));
        l.setColour (juce::Label::textColourId, Colours::textDim);
        l.setJustificationType (juce::Justification::centredRight);
        l.setBorderSize ({});
        addAndMakeVisible (l);
    };
    styleCaption (bpmLabel, "BPM");
    styleCaption (swingLabel, "Swing");
    styleCaption (timeLabel, "Time");
    styleCaption (gridLabel, "Grid");
    styleCaption (barsLabel, "Bars");
    statusLabel.setFont (uiFont (11.0f));
    statusLabel.setColour (juce::Label::textColourId, Colours::textDim);
    statusLabel.setMinimumHorizontalScale (0.6f);
    statusLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (statusLabel);

    addAndMakeVisible (*patternBar);
    addAndMakeVisible (*midiButton);

    viewport.setViewedComponent (grid.get(), false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (8);
    viewport.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::never);   // drags paint hits
    addAndMakeVisible (viewport);
    addAndMakeVisible (*headers);

    refresh();
}

LoopEditor::~LoopEditor()
{
    stopTimer();
}

void LoopEditor::visibilityChanged()
{
    if (isVisible())
    {
        refresh();
        startTimerHz (30);
    }
    else
    {
        stopTimer();
    }
}

void LoopEditor::refresh()
{
    shownBank = processor.selectedBank;
    updateControls();
    updateGridSize();
    headers->repaint();
    grid->repaint();
    patternBar->repaint();
    repaint();
}

void LoopEditor::showMessage (const juce::String& text)
{
    message = text;
    messageUntil = juce::Time::getMillisecondCounter() + 6000;
    updateControls();
}

void LoopEditor::updateControls()
{
    auto& loop = processor.getLoop();
    auto& engine = processor.getEngine();
    numeratorBox.setSelectedId (loop.numerator, juce::dontSendNotification);
    denominatorBox.setSelectedId (loop.denominator, juce::dontSendNotification);
    gridBox.setSelectedId ((int) loop.grid + 1, juce::dontSendNotification);
    auto bars = loop.pattern().bars;
    if (barsBox.indexOfItemId (bars) < 0)
        barsBox.addItem (juce::String (bars), bars);
    barsBox.setSelectedId (bars, juce::dontSendNotification);
    syncButton.setToggleState (loop.syncToHost, juce::dontSendNotification);
    if (! swingSlider.isMouseButtonDown())
        swingSlider.setValue (loop.swing, juce::dontSendNotification);
    swingUnitBox.setSelectedId ((int) loop.swingUnit + 1, juce::dontSendNotification);
    midiButton->setToggleState (loop.output != LoopOutput::Pads, juce::dontSendNotification);

    auto hostTempo = loop.syncToHost && engine.isTempoFromHost();
    bpmSlider.setEnabled (! hostTempo);
    if (! bpmSlider.isMouseButtonDown())
        bpmSlider.setValue (hostTempo ? (double) engine.getLoopTempo() : loop.bpm, juce::dontSendNotification);

    auto playing = processor.isLoopPlaying();
    playButton.setButtonText (playing ? "Stop" : "Play");
    playButton.setToggleState (playing, juce::dontSendNotification);

    auto playingPattern = engine.getPlayingPattern();
    juce::String status;
    if (message.isNotEmpty() && juce::Time::getMillisecondCounter() < messageUntil)
        status = message;
    else if (! playing)
        status = loop.syncToHost ? "Stopped. Play arms the loop; it runs with the DAW's transport." : "Stopped";
    else if (playingPattern >= 0 && playingPattern != loop.current)
        status = "Pattern " + juce::String (loop.current + 1) + " starts when " + juce::String (playingPattern + 1) + " ends";
    else if (engine.isFollowingHost() && engine.getLoopPosition() < 0.0f)
        status = "Waiting for the DAW to play";
    else if (engine.isFollowingHost())
        status = "Playing in sync with the DAW";
    else
        status = loop.syncToHost ? "Playing (no DAW transport: free-running)" : "Playing";
    if (loop.output == LoopOutput::Midi && playing)
        status << " (MIDI out only)";
    if (status != shownStatus)
    {
        shownStatus = status;
        statusLabel.setText (status, juce::dontSendNotification);
        statusLabel.setTooltip (status);
    }
}

void LoopEditor::updateGridSize()
{
    auto& loop = processor.getLoop();
    auto steps = juce::jmax (1, loop.numSteps());
    auto available = juce::jmax (1, viewport.getWidth());
    auto gapSteps = stepsPerGap (loop);
    auto gaps = (steps - 1) / gapSteps;
    auto cell = juce::jlimit (kMinCellWidth, kMaxCellWidth, (available - gaps * kBeatGap) / steps);
    grid->cellWidth = cell;
    grid->gapSteps = gapSteps;
    auto width = grid->gridWidth (steps);
    auto height = viewport.getHeight() - (width > available ? viewport.getScrollBarThickness() : 0);
    grid->setSize (width, juce::jmax (kRulerHeight + kPadsPerBank + 40, height));
    // The headers line up with the grid's rows (the scroll bar takes some height when it shows)
    auto hb = headers->getBounds();
    headers->setBounds (hb.withHeight (grid->getHeight()));
    grid->repaint();
    headers->repaint();
}

void LoopEditor::timerCallback()
{
    if (processor.selectedBank != shownBank)
        refresh();
    updateControls();

    auto& loop = processor.getLoop();
    auto& engine = processor.getEngine();
    auto playingPattern = engine.getPlayingPattern();
    auto blink = (juce::Time::getMillisecondCounter() / 300) % 2 == 0;
    if (playingPattern != shownPlayingPattern || (playingPattern >= 0 && playingPattern != loop.current && blink != patternBar->blink))
    {
        shownPlayingPattern = playingPattern;
        patternBar->playing = playingPattern;
        patternBar->blink = blink;
        patternBar->repaint();
    }

    // Playhead (only on the pattern that plays)
    auto pos = engine.getLoopPosition();
    auto step = pos >= 0.0f && playingPattern == loop.current ? juce::jmin (loop.numSteps() - 1, (int) (pos / (float) loop.stepTicks())) : -1;
    if (step != shownStep)
    {
        if (shownStep >= 0)
            grid->repaint (grid->columnBounds (shownStep));
        shownStep = step;
        grid->playStep = step;
        if (step >= 0)
        {
            grid->repaint (grid->columnBounds (step));
            // Follow the playhead when the loop is wider than the view
            auto column = grid->columnBounds (step);
            auto view = viewport.getViewArea();
            if (column.getX() < view.getX() || column.getRight() > view.getRight())
                viewport.setViewPosition (juce::jlimit (0, juce::jmax (0, grid->getWidth() - view.getWidth()), column.getX()), 0);
        }
    }
}

//==============================================================================
void LoopEditor::showTemplateMenu()
{
    auto& templates = loopTemplates();
    juce::PopupMenu menu;
    juce::String style;
    for (size_t i = 0; i < templates.size(); ++i)
    {
        if (style != templates[i].style)
        {
            style = templates[i].style;
            menu.addSectionHeader (style);
        }
        auto& t = templates[i];
        juce::String detail;
        if (t.numerator != 4 || t.denominator != 4)
            detail << juce::String (t.numerator) << "/" << juce::String (t.denominator);
        else
            detail << gridName (t.grid) << (t.bars > 1 ? ", " + juce::String (t.bars) + " bars" : juce::String());
        juce::PopupMenu::Item item (t.name);
        item.itemID = (int) i + 1;
        item.shortcutKeyDescription = detail;
        menu.addItem (std::move (item));
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&templatesButton),
                        [safe = juce::Component::SafePointer<LoopEditor> (this)] (int result)
    {
        if (safe == nullptr || result <= 0 || result > (int) loopTemplates().size())
            return;
        auto apply = [safe, index = (size_t) result - 1]
        {
            if (safe == nullptr)
                return;
            auto& p = safe->processor;
            auto& t = loopTemplates()[index];
            auto pads = findDrumPads (p.getKit(), p.getTriggerMap(), p.selectedBank);
            p.editLoop ([&] (Loop& l) { applyLoopTemplate (l, t, pads); });
            safe->refresh();

            auto describe = [] (const char* role, int pad) { return pad >= 0 ? juce::String (role) + " " + padName (pad) : juce::String(); };
            juce::StringArray parts { describe ("kick", pads.kick), describe ("snare", pads.snare), describe ("hi-hat", pads.hat) };
            parts.removeEmptyStrings();
            safe->showMessage (juce::String (t.name) + ": " + parts.joinIntoString (", "));
        };

        safe->replacePattern ("\"" + juce::String (loopTemplates()[(size_t) result - 1].name) + "\"", apply);
    });
}

void LoopEditor::replacePattern (const juce::String& what, std::function<void()> apply)
{
    auto& loop = processor.getLoop();
    if (loop.pattern().isEmpty())
    {
        apply();
        return;
    }
    auto number = juce::String (loop.current + 1);
    auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, "Replace pattern " + number,
                                                                "Replace pattern " + number + " with " + what
                                                                    + "? (Pick an empty pattern above the grid to keep this one.)",
                                                                "Replace", "Cancel", this);
    juce::AlertWindow::showAsync (options, [apply] (int r) { if (r == 1) apply(); });
}

void LoopEditor::showBeatsMenu()
{
    auto dir = LoopBeats::defaultDirectory();
    auto beats = LoopBeats::list (dir);
    auto& loop = processor.getLoop();
    constexpr int saveId = 1, showFolderId = 2, loadBase = 1000, deleteBase = 100000;

    juce::PopupMenu menu;
    menu.addItem (saveId, "Save pattern " + juce::String (loop.current + 1) + " as a beat...", ! loop.pattern().isEmpty());
    menu.addSeparator();
    menu.addSectionHeader ("My beats");
    if (beats.empty())
        menu.addItem (-1, "No saved beats yet", false);

    juce::PopupMenu deleteMenu;
    std::map<juce::String, juce::PopupMenu> groups;
    std::vector<juce::String> groupOrder;
    for (size_t i = 0; i < beats.size(); ++i)
    {
        auto& b = beats[i];
        deleteMenu.addItem (deleteBase + (int) i, b.group.isEmpty() ? b.name : b.group + "/" + b.name);
        if (b.group.isEmpty())
        {
            menu.addItem (loadBase + (int) i, b.name);
            continue;
        }
        if (groups.find (b.group) == groups.end())
            groupOrder.push_back (b.group);
        groups[b.group].addItem (loadBase + (int) i, b.name);
    }
    for (auto& g : groupOrder)
        menu.addSubMenu (g, groups[g]);

    menu.addSeparator();
    menu.addSubMenu ("Delete a beat", deleteMenu, ! beats.empty());
    menu.addItem (showFolderId, "Show the beats folder");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&beatsButton),
                        [safe = juce::Component::SafePointer<LoopEditor> (this), beats, dir] (int result)
    {
        if (safe == nullptr || result <= 0)
            return;
        if (result == saveId)
        {
            safe->saveBeatDialog();
        }
        else if (result == showFolderId)
        {
            dir.createDirectory();
            dir.revealToUser();
        }
        else if (result >= deleteBase && result - deleteBase < (int) beats.size())
        {
            auto beat = beats[(size_t) (result - deleteBase)];
            auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, "Delete beat",
                                                                        "Delete the beat \"" + beat.name + "\"?", "Delete", "Cancel",
                                                                        safe.getComponent());
            juce::AlertWindow::showAsync (options, [safe, beat, dir] (int r)
            {
                if (r == 1 && safe != nullptr)
                    safe->showMessage (LoopBeats::remove (beat.file, dir) ? "Deleted " + beat.name : "Couldn't delete " + beat.file.getFullPathName());
            });
        }
        else if (result >= loadBase && result - loadBase < (int) beats.size())
        {
            safe->loadBeat (beats[(size_t) (result - loadBase)].file);
        }
    });
}

void LoopEditor::loadBeat (const juce::File& file)
{
    Loop beat;
    juce::String error;
    if (! LoopBeats::read (file, beat, error, LoopBeats::notePads (processor.getKit(), processor.getTriggerMap())))
    {
        showMessage (error);
        return;
    }
    auto name = file.getFileNameWithoutExtension();
    replacePattern ("the beat \"" + name + "\"", [safe = juce::Component::SafePointer<LoopEditor> (this), beat, name]
    {
        if (safe == nullptr)
            return;
        safe->processor.editLoop ([&] (Loop& l) { LoopBeats::apply (l, beat); });
        safe->refresh();
        safe->showMessage ("Beat: " + name);
    });
}

void LoopEditor::saveBeatDialog()
{
    auto dir = LoopBeats::defaultDirectory();
    beatDialog = std::make_unique<juce::AlertWindow> ("Save beat",
                                                      "Saves pattern " + juce::String (processor.getLoop().current + 1)
                                                      + " as a MIDI file with its time signature, grid and swing in "
                                                      + dir.getFullPathName() + ".\nKaia recalls it on the same pads in any kit;"
                                                      " other software plays it with this kit's notes.",
                                                      juce::MessageBoxIconType::NoIcon, this);
    beatDialog->addTextEditor ("name", {}, "Name");
    beatDialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    beatDialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    // The callback also runs after the editor was closed with the dialog open
    beatDialog->enterModalState (true, juce::ModalCallbackFunction::create ([this, safeThis = juce::Component::SafePointer<LoopEditor> (this), dir] (int result)
    {
        if (safeThis == nullptr)
            return;
        auto name = beatDialog != nullptr ? beatDialog->getTextEditorContents ("name").trim() : juce::String();
        beatDialog.reset();
        if (result != 1 || name.isEmpty())
            return;

        auto save = [safe = juce::Component::SafePointer<LoopEditor> (this), name, dir]
        {
            if (safe == nullptr)
                return;
            juce::String error;
            juce::File saved;
            if (LoopBeats::save (safe->processor.getLoop(), name, dir, safe->processor.getPadOutputNotes(),
                                 safe->processor.getLoopBpm(), error, &saved))
                safe->showMessage ("Saved the beat " + saved.getFileNameWithoutExtension());
            else
                safe->showMessage (error);
        };
        if (! LoopBeats::fileFor (dir, name).existsAsFile())
        {
            save();
            return;
        }
        auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, "Replace beat",
                                                                    "A beat called \"" + name + "\" already exists. Replace it?",
                                                                    "Replace", "Cancel", this);
        juce::AlertWindow::showAsync (options, [save] (int r) { if (r == 1) save(); });
    }), false);
}

void LoopEditor::showMidiMenu()
{
    auto output = processor.getLoop().output;
    juce::PopupMenu menu;
    menu.addSectionHeader ("The loop plays");
    menu.addItem (1, "The pads", true, output == LoopOutput::Pads);
    menu.addItem (2, "The pads and MIDI out", true, output == LoopOutput::PadsAndMidi);
    menu.addItem (3, "MIDI out only", true, output == LoopOutput::Midi);
    menu.addSeparator();
    menu.addItem (10, "Save pattern " + juce::String (processor.getLoop().current + 1) + " as MIDI file...");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (midiButton.get()),
                        [safe = juce::Component::SafePointer<LoopEditor> (this)] (int result)
    {
        if (safe == nullptr || result == 0)
            return;
        if (result >= 1 && result <= 3)
        {
            safe->processor.editLoop ([result] (Loop& l) { l.output = (LoopOutput) (result - 1); });
            if (result > 1)
                safe->showMessage ("MIDI out: channel 10, the notes that play the pads");
            safe->updateControls();
        }
        else if (result == 10)
        {
            safe->saveMidiFileAs();
        }
    });
}

void LoopEditor::saveMidiFileAs()
{
    juce::String error;
    auto file = processor.writeLoopMidiFile (processor.getLoop().current, error);
    if (! file.existsAsFile())
    {
        showMessage (error);
        return;
    }
    auto start = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (file.getFileName());
    fileChooser = std::make_unique<juce::FileChooser> ("Save the pattern as a MIDI file", start, "*.mid");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe = juce::Component::SafePointer<LoopEditor> (this), file] (const juce::FileChooser& fc)
    {
        auto target = fc.getResult();
        if (safe == nullptr || target == juce::File())
            return;
        if (! target.hasFileExtension ("mid;midi"))
            target = target.withFileExtension ("mid");
        safe->showMessage (file.copyFileTo (target) ? "Saved " + target.getFileName() : "Couldn't save " + target.getFullPathName());
    });
}

//==============================================================================
void LoopEditor::resized()
{
    auto r = getLocalBounds().reduced (12);
    auto narrow = r.getWidth() < 520;      // the smallest window: the pad grid leaves about 450 px

    // Transport: Play, Sync, BPM, Swing
    auto row1 = r.removeFromTop (30);
    playButton.setBounds (row1.removeFromLeft (narrow ? 58 : 64));
    row1.removeFromLeft (narrow ? 6 : 10);
    syncButton.setBounds (row1.removeFromLeft (narrow ? 106 : 116));
    bpmLabel.setBounds (row1.removeFromLeft (30));
    row1.removeFromLeft (5);
    bpmSlider.setBounds (row1.removeFromLeft (narrow ? 56 : 66).reduced (0, 3));
    row1.removeFromLeft (narrow ? 6 : 14);
    swingLabel.setBounds (row1.removeFromLeft (38));
    row1.removeFromLeft (5);
    swingSlider.setBounds (row1.removeFromLeft (narrow ? 50 : 60).reduced (0, 3));
    row1.removeFromLeft (4);
    swingUnitBox.setBounds (row1.removeFromLeft (narrow ? 60 : 66).reduced (0, 2));

    // The pattern's settings
    r.removeFromTop (6);
    auto row2 = r.removeFromTop (26);
    auto box = narrow ? 44 : 52;
    // Narrow: "4/4" and "1/16" go without their captions (the boxes have tooltips), so Templates
    // and My beats keep room for their names
    timeLabel.setVisible (! narrow);
    gridLabel.setVisible (! narrow);
    if (! narrow)
    {
        timeLabel.setBounds (row2.removeFromLeft (30));
        row2.removeFromLeft (5);
    }
    numeratorBox.setBounds (row2.removeFromLeft (box));
    row2.removeFromLeft (12);       // the slash is painted
    denominatorBox.setBounds (row2.removeFromLeft (box));
    row2.removeFromLeft (8);
    if (! narrow)
    {
        gridLabel.setBounds (row2.removeFromLeft (28));
        row2.removeFromLeft (5);
    }
    gridBox.setBounds (row2.removeFromLeft (narrow ? 64 : 70));
    row2.removeFromLeft (8);
    barsLabel.setBounds (row2.removeFromLeft (30));
    row2.removeFromLeft (5);
    barsBox.setBounds (row2.removeFromLeft (box));
    row2.removeFromLeft (8);
    clearButton.setBounds (row2.removeFromRight (narrow ? 46 : 56));
    row2.removeFromRight (narrow ? 4 : 6);
    auto presetWidth = juce::jlimit (0, 90, (row2.getWidth() - 6) / 2);
    templatesButton.setBounds (row2.removeFromRight (presetWidth));
    row2.removeFromRight (6);
    beatsButton.setBounds (row2.removeFromRight (presetWidth));

    // Patterns, status, MIDI
    r.removeFromTop (6);
    auto row3 = r.removeFromTop (26);
    patternBar->setBounds (row3.removeFromLeft (kLoopPatterns * (narrow ? 26 : 30)));
    midiButton->setBounds (row3.removeFromRight (narrow ? 78 : 88));
    row3.removeFromRight (8);
    row3.removeFromLeft (8);
    statusLabel.setBounds (row3);

    r.removeFromTop (8);
    headers->setBounds (r.removeFromLeft (narrow ? 112 : kHeaderWidth));
    viewport.setBounds (r);
    updateGridSize();
}

void LoopEditor::paint (juce::Graphics& g)
{
    paintPanel (g, getLocalBounds().toFloat());

    g.setColour (Colours::textDim);
    g.setFont (uiFont (14.0f));
    g.drawText ("/", numeratorBox.getBounds().withX (numeratorBox.getRight()).withWidth (12), juce::Justification::centred);
}

}
