#pragma once

#include "LookAndFeel.h"
#include "../PluginProcessor.h"

namespace kaia
{

class PadGrid : public juce::Component,
                private juce::Timer
{
public:
    explicit PadGrid (KaiaProcessor& processor);
    ~PadGrid() override;

    void refresh();                        // kit or selection changed
    int padIndexAt (juce::Point<int> positionInGrid) const;
    void setDropHighlight (int padIndex);

    // On/off mode: tapping a pad switches it off or on instead of playing it, and row switches
    // appear right of the pads
    void setSwitchMode (bool shouldSwitch);
    bool isInSwitchMode() const noexcept   { return switchMode; }

    std::function<void (int pad)> onPadSelected;
    std::function<void (int pad, juce::Point<int> screenPos)> onPadMenu;
    std::function<bool (const juce::var&)> isInterestedInDrag;               // library drags
    std::function<void (int pad, const juce::var&, bool asLayer)> onDrop;
    std::function<void()> onChooseInstrumentProgram;                         // Keys mode: "Load keygroup program..."

    // Keys mode (KaiaProcessor::isKeysMode): the pads play the instrument in a key and scale; the
    // bank row turns into the instrument's sound, key, scale, octave and volume
    void showSoundMenu();

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    class PadButton;
    class PowerButton;

    void timerCallback() override;
    int numBanks() const;
    void showBank (int bank);
    void layoutKeysBar (juce::Rectangle<int> row);

    KaiaProcessor& processor;
    juce::OwnedArray<juce::TextButton> bankButtons;
    juce::OwnedArray<PadButton> pads;
    std::unique_ptr<PowerButton> switchButton;     // above pad 16: enters/leaves the on/off mode
    juce::OwnedArray<PowerButton> rowToggles;      // one per row, right of the pads (on/off mode only)
    juce::TextButton keysButton { "Keys" }, soundButton, octaveDown { "-" }, octaveUp { "+" };
    juce::ComboBox rootBox, scaleBox;
    juce::Label octaveLabel;
    juce::Slider keysVolume;
    std::array<juce::uint32, 128> lastKeyHits {};
    bool switchMode = false;
    std::array<juce::uint32, kMaxPads> lastHits {};
    int dropHighlight = -1;
    int shownLearnPad = -1;
};

}
