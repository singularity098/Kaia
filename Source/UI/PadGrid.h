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

    // The computer keyboard plays the shown bank (owner's request, 2026-12-27; the same keys as in Chippy):
    // Z X C V = pads 1-4, A S D F = 5-8, Q W E R = 9-12, 1 2 3 4 = 13-16, laid out as the pads are. In Keys
    // mode they play the pads' notes. `keyDown` returns whether the key is one of them (repeats included).
    bool keyDown (const juce::KeyPress& key);
    void releaseLiftedKeys();              // lets go of the pads whose keys are up by now
    void releaseAllKeys();

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    class PadButton;
    class PowerButton;

    // A key held down and what it plays: a drum note, or in Keys mode a note of the instrument
    struct HeldKey
    {
        int keyCode = 0;                   // as the key arrived, to ask whether it's still down
        int note = -1;
        bool instrument = false;
    };
    static int slotForKey (const juce::KeyPress& key);
    int auditionNoteFor (int padIndex) const;
    void release (HeldKey& key);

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
    std::map<int, HeldKey> heldKeys;       // by pad position (0-15)
};

}
