#pragma once

#include "Kit.h"

namespace kaia
{

// Keys mode: the 16 pads play an instrument (a sample, a pad or a keygroup program) in a key and
// scale, on top of the drum kit, like an MPC's pad perform notes. The instrument is a second sound
// of the instance: the kit, the loop and the trigger map don't change it.
struct Scale
{
    const char* name;                 // stored in the state: never rename one
    std::vector<int> steps;           // semitones above the root, ascending, first 0
};

// Chromatic first, then Major, Minor and the rest; append new scales at the end
const std::vector<Scale>& scales();
int findScale (const juce::String& name);         // index, or -1
juce::String keyName (int root);                  // 0..11 -> "C", "C#", ...

struct Keys
{
    static constexpr int kMinOctave = -2, kMaxOctave = 8;
    static constexpr int kDefaultScale = 2;       // Minor

    int  root   = 0;                  // 0 = C .. 11 = B
    int  scale  = kDefaultScale;      // index into scales()
    int  octave = 3;                  // pad 1 plays the root in this octave (C3 = MIDI 60, as Kaia names notes)
    int  midiChannel = 0;             // MIDI input on this channel plays the instrument (chromatic); 0 = off
    int  output = 0;                  // 0 = main, 1..16 = aux
    float volumeDb = 0.0f;
    bool ringOut = false;             // notes play to their end (one-shot) instead of stopping when released

    // The MIDI note pad `slot` (0..15, pad 1 bottom-left) plays: the scale upwards from the root,
    // row by row. -1 when it falls outside 0..127.
    int noteForSlot (int slot) const noexcept;
    bool isRoot (int note) const noexcept   { return note >= 0 && (note - root) % 12 == 0; }
    // 1-based scale degree of a note of the scale (1 = root), 0 if not in the scale
    int degreeOf (int note) const noexcept;

    std::unique_ptr<juce::XmlElement> toXml() const;          // <Keys ...> without the instrument
    static Keys fromXml (const juce::XmlElement&);
    bool operator== (const Keys& o) const noexcept
    {
        return root == o.root && scale == o.scale && octave == o.octave && midiChannel == o.midiChannel
            && output == o.output && juce::exactlyEqual (volumeDb, o.volumeDb) && ringOut == o.ringOut;
    }
    bool operator!= (const Keys& o) const noexcept   { return ! (*this == o); }
};

// An instrument made from a drum pad or a sample: one zone over every key, pitch following the key,
// the pad's own sound at C3 (60) unless the sample says where its root is. The pad's chokes and
// routing are dropped.
Kit instrumentFromPad (const Pad& pad, const juce::String& name);

}
