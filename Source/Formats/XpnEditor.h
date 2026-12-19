#pragma once

#include "KitLoader.h"

namespace kaia
{

// Deletes programs from an .xpn expansion (owner's request, 2026-12-19): the one place where Kaia
// writes into the user's library, and only after the user confirmed a warning. The archive is
// rewritten next to itself without the deleted entries (the others are copied byte for byte, not
// recompressed), checked, then swapped in with a rename: a failure leaves the original untouched.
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

    juce::String describeSize (juce::uint64 bytes);
}

}
