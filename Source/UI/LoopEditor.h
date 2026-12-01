#pragma once

#include "LookAndFeel.h"
#include "../PluginProcessor.h"

namespace kaia
{

// The Loop tab: a step grid for the 16 pads of the shown bank (pad 1 at the bottom, like the pads).
// Click a cell to light it (a hit), click it again to clear it; drag to paint or erase several.
// Right-click (or shift-click) toggles an accent. Tempo follows the DAW (Sync) or is set here.
class LoopEditor : public juce::Component,
                   private juce::Timer
{
public:
    explicit LoopEditor (KaiaProcessor& processor);
    ~LoopEditor() override;

    void refresh();                         // kit, bank or loop changed
    std::function<void (int pad)> onPadSelected;

    void resized() override;
    void paint (juce::Graphics&) override;
    void visibilityChanged() override;

private:
    class Grid;
    class RowHeaders;

    void timerCallback() override;
    void updateControls();
    void updateGridSize();
    int rowToPad (int row) const noexcept   { return processor.selectedBank * kPadsPerBank + (kPadsPerBank - 1 - row); }

    KaiaProcessor& processor;
    juce::TextButton playButton { "Play" }, clearButton { "Clear" };
    juce::ToggleButton syncButton { "Sync to DAW" };
    juce::Slider bpmSlider;
    juce::ComboBox numeratorBox, denominatorBox, gridBox, barsBox;
    juce::Label timeLabel, gridLabel, barsLabel, bpmLabel, statusLabel;
    std::unique_ptr<Grid> grid;
    std::unique_ptr<RowHeaders> headers;
    juce::Viewport viewport;
    juce::Rectangle<int> infoArea;
    int shownBank = -1, shownStep = -1;
    juce::String shownStatus;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoopEditor)
};

}
