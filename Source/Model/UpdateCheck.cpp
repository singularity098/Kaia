#include "UpdateCheck.h"

#ifndef KAIA_BUILD_NUMBER
 #define KAIA_BUILD_NUMBER 0
#endif
#ifndef KAIA_CHANNEL
 #define KAIA_CHANNEL "local"
#endif

namespace kaia::Update
{

static const char* const kReleases = "https://github.com/singularity098/kaia/releases";

int build()                 { return KAIA_BUILD_NUMBER; }
juce::String channel()      { return KAIA_CHANNEL; }

juce::String versionLine (const juce::String& version, int buildNumber, const juce::String& channelName)
{
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    auto line = "Version " + version + dot;
    if (buildNumber <= 0)
        return line + "Local build";
    line << "Build " << buildNumber;
    return channelName == "dev" ? line + dot + "Dev" : line;
}

std::optional<Published> parse (const juce::String& json)
{
    auto v = juce::JSON::parse (json.substring (0, 4096));
    auto version = v.getProperty ("version", {}).toString();
    auto number = v.getProperty ("build", {});
    if (version.isEmpty() || version.length() > 32 || ! version.containsOnly ("0123456789.")
        || ! (number.isInt() || number.isInt64()) || (int) number <= 0)
        return {};
    return Published { version, (int) number };
}

static bool higher (const juce::String& a, const juce::String& b)
{
    auto x = juce::StringArray::fromTokens (a, ".", {}), y = juce::StringArray::fromTokens (b, ".", {});
    for (int i = 0; i < 3; ++i)
        if (x[i].getIntValue() != y[i].getIntValue())
            return x[i].getIntValue() > y[i].getIntValue();
    return false;
}

// A local build has no number to compare, so only a higher version counts for it
bool isNewer (const Published& p, int ownBuild, const juce::String& ownVersion)
{
    return ownBuild > 0 ? p.build > ownBuild : higher (p.version, ownVersion);
}

bool enabled (juce::PropertiesFile& s)                  { return s.getBoolValue ("updateCheck", build() > 0); }
void setEnabled (juce::PropertiesFile& s, bool on)      { s.setValue ("updateCheck", on); s.saveIfNeeded(); }

bool devChannel (juce::PropertiesFile& s)
{
    auto picked = s.getValue ("updateChannel");
    return picked.isNotEmpty() ? picked == "dev" : channel() == "dev";
}

void setDevChannel (juce::PropertiesFile& s, bool dev)
{
    s.setValue ("updateChannel", dev ? "dev" : "release");
    s.saveIfNeeded();
}

juce::String jsonUrl (juce::PropertiesFile& s)
{
    return juce::String (kReleases) + (devChannel (s) ? "/download/dev/build.json" : "/latest/download/build.json");
}

juce::String pageUrl (juce::PropertiesFile& s)
{
    return juce::String (kReleases) + (devChannel (s) ? "/tag/dev" : "/latest");
}

static const char* checkedKey (juce::PropertiesFile& s)  { return devChannel (s) ? "updateCheckedDev" : "updateCheckedRelease"; }

void markChecked (juce::PropertiesFile& s, juce::int64 now)
{
    s.setValue (checkedKey (s), juce::String (now));
    s.saveIfNeeded();
}

bool takeTurn (juce::PropertiesFile& s, juce::int64 now)
{
    if (! enabled (s))
        return false;
    auto key = checkedKey (s);
    auto last = s.getValue (key).getLargeIntValue();
    if (last > 0 && now >= last && now - last < 24 * 60 * 60)
        return false;
    markChecked (s, now);
    return true;
}

void store (juce::PropertiesFile& s, bool dev, const Published& p)
{
    s.setValue (dev ? "updateLatestDev" : "updateLatestRelease", p.version + " " + juce::String (p.build));
    s.saveIfNeeded();
}

static std::optional<Published> latest (juce::PropertiesFile& s)
{
    auto v = s.getValue (devChannel (s) ? "updateLatestDev" : "updateLatestRelease");
    Published p { v.upToFirstOccurrenceOf (" ", false, false), v.fromFirstOccurrenceOf (" ", false, false).getIntValue() };
    if (p.version.isEmpty() || p.build <= 0)
        return {};
    return p;
}

juce::String notice (juce::PropertiesFile& s, int ownBuild, const juce::String& ownVersion)
{
    auto p = latest (s);
    if (! enabled (s) || ! p || ! isNewer (*p, ownBuild, ownVersion) || p->build == s.getIntValue ("updateDismissed"))
        return {};
    return "Kaia " + p->version + " build " + juce::String (p->build) + " is out";
}

Status status (juce::PropertiesFile& s, Asked asked, int ownBuild, const juce::String& ownVersion)
{
    if (asked == Asked::checking)
        return { juce::String::fromUTF8 ("Checking\xe2\x80\xa6") };
    if (asked == Asked::failed)
        return { "No answer, or no build there yet" };
    auto p = latest (s);
    if (p && isNewer (*p, ownBuild, ownVersion))
        return { "Build " + juce::String (p->build) + " is out", true };
    if (asked == Asked::answered && p)
        return { ownBuild > 0 ? juce::String ("You have the latest build")
                              : "The latest is build " + juce::String (p->build) };
    return { enabled (s) ? "Also once a day by itself" : "Only when you ask" };
}

void dismiss (juce::PropertiesFile& s)
{
    if (auto p = latest (s))
    {
        s.setValue ("updateDismissed", p->build);
        s.saveIfNeeded();
    }
}

}
