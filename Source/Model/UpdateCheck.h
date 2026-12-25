#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <optional>

// Which build this is, and the update check's rules and choices (kept in the shared settings).
// The check only notifies: nothing is ever downloaded or installed. No network here: see
// UI/UpdateNotice, which fetches build.json. Android has no network access and no check.
namespace kaia::Update
{
    int build();                        // CI's run number; 0 in a local build
    juce::String channel();             // "release", "dev" or "local"
    // "Version 1.0.0 · Build 80 · Dev", without the channel in releases, or "… · Local build"
    juce::String versionLine (const juce::String& version, int buildNumber, const juce::String& channelName);

    struct Published
    {
        juce::String version;
        int build = 0;
    };
    std::optional<Published> parse (const juce::String& json);                  // a release's build.json
    bool isNewer (const Published&, int ownBuild, const juce::String& ownVersion);

    bool enabled (juce::PropertiesFile&);            // on by default, except in local builds
    void setEnabled (juce::PropertiesFile&, bool);
    bool devChannel (juce::PropertiesFile&);         // follows the build's own until picked
    void setDevChannel (juce::PropertiesFile&, bool);
    juce::String jsonUrl (juce::PropertiesFile&);
    juce::String pageUrl (juce::PropertiesFile&);

    // True at most once a day per channel; marks it checked, so a failed try waits too
    bool takeTurn (juce::PropertiesFile&, juce::int64 nowSeconds);
    void store (juce::PropertiesFile&, bool dev, const Published&);
    juce::String notice (juce::PropertiesFile&, int ownBuild, const juce::String& ownVersion);   // "" = none

    // Check Now: how the check the user asked for is going
    enum class Asked { no, checking, answered, failed };
    void markChecked (juce::PropertiesFile&, juce::int64 nowSeconds);    // an asked check counts as the day's
    struct Status
    {
        juce::String line;      // beside Check Now
        bool newer = false;     // a later build to open (one whose notice was closed too)
    };
    Status status (juce::PropertiesFile&, Asked, int ownBuild, const juce::String& ownVersion);
    void dismiss (juce::PropertiesFile&);
}
