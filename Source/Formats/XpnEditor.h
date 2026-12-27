#pragma once

#include "KitLoader.h"

namespace kaia
{

// Deletes programs from an .xpn expansion (owner's request, 2026-12-19) and renames them (2026-12-27):
// the one place where Kaia writes into the user's library, and only when the user asks (deleting: after
// a warning). The archive is rewritten next to itself with the change (all other entries are copied byte
// for byte, not recompressed), checked, then swapped in with a rename: a failure leaves the original
// untouched.
namespace XpnEditor
{
    struct Plan
    {
        juce::File archive;
        juce::StringArray programs;        // the program entries to delete
        juce::StringArray programFiles;    // ...with their preview renders and macOS "._" companions
        juce::StringArray orphanSamples;   // samples only these programs play (no remaining program uses them)
        juce::uint64 orphanBytes = 0;      // their size inside the archive (compressed)
        juce::StringArray unreadable;      // remaining programs that couldn't be read: no orphans offered
        juce::String error;                // empty: the plan can be applied

        bool canDeleteOrphans() const noexcept { return unreadable.isEmpty() && ! orphanSamples.isEmpty(); }
    };

    // Works out what deleting `programEntries` from `xpn` removes. Reads every program of the
    // archive (can take a moment on big expansions): call it off the message thread. Any thread.
    Plan makePlan (const juce::File& xpn, const juce::StringArray& programEntries);

    // Deletes the plan's programs (and its orphaned samples when `withOrphans`), removes their
    // favourites. `progress` gets 0..1. Any thread; the caller rescans the library afterwards.
    bool apply (const Plan& plan, bool withOrphans, juce::String& error,
                const std::function<void (float)>& progress = {});

    // Rewrites `xpn` without the named entries (exact names). Any thread.
    bool removeEntries (const juce::File& xpn, const juce::StringArray& entries, juce::String& error,
                        const std::function<void (float)>& progress = {});

    // Renames a program of `xpn`: its entry (same folder and extension), the name stored inside the program
    // (see ProgramName.h), its preview render, its "<name>_[ProgramData]" sample folder and its favourites.
    // `newEntry` gets the program's new path in the archive. Any thread; the caller rescans the library.
    bool renameProgram (const juce::File& xpn, const juce::String& programEntry, const juce::String& newName,
                        juce::String& newEntry, juce::String& error, const std::function<void (float)>& progress = {});

    // Why `name` can't be a program's (file) name, or empty if it can
    juce::String nameProblem (const juce::String& name);

    juce::String describeSize (juce::uint64 bytes);
}

}
