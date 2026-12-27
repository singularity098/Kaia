#pragma once

#include <juce_core/juce_core.h>

namespace kaia
{

// Changes the name an MPC program stores about itself, touching nothing else in the file: the text is
// replaced in place (the program is never parsed and written again, so everything Kaia doesn't know
// about stays as the MPC saved it). XPM: <ProgramName> or the JSON's "name", and references to the
// program's own "<oldStem>_[ProgramData]" folder when `renameDataFolder`. PGM: the 16-character name of
// MPC2000XL and MPC3000 programs (MPC500/1000/2500 programs hold none).
// False when there is nothing to change or the result wouldn't read back: keep the original bytes then.
bool withProgramName (const juce::MemoryBlock& program, bool isPgm, const juce::String& oldStem, const juce::String& newName,
                      bool renameDataFolder, juce::MemoryBlock& out);

}
