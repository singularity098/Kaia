#pragma once

#include "Loop.h"
#include "TriggerMap.h"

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

}
