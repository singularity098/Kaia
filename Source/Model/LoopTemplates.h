#pragma once

#include "Loop.h"
#include "TriggerMap.h"
#include <juce_core/juce_core.h>

namespace kaia
{

// Starting points for the Loop tab: common kick / snare / closed hi-hat patterns.
// Steps are written as text, one character per grid step (spaces are ignored):
//   X accent (127)   x hit (100)   o soft (80)   g ghost note (50)   . rest
struct LoopTemplate
{
    const char* name;
    const char* style;               // menu group
    int numerator, denominator;
    LoopGrid grid;
    int bars;
    const char* kick;
    const char* snare;
    const char* hat;
};

const std::vector<LoopTemplate>& loopTemplates();

// The pads the templates write to (-1 = not found)
struct DrumRolePads
{
    int kick = -1, snare = -1, hat = -1;
};

// Finds the kick, snare and closed hi-hat of a kit: by pad or sample name first (the shown bank
// first, then the others), then by the MIDI note that plays the pad (GM 36/35, 38/40, 42), and
// last the drum-module layout (A01 kick, A02 snare, A03 closed hi-hat) in the shown bank.
DrumRolePads findDrumPads (const Kit&, const TriggerMap&, int bank);

// Replaces the current pattern with the template (time signature, grid and length too).
void applyLoopTemplate (Loop&, const LoopTemplate&, const DrumRolePads&);

// Beats the user saved ("My beats"): one pattern with its time signature, grid and swing, as XML
// files (<name>.kaiabeat) in a folder. Hits keep their pads (positions, in every bank), so a beat
// plays the same pads in any kit. The desktop keeps them in the config folder (beats/); Android
// lets the user pick the folder (setting beatsFolder), e.g. one shared with the desktop through
// Syncthing. Subfolders become menu groups. The folder is listed every time a menu opens, never cached.
namespace LoopBeats
{
    constexpr const char* kExtension = ".kaiabeat";

    struct Info
    {
        juce::File file;
        juce::String name;               // file name without the extension
        juce::String group;              // subfolder path ("Funk/Live"), empty at the top
    };

    juce::File defaultDirectory();       // <config>/beats
    // The setting's folder when it is an absolute path, else the default
    juce::File directoryFor (const juce::String& setting);

    std::vector<Info> list (const juce::File& dir);         // by group, then name (natural order)
    juce::File fileFor (const juce::File& dir, const juce::String& name);
    // Saves the current pattern of `loop`
    bool save (const Loop& loop, const juce::String& name, const juce::File& dir, juce::String& error, juce::File* savedAs = nullptr);
    // Reads a beat as a Loop whose pattern 0 holds it (with the beat's time signature, grid and swing)
    bool read (const juce::File& file, Loop& beat, juce::String& error);
    // Replaces the current pattern with the beat, and the shared time signature, grid and swing
    void apply (Loop& loop, const Loop& beat);
    bool remove (const juce::File& file, const juce::File& dir);    // only files with the extension inside dir
}

}
