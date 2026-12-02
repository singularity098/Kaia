#pragma once

#include "LookAndFeel.h"
#include "../PluginProcessor.h"

namespace kaia
{

// The Loop tab: a step grid for the 16 pads of the shown bank (pad 1 at the bottom, like the pads).
// Click a cell to light it (a hit), click it again to clear it; drag to paint or erase several.
// Right-click (or shift-click) toggles an accent; the velocity lane under the grid sets the
// selected pad's velocities. Eight patterns (picked while playing: they take over at the end of
// the playing one), swing, templates, the user's own saved beats, MIDI out and dragging a pattern into the DAW as MIDI.
// Tempo follows the DAW (Sync) or is set here.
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
    class PatternBar;
    class MidiButton;

    void timerCallback() override;
    void updateControls();
    void updateGridSize();
    void showTemplateMenu();
    void showBeatsMenu();
    void saveBeatDialog();
    void loadBeat (const juce::File&);
    // Runs apply() at once when the current pattern is empty, else after asking to replace it
    void replacePattern (const juce::String& what, std::function<void()> apply);
    void showMidiMenu();
    void saveMidiFileAs();
    void showMessage (const juce::String& text);    // in the status line for a few seconds
    int rowToPad (int row) const noexcept   { return processor.selectedBank * kPadsPerBank + (kPadsPerBank - 1 - row); }

    KaiaProcessor& processor;
    juce::TextButton playButton { "Play" }, clearButton { "Clear" }, templatesButton { "Templates" }, beatsButton { "My beats" };
    juce::ToggleButton syncButton { "Sync to DAW" };
    juce::Slider bpmSlider, swingSlider;
    juce::ComboBox numeratorBox, denominatorBox, gridBox, barsBox, swingUnitBox;
    juce::Label timeLabel, gridLabel, barsLabel, bpmLabel, swingLabel, statusLabel;
    std::unique_ptr<Grid> grid;
    std::unique_ptr<RowHeaders> headers;
    std::unique_ptr<PatternBar> patternBar;
    std::unique_ptr<MidiButton> midiButton;
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::unique_ptr<juce::AlertWindow> beatDialog;
    juce::Viewport viewport;
    int shownBank = -1, shownStep = -1, shownPlayingPattern = -2;
    juce::String shownStatus, message;
    juce::uint32 messageUntil = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoopEditor)
};

}
