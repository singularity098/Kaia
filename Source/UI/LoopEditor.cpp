#include "LoopEditor.h"

namespace kaia
{

namespace
{
    constexpr int kRulerHeight = 20;
    constexpr int kHeaderWidth = 128;
    constexpr int kMinCellWidth = 16, kMaxCellWidth = 44;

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
}

//==============================================================================
class LoopEditor::Grid : public juce::Component
{
public:
    explicit Grid (LoopEditor& o) : owner (o) {}

    int cellWidth = 24;
    int playStep = -1;

    float rowHeight() const noexcept { return (float) (getHeight() - kRulerHeight) / (float) kPadsPerBank; }

    juce::Rectangle<int> cellBounds (int row, int step) const
    {
        auto rh = rowHeight();
        auto y0 = kRulerHeight + (int) std::round ((float) row * rh), y1 = kRulerHeight + (int) std::round ((float) (row + 1) * rh);
        return { step * cellWidth, y0, cellWidth, y1 - y0 };
    }

    juce::Rectangle<int> columnBounds (int step) const   { return { step * cellWidth, 0, cellWidth, getHeight() }; }

    bool cellAt (juce::Point<int> p, int& row, int& step) const
    {
        if (p.y < kRulerHeight || p.x < 0)
            return false;
        row = juce::jlimit (0, kPadsPerBank - 1, (int) ((float) (p.y - kRulerHeight) / rowHeight()));
        step = p.x / juce::jmax (1, cellWidth);
        return step < owner.processor.getLoop().numSteps();
    }

    void paint (juce::Graphics& g) override
    {
        auto& loop = owner.processor.getLoop();
        auto& kit = owner.processor.getKit();
        const auto steps = loop.numSteps(), stepTicks = loop.stepTicks();
        const auto barTicks = loop.ticksPerBar(), beatTicks = kLoopPpq * 4 / loop.denominator;
        auto clip = g.getClipBounds();
        auto firstStep = juce::jmax (0, clip.getX() / cellWidth), endStep = juce::jmin (steps - 1, clip.getRight() / cellWidth);

        // Ruler: bar numbers, and beats where there is room
        for (int s = firstStep; s <= endStep; ++s)
        {
            auto tick = s * stepTicks;
            auto area = juce::Rectangle<int> (s * cellWidth + 3, 0, 60, kRulerHeight);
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
            g.fillRect (columnBounds (playStep));
            setInk (g, columnBounds (playStep).toFloat());
            g.fillRect (columnBounds (playStep).withHeight (3));
        }

        auto disabledRows = owner.processor.getDisabledRows();
        for (int row = 0; row < kPadsPerBank; ++row)
        {
            auto pad = owner.rowToPad (row);
            auto loaded = pad < (int) kit.pads.size() && ! kit.pads[(size_t) pad].layers.empty();
            auto rowOff = ! kit.isKeygroupProgram && isRowDisabled (disabledRows, pad);
            auto rowAlpha = rowOff ? 0.35f : 1.0f;

            for (int s = firstStep; s <= endStep; ++s)
            {
                auto tick = s * stepTicks;
                auto r = cellBounds (row, s).toFloat().reduced (1.5f, 1.5f);
                auto shade = ((tick / beatTicks) % 2) == 0;
                bool offGrid = false;
                auto velocity = loop.cellVelocity (pad, s, &offGrid);

                if (velocity > 0)
                {
                    auto alpha = (velocity >= Loop::kAccentVelocity ? 1.0f : 0.45f + 0.4f * (float) velocity / 127.0f) * rowAlpha;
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

        // Bar lines
        g.setColour (Colours::outline.brighter (0.4f));
        for (int s = firstStep; s <= endStep + 1; ++s)
            if ((s * stepTicks) % barTicks == 0 && s > 0)
                g.fillRect (s * cellWidth - 1, kRulerHeight, 2, getHeight() - kRulerHeight);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        int row, step;
        lastRow = lastStep = -1;
        paintVelocity = -1;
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
    }

private:
    void apply (int row, int step);

    LoopEditor& owner;
    int paintVelocity = -1, lastRow = -1, lastStep = -1, auditionNote = -1;
};

//==============================================================================
class LoopEditor::RowHeaders : public juce::Component
{
public:
    explicit RowHeaders (LoopEditor& o) : owner (o) {}

    float rowHeight() const noexcept { return (float) (getHeight() - kRulerHeight) / (float) kPadsPerBank; }

    void paint (juce::Graphics& g) override
    {
        auto& kit = owner.processor.getKit();
        auto& loop = owner.processor.getLoop();
        auto disabledRows = owner.processor.getDisabledRows();
        auto rh = rowHeight();

        g.setColour (Colours::textDim);
        g.setFont (uiFont (11.0f, true));
        g.drawText ("BANK " + juce::String::charToString ((juce::juce_wchar) ('A' + owner.processor.selectedBank)),
                    juce::Rectangle<int> (6, 0, getWidth() - 8, kRulerHeight), juce::Justification::centredLeft);

        for (int row = 0; row < kPadsPerBank; ++row)
        {
            auto pad = owner.rowToPad (row);
            auto r = juce::Rectangle<float> (0.0f, (float) kRulerHeight + (float) row * rh, (float) getWidth() - 4.0f, rh).reduced (0.0f, 1.5f);
            auto loaded = pad < (int) kit.pads.size() && ! kit.pads[(size_t) pad].layers.empty();
            auto rowOff = ! kit.isKeygroupProgram && isRowDisabled (disabledRows, pad);
            auto selected = pad == owner.processor.selectedPad;

            g.setColour (selected ? Colours::panelRaised.brighter (0.08f) : Colours::panelRaised);
            g.fillRoundedRectangle (r, 3.0f);
            if (selected)
                drawInkOutline (g, r.reduced (0.5f), 3.0f);

            auto text = r.toNearestInt().reduced (6, 0);
            auto alpha = rowOff ? 0.4f : 1.0f;
            g.setFont (uiFont (12.0f, true));
            g.setColour ((loop.padHasHits (pad) ? Colours::text : Colours::textDim).withMultipliedAlpha (alpha));
            g.drawText (padName (pad), text.removeFromLeft (30), juce::Justification::centredLeft);
            g.setFont (uiFont (11.0f));
            g.setColour ((loaded ? Colours::text : Colours::textDim).withMultipliedAlpha (alpha * 0.85f));
            g.drawText (loaded ? padLabel (kit, pad) : juce::String ("empty"), text, juce::Justification::centredLeft, true);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.y < kRulerHeight)
            return;
        auto row = juce::jlimit (0, kPadsPerBank - 1, (int) ((float) (e.y - kRulerHeight) / rowHeight()));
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
                    safe->processor.editLoop ([pad] (Loop& l) { l.clearPad (pad); });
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

void LoopEditor::Grid::apply (int row, int step)
{
    lastRow = row;
    lastStep = step;
    auto pad = owner.rowToPad (row);
    auto velocity = paintVelocity;
    owner.processor.editLoop ([=] (Loop& l) { l.setCell (pad, step, velocity); });
    repaint (cellBounds (row, step));
    owner.headers->repaint();
    owner.repaint (owner.infoArea);
}

//==============================================================================
LoopEditor::LoopEditor (KaiaProcessor& p) : processor (p)
{
    grid = std::make_unique<Grid> (*this);
    headers = std::make_unique<RowHeaders> (*this);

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

    bpmSlider.setSliderStyle (juce::Slider::LinearBar);
    bpmSlider.setRange (20.0, 300.0, 0.1);
    bpmSlider.setTextBoxIsEditable (true);
    bpmSlider.textFromValueFunction = [] (double v) { return juce::String (v, std::abs (v - std::round (v)) < 0.05 ? 0 : 1); };
    bpmSlider.setVelocityBasedMode (false);
    bpmSlider.setMouseDragSensitivity (600);
    bpmSlider.setDoubleClickReturnValue (true, 120.0);
    bpmSlider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    bpmSlider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    bpmSlider.setColour (juce::Slider::textBoxTextColourId, Colours::text);
    bpmSlider.setTooltip ("Tempo in beats per minute (drag, or double-click to type)");
    bpmSlider.onValueChange = [this]
    {
        auto bpm = bpmSlider.getValue();
        if (! processor.getEngine().isTempoFromHost() || ! processor.getLoop().syncToHost)
            processor.editLoop ([bpm] (Loop& l) { l.bpm = bpm; });
    };
    addAndMakeVisible (bpmSlider);

    for (int n = 1; n <= 16; ++n)
        numeratorBox.addItem (juce::String (n), n);
    for (int d : { 2, 4, 8, 16 })
        denominatorBox.addItem (juce::String (d), d);
    for (int g = 0; g < kNumLoopGrids; ++g)
        gridBox.addItem (gridName ((LoopGrid) g), g + 1);
    for (int b : { 1, 2, 3, 4, 6, 8 })
        barsBox.addItem (juce::String (b), b);

    numeratorBox.setTooltip ("Beats per bar");
    denominatorBox.setTooltip ("Beat value");
    gridBox.setTooltip ("Step length: quarter, eighth or sixteenth notes, straight or triplets. Hits are kept when the grid changes.");
    barsBox.setTooltip ("Length of the loop in bars");
    numeratorBox.onChange = [this] { auto v = numeratorBox.getSelectedId(); if (v > 0) processor.editLoop ([v] (Loop& l) { l.numerator = v; }); updateGridSize(); };
    denominatorBox.onChange = [this] { auto v = denominatorBox.getSelectedId(); if (v > 0) processor.editLoop ([v] (Loop& l) { l.denominator = v; }); updateGridSize(); };
    gridBox.onChange = [this] { auto v = gridBox.getSelectedId() - 1; if (v >= 0) processor.editLoop ([v] (Loop& l) { l.grid = (LoopGrid) v; }); updateGridSize(); };
    barsBox.onChange = [this] { auto v = barsBox.getSelectedId(); if (v > 0) processor.editLoop ([v] (Loop& l) { l.bars = v; }); updateGridSize(); };
    for (auto* c : { &numeratorBox, &denominatorBox, &gridBox, &barsBox })
        addAndMakeVisible (c);

    clearButton.setTooltip ("Remove every hit of the loop (all banks)");
    clearButton.onClick = [this]
    {
        auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, "Clear loop",
                                                                    "Remove every hit of the loop, in all banks?", "Clear", "Cancel", this);
        juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer<LoopEditor> (this)] (int r)
        {
            if (r == 1 && safe != nullptr)
            {
                safe->processor.editLoop ([] (Loop& l) { l.hits.clear(); });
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
        addAndMakeVisible (l);
    };
    styleCaption (bpmLabel, "BPM");
    styleCaption (timeLabel, "Time");
    styleCaption (gridLabel, "Grid");
    styleCaption (barsLabel, "Bars");
    statusLabel.setFont (uiFont (12.0f));
    statusLabel.setColour (juce::Label::textColourId, Colours::textDim);
    statusLabel.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (statusLabel);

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
    repaint();
}

void LoopEditor::updateControls()
{
    auto& loop = processor.getLoop();
    auto& engine = processor.getEngine();
    numeratorBox.setSelectedId (loop.numerator, juce::dontSendNotification);
    denominatorBox.setSelectedId (loop.denominator, juce::dontSendNotification);
    gridBox.setSelectedId ((int) loop.grid + 1, juce::dontSendNotification);
    if (barsBox.indexOfItemId (loop.bars) < 0)
        barsBox.addItem (juce::String (loop.bars), loop.bars);
    barsBox.setSelectedId (loop.bars, juce::dontSendNotification);
    syncButton.setToggleState (loop.syncToHost, juce::dontSendNotification);

    auto hostTempo = loop.syncToHost && engine.isTempoFromHost();
    bpmSlider.setEnabled (! hostTempo);
    if (! bpmSlider.isMouseButtonDown())
        bpmSlider.setValue (hostTempo ? (double) engine.getLoopTempo() : loop.bpm, juce::dontSendNotification);

    auto playing = processor.isLoopPlaying();
    playButton.setButtonText (playing ? "Stop" : "Play");
    playButton.setToggleState (playing, juce::dontSendNotification);

    juce::String status;
    if (! playing)
        status = loop.syncToHost ? "Stopped. Play arms the loop; it runs with the DAW's transport." : "Stopped";
    else if (engine.isFollowingHost() && engine.getLoopPosition() < 0.0f)
        status = "Waiting for the DAW to play";
    else if (engine.isFollowingHost())
        status = "Playing in sync with the DAW";
    else
        status = loop.syncToHost ? "Playing (no DAW transport: free-running)" : "Playing";
    if (status != shownStatus)
    {
        shownStatus = status;
        statusLabel.setText (status, juce::dontSendNotification);
    }
}

void LoopEditor::updateGridSize()
{
    auto& loop = processor.getLoop();
    auto steps = juce::jmax (1, loop.numSteps());
    auto available = juce::jmax (1, viewport.getWidth());
    auto cell = juce::jlimit (kMinCellWidth, kMaxCellWidth, available / steps);
    auto width = cell * steps;
    auto height = viewport.getHeight() - (width > available ? viewport.getScrollBarThickness() : 0);
    grid->cellWidth = cell;
    grid->setSize (width, juce::jmax (kRulerHeight + kPadsPerBank, height));
    // The headers line up with the grid's rows (the scroll bar takes some height when it shows)
    auto hb = headers->getBounds();
    headers->setBounds (hb.withHeight (grid->getHeight()));
    grid->repaint();
    headers->repaint();
    repaint (infoArea);
}

void LoopEditor::timerCallback()
{
    if (processor.selectedBank != shownBank)
        refresh();
    updateControls();

    // Playhead
    auto& loop = processor.getLoop();
    auto pos = processor.getEngine().getLoopPosition();
    auto step = pos >= 0.0f ? juce::jmin (loop.numSteps() - 1, (int) (pos / (float) loop.stepTicks())) : -1;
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

void LoopEditor::resized()
{
    auto r = getLocalBounds().reduced (12);

    auto row1 = r.removeFromTop (30);
    playButton.setBounds (row1.removeFromLeft (70));
    row1.removeFromLeft (12);
    syncButton.setBounds (row1.removeFromLeft (124));
    row1.removeFromLeft (4);
    bpmLabel.setBounds (row1.removeFromLeft (34));
    row1.removeFromLeft (6);
    bpmSlider.setBounds (row1.removeFromLeft (74).reduced (0, 3));
    row1.removeFromLeft (12);
    clearButton.setBounds (row1.removeFromRight (64));
    row1.removeFromRight (8);
    statusLabel.setBounds (row1);

    r.removeFromTop (8);
    auto row2 = r.removeFromTop (26);
    timeLabel.setBounds (row2.removeFromLeft (36));
    row2.removeFromLeft (6);
    numeratorBox.setBounds (row2.removeFromLeft (54));
    row2.removeFromLeft (14);       // the slash is painted
    denominatorBox.setBounds (row2.removeFromLeft (54));
    row2.removeFromLeft (8);
    gridLabel.setBounds (row2.removeFromLeft (36));
    row2.removeFromLeft (6);
    gridBox.setBounds (row2.removeFromLeft (70));
    row2.removeFromLeft (8);
    barsLabel.setBounds (row2.removeFromLeft (36));
    row2.removeFromLeft (6);
    barsBox.setBounds (row2.removeFromLeft (54));
    row2.removeFromLeft (12);
    infoArea = row2;

    r.removeFromTop (10);
    headers->setBounds (r.removeFromLeft (kHeaderWidth));
    viewport.setBounds (r);
    updateGridSize();
}

void LoopEditor::paint (juce::Graphics& g)
{
    paintPanel (g, getLocalBounds().toFloat());

    g.setColour (Colours::textDim);
    g.setFont (uiFont (14.0f));
    g.drawText ("/", numeratorBox.getBounds().withX (numeratorBox.getRight()).withWidth (14), juce::Justification::centred);

    // Which banks have hits (the grid shows one bank)
    juce::String banks;
    auto& loop = processor.getLoop();
    auto length = loop.lengthTicks();
    std::array<bool, kNumBanks> used {};
    for (auto& h : loop.hits)
        if (h.tick < length)
            used[(size_t) (h.pad / kPadsPerBank)] = true;
    for (int b = 0; b < kNumBanks; ++b)
        if (used[(size_t) b])
            banks << (banks.isEmpty() ? "" : " ") << juce::String::charToString ((juce::juce_wchar) ('A' + b));
    g.setFont (uiFont (11.0f));
    g.drawText (banks.isEmpty() ? juce::String ("No hits yet: click the grid") : "Hits in bank " + banks,
                infoArea, juce::Justification::centredRight, true);
}

}
