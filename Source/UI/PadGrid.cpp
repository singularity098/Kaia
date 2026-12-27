#include "PadGrid.h"

namespace kaia
{

//==============================================================================
// A power symbol: an open ring with a stroke through the gap. Lit (in the highlight) or dim.
static void drawPowerSymbol (juce::Graphics& g, juce::Rectangle<float> area, float radius, bool lit)
{
    auto c = area.getCentre();
    juce::Path p;
    p.addCentredArc (c.x, c.y, radius, radius, 0.0f, juce::MathConstants<float>::pi * 0.22f,
                     juce::MathConstants<float>::pi * 1.78f, true);
    p.startNewSubPath (c.x, c.y - radius - 1.5f);
    p.lineTo (c.x, c.y - 0.5f);
    juce::PathStrokeType stroke (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    if (lit)
        setInk (g, area);
    else
        g.setColour (Colours::textDim.withAlpha (0.55f));
    g.strokePath (p, stroke);
}

//==============================================================================
class PadGrid::PadButton : public juce::Component,
                           public juce::DragAndDropTarget
{
public:
    PadButton (PadGrid& g, int slot) : grid (g), slotInBank (slot)
    {
        setWantsKeyboardFocus (true);     // a click takes the keyboard from a text field, so its keys play the pads
    }

    int padIndex = 0;
    float flash = 0.0f;
    int voices = 0;
    bool selected = false;
    bool dropTarget = false;

    void paint (juce::Graphics& g) override
    {
        if (grid.processor.isKeysMode())
        {
            paintKey (g);
            return;
        }
        paintPad (g);

        // Disabled pads stay visible (and editable) but greyed out
        auto disabled = grid.processor.isPadDisabled (padIndex);
        auto r = getLocalBounds().toFloat().reduced (3.0f);
        if (disabled)
        {
            g.setColour (Colours::background.withAlpha (0.68f));
            g.fillRoundedRectangle (r, 6.0f);
        }

        // On/off mode: every pad shows its switch
        if (grid.switchMode)
        {
            auto icon = juce::Rectangle<float> (20.0f, 20.0f).withCentre ({ r.getCentreX(), r.getBottom() - 16.0f });
            drawPowerSymbol (g, icon, 5.5f, ! disabled);
        }
    }

    // The note of this pad in Keys mode, -1 if none
    int keyNote() const     { return grid.processor.getKeys().noteForSlot (slotInBank); }

    void paintKey (juce::Graphics& g)
    {
        auto& keys = grid.processor.getKeys();
        auto note = keyNote();
        auto hasSound = grid.processor.hasInstrument();
        auto root = note >= 0 && keys.isRoot (note);
        auto r = getLocalBounds().toFloat().reduced (3.0f);

        g.setColour (hasSound && note >= 0 ? Colours::padLoaded : Colours::padEmpty);
        g.fillRoundedRectangle (r, 6.0f);
        fillPadTint (g, r, 6.0f, hasSound);
        if (root)
        {
            // Roots stand out, so the scale's octaves can be found at a glance
            setInk (g, r, Colours::gradient ? 0.16f : 0.14f);
            g.fillRoundedRectangle (r, 6.0f);
        }
        if (flash > 0.01f)
        {
            g.setColour (Colours::accent.withAlpha ((Colours::gradient ? 0.32f : 0.55f) * flash));
            g.fillRoundedRectangle (r, 6.0f);
        }
        if (voices > 0)
        {
            auto bar = r.withTop (r.getBottom() - 3.0f).reduced (8.0f, 0.0f);
            setInk (g, bar, 0.9f);
            g.fillRoundedRectangle (bar, 1.5f);
        }
        g.setColour (Colours::outline);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        if (note < 0)
            return;

        // Scale degree top left (not in the chromatic scale), the note in the middle
        auto inner = r.reduced (8.0f, 6.0f).toNearestInt();
        auto degree = keys.scale == 0 ? 0 : keys.degreeOf (note);
        g.setFont (uiFont (11.5f, true));
        g.setColour (Colours::textDim);
        if (degree > 0)
            g.drawText (juce::String (degree), inner.removeFromTop (14), juce::Justification::topLeft);

        auto noteText = juce::MidiMessage::getMidiNoteName (note, true, true, 3);
        g.setFont (uiFont (juce::jlimit (14.0f, 26.0f, (float) getHeight() * 0.2f), root));
        auto area = getLocalBounds().reduced (6);
        if (root && hasSound)
            drawInkText (g, noteText, area, juce::Justification::centred);
        else
        {
            g.setColour (hasSound ? Colours::text : Colours::textDim);
            g.drawText (noteText, area, juce::Justification::centred);
        }
    }

    void paintPad (juce::Graphics& g)
    {
        auto& kit = grid.processor.getKit();
        const Pad* pad = padIndex < (int) kit.pads.size() ? &kit.pads[(size_t) padIndex] : nullptr;
        bool loaded = pad != nullptr && ! pad->layers.empty();
        bool missing = false;
        if (pad != nullptr)
            for (auto& l : pad->layers)
                missing = missing || l.missing;

        auto r = getLocalBounds().toFloat().reduced (3.0f);
        auto base = loaded ? Colours::padLoaded : Colours::padEmpty;
        auto dim = Colours::textDim;
        bool sounding = voices > 0;
        g.setColour (base);
        g.fillRoundedRectangle (r, 6.0f);
        fillPadTint (g, r, 6.0f, loaded);
        if (pad != nullptr && pad->mute)
        {
            g.setColour (juce::Colours::black.withAlpha (0.3f));
            g.fillRoundedRectangle (r, 6.0f);
        }
        if (sounding && Colours::gradient)
        {
            // A faint wash of the gradient's end colour while the pad sounds
            g.setGradientFill (juce::ColourGradient (Colours::inkC.withAlpha (0.0f), r.getX(), r.getY(),
                                                     Colours::inkC.withAlpha (0.12f), r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 6.0f);
        }

        // Hit flash and sounding glow
        if (flash > 0.01f)
        {
            g.setColour (Colours::accent.withAlpha ((Colours::gradient ? 0.32f : 0.55f) * flash));
            g.fillRoundedRectangle (r, 6.0f);
        }
        if (sounding)
        {
            auto bar = r.withTop (r.getBottom() - 3.0f).reduced (8.0f, 0.0f);
            if (Colours::gradient)
            {
                // The bar glows a little
                setInk (g, bar, 0.25f);
                g.fillRoundedRectangle (bar.expanded (2.0f, 2.0f), 3.0f);
            }
            setInk (g, bar, 0.9f);
            g.fillRoundedRectangle (bar, 1.5f);
        }

        bool learning = grid.processor.getMidiLearnPad() == padIndex;
        if (learning)
        {
            auto pulse = 0.5f + 0.5f * std::sin ((float) juce::Time::getMillisecondCounter() * 0.008f);
            g.setColour (Colours::accent.withAlpha (0.15f + 0.25f * pulse));
            g.fillRoundedRectangle (r, 6.0f);
        }

        if ((selected || learning) && ! dropTarget)
        {
            drawInkOutline (g, r, 6.0f, Colours::gradient ? 1.5f : 2.0f);
        }
        else
        {
            g.setColour (dropTarget ? Colours::good : Colours::outline);
            g.drawRoundedRectangle (r, 6.0f, dropTarget ? 2.0f : 1.0f);
        }

        // The pad's name (A01): in the highlight when selected; gradient themes light every loaded pad's
        auto inner = r.reduced (8.0f, 6.0f).toNearestInt();
        g.setFont (uiFont (11.5f, true));
        auto padLabel = pad != nullptr && pad->isKeygroup() ? "KG " + juce::String (padIndex + 1) : padName (padIndex);
        auto padLabelArea = inner.removeFromTop (14);
        if (selected || (Colours::gradient && loaded))
            drawInkText (g, padLabel, padLabelArea, juce::Justification::topLeft);
        else
        {
            g.setColour (dim);
            g.drawText (padLabel, padLabelArea, juce::Justification::topLeft);
        }

        // Note / key range, top right
        if (pad != nullptr)
        {
            juce::String noteText;
            bool mapped = ! grid.processor.getTriggerMap().isDefault() && ! kit.isKeygroupProgram;
            if (learning)
                noteText = "LEARN";
            else if (pad->isKeygroup())
                noteText = juce::MidiMessage::getMidiNoteName (pad->noteLow, true, true, 3) + "-" + juce::MidiMessage::getMidiNoteName (pad->noteHigh, true, true, 3);
            else if (mapped)
            {
                // Notes from the drum module / MIDI Learn: show the MIDI note number(s)
                auto notes = grid.processor.getInputNotesForPad (padIndex);
                if (! notes.empty())
                    noteText = juce::String (notes.front()) + (notes.size() > 1 ? " +" + juce::String ((int) notes.size() - 1) : juce::String());
            }
            else if (pad->note >= 0)
                noteText = juce::MidiMessage::getMidiNoteName (pad->note, true, true, 3);
            g.setFont (uiFont (11.0f, learning));
            g.setColour (learning ? Colours::accent : mapped ? Colours::text.withAlpha (0.8f) : dim);
            g.drawText (noteText, getLocalBounds().reduced (11, 9).removeFromTop (14), juce::Justification::topRight);
        }

        if (! loaded)
            return;

        // Name in the middle
        auto name = pad->name.isNotEmpty() && ! pad->isKeygroup() ? pad->name : pad->layers.front().name.trim();
        if (name.isEmpty())
            name = pad->layers.front().sample.displayName();
        g.setFont (uiFont (juce::jlimit (11.0f, 15.0f, (float) getHeight() * 0.13f)));
        g.setColour (missing ? Colours::error : Colours::text);
        auto nameArea = inner.withTrimmedBottom (14);
        g.drawFittedText (name, nameArea, juce::Justification::centred, 3, 0.8f);

        // Footer: layer dots, choke group, mute/solo
        auto footer = inner.removeFromBottom (12);
        int n = (int) pad->layers.size();
        for (int i = 0; i < n; ++i)
        {
            auto dot = juce::Rectangle<float> ((float) footer.getX() + (float) i * 8.0f, (float) footer.getCentreY() - 2.5f, 5.0f, 5.0f);
            g.setColour (pad->layers[(size_t) i].missing ? Colours::error : dim);
            g.fillEllipse (dot);
        }

        juce::String tags;
        if (pad->muteGroup > 0) tags << "G" << pad->muteGroup << " ";
        if (pad->output > 0)    tags << "A" << pad->output << " ";
        if (pad->mute)          tags << "M ";
        if (pad->solo)          tags << "S ";
        if (pad->layerMode == LayerMode::Cycle && n > 1)  tags << "RR ";
        if (pad->layerMode == LayerMode::Random && n > 1) tags << "RND ";
        g.setFont (uiFont (10.5f, true));
        if (Colours::gradient)
            drawInkText (g, tags.trim(), footer, juce::Justification::centredRight);
        else
        {
            g.setColour (dim);
            g.drawText (tags.trim(), footer, juce::Justification::centredRight);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        // Keys mode: the pad plays its note of the scale; right-click picks the sound
        if (grid.processor.isKeysMode())
        {
            if (e.mods.isPopupMenu())
            {
                grid.showSoundMenu();
                return;
            }
            playingKey = keyNote();
            if (playingKey >= 0)
                grid.processor.playKey (playingKey, velocityAt (e.y));
            return;
        }

        // On/off mode: a tap switches the pad instead of playing it
        if (grid.switchMode && ! e.mods.isPopupMenu())
        {
            grid.processor.setPadDisabled (padIndex, ! grid.processor.isPadDisabled (padIndex));
            repaint();
            return;
        }

        if (grid.onPadSelected)
            grid.onPadSelected (padIndex);

        if (e.mods.isPopupMenu())
        {
            if (grid.onPadMenu)
                grid.onPadMenu (padIndex, e.getScreenPosition());
            return;
        }

        auditionNote = grid.auditionNoteFor (padIndex);
        if (auditionNote >= 0)
            grid.processor.getEngine().auditionNoteOn (auditionNote, velocityAt (e.y));
    }

    // Velocity from where the pad is hit: top = hardest
    int velocityAt (int y) const
    {
        auto h = 1.0f - juce::jlimit (0.0f, 1.0f, (float) y / (float) juce::jmax (1, getHeight()));
        return juce::jlimit (1, 127, (int) std::round (40.0f + h * 87.0f));
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (auditionNote >= 0)
            grid.processor.getEngine().auditionNoteOff (auditionNote);
        auditionNote = -1;
        if (playingKey >= 0)
            grid.processor.releaseKey (playingKey);
        playingKey = -1;
    }

    // Samples and pads dragged from the library. Shift adds a layer instead of replacing.
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        return grid.isInterestedInDrag && grid.isInterestedInDrag (d.description);
    }
    void itemDragEnter (const SourceDetails&) override { grid.setDropHighlight (padIndex); }
    void itemDragExit (const SourceDetails&) override  { if (grid.dropHighlight == padIndex) grid.setDropHighlight (-1); }
    void itemDropped (const SourceDetails& d) override
    {
        grid.setDropHighlight (-1);
        if (grid.onDrop)
            grid.onDrop (padIndex, d.description, juce::ModifierKeys::currentModifiers.isShiftDown());
    }

private:
    PadGrid& grid;
    int slotInBank;
    int auditionNote = -1;
    int playingKey = -1;
};

// The on/off mode button (above pad 16) and the row switches: a power symbol in a small box.
// `lit`: the symbol in the highlight; `active`: the box is outlined in the highlight (mode on).
class PadGrid::PowerButton : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    std::function<bool()> lit, active;
    std::function<void()> onClick;

    void paint (juce::Graphics& g) override
    {
        auto on = active != nullptr && active();
        auto side = (float) juce::jmin (getWidth(), getHeight()) - 2.0f;
        auto r = getLocalBounds().toFloat().withSizeKeepingCentre (side, side);
        if (on || isMouseOver())
        {
            g.setColour (on ? Colours::panelRaised.brighter (0.08f) : Colours::panelRaised);
            g.fillRoundedRectangle (r, 4.0f);
        }
        if (on)
            drawInkOutline (g, r.reduced (0.5f), 4.0f, 1.5f);
        else
        {
            g.setColour (Colours::outline.brighter (0.15f));
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
        }
        drawPowerSymbol (g, r, juce::jmin (5.0f + (side - 18.0f) * 0.2f, 7.0f), lit != nullptr && lit());
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasDraggedSinceMouseDown() && getLocalBounds().contains (e.getPosition()) && onClick)
            onClick();
    }
};

//==============================================================================
PadGrid::PadGrid (KaiaProcessor& p) : processor (p)
{
    for (int b = 0; b < kNumBanks; ++b)
    {
        auto* btn = bankButtons.add (new juce::TextButton (juce::String::charToString ((juce::juce_wchar) ('A' + b))));
        btn->setClickingTogglesState (false);
        btn->setTooltip ("Pad bank " + btn->getButtonText());
        btn->onClick = [this, b] { showBank (b); };
        addAndMakeVisible (btn);
    }

    for (int i = 0; i < kPadsPerBank; ++i)
        addAndMakeVisible (pads.add (new PadButton (*this, i)));

    switchButton = std::make_unique<PowerButton>();
    switchButton->lit = switchButton->active = [this] { return switchMode; };
    switchButton->onClick = [this] { setSwitchMode (! switchMode); };
    addAndMakeVisible (*switchButton);

    for (int r = 0; r < kPadsPerBank / 4; ++r)
    {
        auto* t = rowToggles.add (new PowerButton());
        t->lit = [this, r] { return ! processor.isRowDisabled (r); };
        t->onClick = [this, r] { processor.setRowDisabled (r, ! processor.isRowDisabled (r)); };
        addChildComponent (t);
    }

    // Keys mode
    keysButton.setClickingTogglesState (false);
    keysButton.setTooltip ("Keys mode: the pads play an instrument (a sample, a pad or a keygroup program) in a key and scale, "
                           "over the drums and the loop. Right-click a pad in Keys mode to pick the sound.");
    keysButton.onClick = [this] { processor.setKeysMode (! processor.isKeysMode()); };
    addAndMakeVisible (keysButton);

    soundButton.setTooltip ("The instrument the pads play: a pad of this kit, a sample or a keygroup program. "
                            "You can also drag a sample or pad from the Library or Files onto the pads.");
    soundButton.onClick = [this] { showSoundMenu(); };
    addChildComponent (soundButton);

    for (int k = 0; k < 12; ++k)
        rootBox.addItem (keyName (k), k + 1);
    rootBox.setTooltip ("Key: the note pad 1 plays");
    rootBox.onChange = [this]
    {
        auto keys = processor.getKeys();
        keys.root = juce::jmax (0, rootBox.getSelectedId() - 1);
        processor.setKeys (keys);
    };
    addChildComponent (rootBox);

    for (size_t i = 0; i < scales().size(); ++i)
        scaleBox.addItem (scales()[i].name, (int) i + 1);
    scaleBox.setTooltip ("Scale: the pads climb it from pad 1, row by row");
    scaleBox.onChange = [this]
    {
        auto keys = processor.getKeys();
        keys.scale = juce::jmax (0, scaleBox.getSelectedId() - 1);
        processor.setKeys (keys);
    };
    addChildComponent (scaleBox);

    auto stepOctave = [this] (int delta)
    {
        auto keys = processor.getKeys();
        keys.octave = juce::jlimit (Keys::kMinOctave, Keys::kMaxOctave, keys.octave + delta);
        processor.setKeys (keys);
    };
    octaveDown.setTooltip ("Octave down");
    octaveDown.onClick = [stepOctave] { stepOctave (-1); };
    octaveUp.setTooltip ("Octave up");
    octaveUp.onClick = [stepOctave] { stepOctave (1); };
    octaveLabel.setJustificationType (juce::Justification::centred);
    octaveLabel.setFont (uiFont (12.0f));
    octaveLabel.setColour (juce::Label::textColourId, Colours::text);
    octaveLabel.setTooltip ("Octave of pad 1");
    addChildComponent (octaveDown);
    addChildComponent (octaveUp);
    addChildComponent (octaveLabel);

    keysVolume.setSliderStyle (juce::Slider::LinearBar);
    keysVolume.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
    keysVolume.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    keysVolume.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    keysVolume.setColour (juce::Slider::textBoxTextColourId, Colours::text);
    keysVolume.setRange (-30.0, 6.0, 0.5);
    keysVolume.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String (v, 1) + " dB"; };
    keysVolume.valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("-+.0123456789").getDoubleValue(); };
    keysVolume.setMouseDragSensitivity (300);
    keysVolume.setDoubleClickReturnValue (true, 0.0);
    keysVolume.setTooltip ("Instrument volume (against the drums)");
    keysVolume.updateText();
    keysVolume.onValueChange = [this]
    {
        auto keys = processor.getKeys();
        keys.volumeDb = (float) keysVolume.getValue();
        processor.setKeys (keys);
    };
    addChildComponent (keysVolume);

    for (int i = 0; i < kMaxPads; ++i)
        lastHits[(size_t) i] = processor.getEngine().getPadHitCount (i);
    for (int n = 0; n < 128; ++n)
        lastKeyHits[(size_t) n] = processor.getEngine().getKeyHitCount (n);

    refresh();
    startTimerHz (30);
}

PadGrid::~PadGrid()
{
    stopTimer();
    releaseAllKeys();
}

//==============================================================================
int PadGrid::auditionNoteFor (int padIndex) const
{
    auto& kit = processor.getKit();
    if (padIndex < 0 || padIndex >= (int) kit.pads.size())
        return -1;
    auto& pad = kit.pads[(size_t) padIndex];
    return pad.isKeygroup() ? juce::jlimit (pad.noteLow, pad.noteHigh, 60) : pad.note;
}

int PadGrid::slotForKey (const juce::KeyPress& key)
{
    auto mods = key.getModifiers();
    if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown() || key.getKeyCode() > 127)
        return -1;
    static const juce::String keys ("ZXCVASDFQWER1234");      // pad 1 first
    return keys.indexOfChar (juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key.getKeyCode()));
}

bool PadGrid::keyDown (const juce::KeyPress& key)
{
    auto slot = slotForKey (key);
    if (slot < 0)
        return false;
    if (heldKeys.count (slot) > 0)
        return true;            // the key repeating

    constexpr int velocity = 110;
    HeldKey held;
    held.keyCode = key.getKeyCode();
    held.instrument = processor.isKeysMode();
    held.note = held.instrument ? processor.getKeys().noteForSlot (slot)
                                : auditionNoteFor (processor.selectedBank * kPadsPerBank + slot);
    if (held.note >= 0)
    {
        if (held.instrument)
            processor.playKey (held.note, velocity);
        else
            processor.getEngine().auditionNoteOn (held.note, velocity);
    }
    heldKeys[slot] = held;
    return true;
}

void PadGrid::release (HeldKey& key)
{
    if (key.note < 0)
        return;
    if (key.instrument)
        processor.releaseKey (key.note);
    else
        processor.getEngine().auditionNoteOff (key.note);
}

void PadGrid::releaseLiftedKeys()
{
    for (auto it = heldKeys.begin(); it != heldKeys.end();)
    {
        if (juce::KeyPress::isKeyCurrentlyDown (it->second.keyCode))
            ++it;
        else
        {
            release (it->second);
            it = heldKeys.erase (it);
        }
    }
}

void PadGrid::releaseAllKeys()
{
    for (auto& [slot, key] : heldKeys)
        release (key);
    heldKeys.clear();
}

int PadGrid::numBanks() const
{
    auto& kit = processor.getKit();
    if (kit.isKeygroupProgram)
        return juce::jlimit (1, kNumBanks, ((int) kit.pads.size() + kPadsPerBank - 1) / kPadsPerBank);
    return kNumBanks;
}

void PadGrid::showBank (int bank)
{
    processor.selectedBank = juce::jlimit (0, numBanks() - 1, bank);
    refresh();
}

void PadGrid::refresh()
{
    auto& kit = processor.getKit();
    auto banks = numBanks();
    processor.selectedBank = juce::jlimit (0, banks - 1, processor.selectedBank);

    auto keysMode = processor.isKeysMode();
    for (int b = 0; b < kNumBanks; ++b)
    {
        auto* btn = bankButtons[b];
        btn->setVisible (b < banks && ! keysMode);
        btn->setToggleState (b == processor.selectedBank, juce::dontSendNotification);

        bool hasSamples = false;
        for (int i = b * kPadsPerBank; i < (b + 1) * kPadsPerBank && i < (int) kit.pads.size(); ++i)
            hasSamples = hasSamples || ! kit.pads[(size_t) i].layers.empty();
        btn->setColour (juce::TextButton::textColourOffId, hasSamples ? Colours::text : Colours::textDim.withAlpha (0.6f));
    }

    for (int i = 0; i < kPadsPerBank; ++i)
    {
        auto* pad = pads[i];
        pad->padIndex = processor.selectedBank * kPadsPerBank + i;
        pad->selected = pad->padIndex == processor.selectedPad;
        pad->dropTarget = pad->padIndex == dropHighlight;
        pad->setVisible (keysMode || pad->padIndex < (int) kit.pads.size() || ! kit.isKeygroupProgram);
        pad->repaint();
    }

    // Keygroup programs have no drum pads to switch off; Keys mode plays notes
    if (kit.isKeygroupProgram || keysMode)
        switchMode = false;
    switchButton->setVisible (! kit.isKeygroupProgram && ! keysMode);
    switchButton->setTooltip (switchMode ? "Done switching pads on and off: the pads play again"
                                         : "Switch pads on or off: then tap pads (or a row's switch) to turn them off or on, in every bank. "
                                           "Pads that are off stay silent; kept when you load other programs, saved with the project.");
    switchButton->repaint();
    auto bank = processor.selectedBank * kPadsPerBank;
    for (int row = 0; row < (int) rowToggles.size(); ++row)
    {
        auto* t = rowToggles[row];
        t->setVisible (switchMode && ! keysMode);
        t->setTooltip ((processor.isRowDisabled (row) ? "Switch on pads " : "Switch off pads ")
                       + padName (bank + row * 4) + "-" + padName (bank + row * 4 + 3) + " (this row in every bank)");
        t->repaint();
    }

    // Keys mode's bar
    auto& keys = processor.getKeys();
    keysButton.setToggleState (keysMode, juce::dontSendNotification);
    for (juce::Component* c : { (juce::Component*) &soundButton, (juce::Component*) &rootBox, (juce::Component*) &scaleBox,
                                (juce::Component*) &octaveDown, (juce::Component*) &octaveUp, (juce::Component*) &octaveLabel })
        c->setVisible (keysMode);
    soundButton.setButtonText (processor.hasInstrument() ? processor.getInstrument().name : juce::String ("Choose sound..."));
    soundButton.setColour (juce::TextButton::textColourOffId, processor.hasInstrument() ? Colours::text : Colours::accent);
    rootBox.setSelectedId (keys.root + 1, juce::dontSendNotification);
    scaleBox.setSelectedId (keys.scale + 1, juce::dontSendNotification);
    octaveLabel.setText ("Oct " + juce::String (keys.octave), juce::dontSendNotification);
    octaveDown.setEnabled (keys.octave > Keys::kMinOctave);
    octaveUp.setEnabled (keys.octave < Keys::kMaxOctave);
    keysVolume.setValue (keys.volumeDb, juce::dontSendNotification);
    resized();
}

void PadGrid::showSoundMenu()
{
    auto& kit = processor.getKit();
    auto& keys = processor.getKeys();

    // Every loaded pad of the kit, by bank
    juce::PopupMenu padsMenu;
    auto padLabel = [&kit] (int i)
    {
        auto& p = kit.pads[(size_t) i];
        auto name = p.name.isNotEmpty() && ! p.isKeygroup() ? p.name : p.layers.front().name.trim();
        if (name.isEmpty())
            name = p.layers.front().sample.displayName();
        return name;
    };
    for (int b = 0; b < kNumBanks; ++b)
    {
        juce::PopupMenu bankMenu;
        for (int i = b * kPadsPerBank; i < (b + 1) * kPadsPerBank && i < (int) kit.pads.size(); ++i)
            if (kit.pads[(size_t) i].hasAnySample())
                bankMenu.addItem (1000 + i, (kit.pads[(size_t) i].isKeygroup() ? "KG " + juce::String (i + 1) : padName (i)) + "   " + padLabel (i));
        if (bankMenu.getNumItems() > 0)
            padsMenu.addSubMenu ("Bank " + juce::String::charToString ((juce::juce_wchar) ('A' + b)), bankMenu);
    }

    juce::PopupMenu m;
    m.addSectionHeader ("Instrument");
    auto selected = processor.selectedPad;
    auto selectedOk = selected >= 0 && selected < (int) kit.pads.size() && kit.pads[(size_t) selected].hasAnySample();
    m.addItem (1, "Selected pad" + (selectedOk ? " (" + padName (selected) + "  " + padLabel (selected) + ")" : juce::String()), selectedOk);
    m.addSubMenu ("A pad of this kit", padsMenu, padsMenu.getNumItems() > 0);
    m.addItem (2, "Load keygroup program...", onChooseInstrumentProgram != nullptr);
    m.addItem (-1, "Or drag a sample or pad from the Library or Files onto the pads", false);
    m.addItem (3, "Remove the instrument", processor.hasInstrument());
    m.addSeparator();
    m.addItem (4, "Let notes ring out (don't stop when released)", true, keys.ringOut);

    juce::PopupMenu channelMenu;
    channelMenu.addItem (100, "Off", true, keys.midiChannel == 0);
    for (int c = 1; c <= 16; ++c)
        channelMenu.addItem (100 + c, "Channel " + juce::String (c), true, keys.midiChannel == c);
    m.addSubMenu ("MIDI input" + (keys.midiChannel > 0 ? ": channel " + juce::String (keys.midiChannel) : juce::String (": off")), channelMenu);

    juce::PopupMenu outputMenu;
    outputMenu.addItem (200, "Main", true, keys.output == 0);
    for (int o = 1; o <= kNumAuxOutputs; ++o)
        outputMenu.addItem (200 + o, "Aux " + juce::String (o), true, keys.output == o);
    m.addSubMenu ("Output: " + (keys.output == 0 ? juce::String ("Main") : "Aux " + juce::String (keys.output)), outputMenu);

    juce::Component::SafePointer<PadGrid> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (soundButton.isVisible() ? (juce::Component*) &soundButton : this),
                     [safe] (int r)
    {
        if (safe == nullptr || r == 0)
            return;
        auto& p = safe->processor;
        auto& k = p.getKit();
        auto newKeys = p.getKeys();
        auto padTitle = [&k] (int i)
        {
            auto& pad = k.pads[(size_t) i];
            auto name = pad.name.isNotEmpty() && ! pad.isKeygroup() ? pad.name : pad.layers.front().name.trim();
            return name.isNotEmpty() ? name : pad.layers.front().sample.displayName();
        };
        if (r == 1 || r >= 1000)
        {
            // The kit may have changed while the menu was open
            auto i = r == 1 ? p.selectedPad : r - 1000;
            if (i >= 0 && i < (int) k.pads.size() && k.pads[(size_t) i].hasAnySample())
                p.setInstrumentFromPad (k.pads[(size_t) i], padTitle (i));
        }
        else if (r == 2 && safe->onChooseInstrumentProgram)
            safe->onChooseInstrumentProgram();
        else if (r == 3)
            p.clearInstrument();
        else if (r == 4)
            newKeys.ringOut = ! newKeys.ringOut;
        else if (r >= 100 && r <= 116)
            newKeys.midiChannel = r - 100;
        else if (r >= 200 && r <= 200 + kNumAuxOutputs)
            newKeys.output = r - 200;
        p.setKeys (newKeys);
    });
}

void PadGrid::setSwitchMode (bool shouldSwitch)
{
    if (switchMode == shouldSwitch)
        return;
    switchMode = shouldSwitch && ! processor.getKit().isKeygroupProgram;
    refresh();
}

void PadGrid::setDropHighlight (int padIndex)
{
    if (dropHighlight == padIndex)
        return;
    dropHighlight = padIndex;
    for (auto* p : pads)
    {
        p->dropTarget = p->padIndex == dropHighlight;
        p->repaint();
    }
}

int PadGrid::padIndexAt (juce::Point<int> pos) const
{
    for (auto* p : pads)
        if (p->isVisible() && p->getBounds().contains (pos))
            return p->padIndex;
    return -1;
}

void PadGrid::resized()
{
    auto r = getLocalBounds();
    auto bankRow = r.removeFromTop (30);

    r.removeFromTop (8);
    constexpr int toggleWidth = 24;   // the row on/off switches, right of the pads (room kept so pads don't move)
    auto side = juce::jmin (r.getWidth() - toggleWidth, r.getHeight());
    auto unit = r.withSizeKeepingCentre (side + toggleWidth, side).withY (r.getY());
    auto toggles = unit.removeFromRight (toggleWidth);
    auto grid = unit;
    auto cell = side / 4;

    // Bank buttons line up with the pads; the on/off mode button sits above pad 16
    bankRow.setLeft (grid.getX());
    bankRow.setRight (grid.getRight());
    keysButton.setBounds (bankRow.removeFromRight (50).reduced (2, 0));
    bankRow.removeFromRight (2);
    if (processor.isKeysMode())
        layoutKeysBar (bankRow);
    else
        keysVolume.setVisible (false);
    switchButton->setBounds (bankRow.removeFromRight (30).reduced (2, 0));
    bankRow.removeFromRight (4);
    auto banks = numBanks();
    auto bw = juce::jmin (44, bankRow.getWidth() / juce::jmax (1, kNumBanks));
    for (int b = 0; b < kNumBanks; ++b)
        if (b < banks)
            bankButtons[b]->setBounds (bankRow.removeFromLeft (bw).reduced (2, 0));

    for (int row = 0; row < (int) rowToggles.size(); ++row)
        rowToggles[row]->setBounds (toggles.getX() + 4, grid.getY() + (3 - row) * cell, toggleWidth - 4, cell);

    // MPC layout: pad 1 bottom-left, pad 16 top-right
    for (int i = 0; i < kPadsPerBank; ++i)
    {
        auto col = i % 4;
        auto row = 3 - i / 4;
        pads[i]->setBounds (grid.getX() + col * cell, grid.getY() + row * cell, cell, cell);
    }
}

void PadGrid::layoutKeysBar (juce::Rectangle<int> row)
{
    // Sound (takes what's left), key, scale, octave, volume (when there's room)
    auto showVolume = row.getWidth() >= 400;
    keysVolume.setVisible (showVolume && processor.isKeysMode());
    if (showVolume)
    {
        keysVolume.setBounds (row.removeFromRight (64).reduced (2, 1));
        row.removeFromRight (2);
    }
    octaveUp.setBounds (row.removeFromRight (24).reduced (1, 0));
    octaveLabel.setBounds (row.removeFromRight (42));
    octaveDown.setBounds (row.removeFromRight (24).reduced (1, 0));
    row.removeFromRight (4);
    scaleBox.setBounds (row.removeFromRight (juce::jlimit (80, 124, row.getWidth() / 3)).reduced (2, 1));
    rootBox.setBounds (row.removeFromRight (52).reduced (2, 1));
    row.removeFromRight (2);
    soundButton.setBounds (row.reduced (2, 0));
}

void PadGrid::paint (juce::Graphics&) {}

void PadGrid::timerCallback()
{
    auto& engine = processor.getEngine();

    // A key's release can go elsewhere (a text field, another window)
    releaseLiftedKeys();

    // MIDI Learn: the learning pad pulses
    auto learn = processor.getMidiLearnPad();
    if (learn != shownLearnPad || learn >= 0)
    {
        shownLearnPad = learn;
        for (auto* p : pads)
            p->repaint();
    }
    if (processor.isKeysMode())
    {
        auto& keys = processor.getKeys();
        for (int i = 0; i < kPadsPerBank; ++i)
        {
            auto* p = pads[i];
            auto note = keys.noteForSlot (i);
            auto hits = engine.getKeyHitCount (note);
            auto voices = note >= 0 ? engine.getKeyVoiceCount (note) : 0;
            bool dirty = false;
            if (note >= 0 && hits != lastKeyHits[(size_t) note])
            {
                lastKeyHits[(size_t) note] = hits;
                p->flash = 1.0f;
                dirty = true;
            }
            else if (p->flash > 0.0f)
            {
                p->flash = p->flash < 0.02f ? 0.0f : p->flash * 0.78f;
                dirty = true;
            }
            if (voices != p->voices)
            {
                p->voices = voices;
                dirty = true;
            }
            if (dirty)
                p->repaint();
        }
        for (int n = 0; n < 128; ++n)
            lastKeyHits[(size_t) n] = engine.getKeyHitCount (n);
        for (int i = 0; i < kMaxPads; ++i)
            lastHits[(size_t) i] = engine.getPadHitCount (i);
        return;
    }

    for (auto* p : pads)
    {
        auto idx = p->padIndex;
        if (idx < 0 || idx >= kMaxPads)
            continue;

        auto hits = engine.getPadHitCount (idx);
        auto voices = engine.getPadVoiceCount (idx);
        bool dirty = false;

        if (hits != lastHits[(size_t) idx])
        {
            lastHits[(size_t) idx] = hits;
            p->flash = 1.0f;
            dirty = true;
        }
        else if (p->flash > 0.0f)
        {
            p->flash = p->flash < 0.02f ? 0.0f : p->flash * 0.78f;
            dirty = true;
        }

        if (voices != p->voices)
        {
            p->voices = voices;
            dirty = true;
        }

        if (dirty)
            p->repaint();
    }

    // Keep hit counters of other banks in sync so switching banks doesn't flash old hits
    for (int i = 0; i < kMaxPads; ++i)
    {
        auto bank = i / kPadsPerBank;
        if (bank != processor.selectedBank)
            lastHits[(size_t) i] = engine.getPadHitCount (i);
    }
}

}
