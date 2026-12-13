#include "Keys.h"

namespace kaia
{

const std::vector<Scale>& scales()
{
    static const std::vector<Scale> list {
        { "Chromatic",        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
        { "Major",            { 0, 2, 4, 5, 7, 9, 11 } },
        { "Minor",            { 0, 2, 3, 5, 7, 8, 10 } },
        { "Harmonic minor",   { 0, 2, 3, 5, 7, 8, 11 } },
        { "Melodic minor",    { 0, 2, 3, 5, 7, 9, 11 } },
        { "Dorian",           { 0, 2, 3, 5, 7, 9, 10 } },
        { "Phrygian",         { 0, 1, 3, 5, 7, 8, 10 } },
        { "Lydian",           { 0, 2, 4, 6, 7, 9, 11 } },
        { "Mixolydian",       { 0, 2, 4, 5, 7, 9, 10 } },
        { "Locrian",          { 0, 1, 3, 5, 6, 8, 10 } },
        { "Major pentatonic", { 0, 2, 4, 7, 9 } },
        { "Minor pentatonic", { 0, 3, 5, 7, 10 } },
        { "Blues",            { 0, 3, 5, 6, 7, 10 } },
    };
    return list;
}

int findScale (const juce::String& name)
{
    auto& list = scales();
    for (size_t i = 0; i < list.size(); ++i)
        if (name.equalsIgnoreCase (list[i].name))
            return (int) i;
    return -1;
}

juce::String keyName (int root)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[((root % 12) + 12) % 12];
}

int Keys::noteForSlot (int slot) const noexcept
{
    auto& list = scales();
    auto& steps = list[(size_t) juce::jlimit (0, (int) list.size() - 1, scale)].steps;
    if (slot < 0 || steps.empty())
        return -1;
    auto n = (int) steps.size();
    auto note = (juce::jlimit (kMinOctave, kMaxOctave, octave) + 2) * 12 + juce::jlimit (0, 11, root)
              + (slot / n) * 12 + steps[(size_t) (slot % n)];
    return note >= 0 && note < 128 ? note : -1;
}

int Keys::degreeOf (int note) const noexcept
{
    if (note < 0)
        return 0;
    auto& list = scales();
    auto& steps = list[(size_t) juce::jlimit (0, (int) list.size() - 1, scale)].steps;
    auto interval = ((note - root) % 12 + 12) % 12;
    for (size_t i = 0; i < steps.size(); ++i)
        if (steps[i] == interval)
            return (int) i + 1;
    return 0;
}

std::unique_ptr<juce::XmlElement> Keys::toXml() const
{
    auto xml = std::make_unique<juce::XmlElement> ("Keys");
    xml->setAttribute ("root", root);
    xml->setAttribute ("scale", scales()[(size_t) juce::jlimit (0, (int) scales().size() - 1, scale)].name);
    xml->setAttribute ("octave", octave);
    xml->setAttribute ("midiChannel", midiChannel);
    xml->setAttribute ("output", output);
    xml->setAttribute ("volumeDb", (double) volumeDb);
    xml->setAttribute ("ringOut", ringOut);
    return xml;
}

Keys Keys::fromXml (const juce::XmlElement& xml)
{
    Keys k;
    k.root = juce::jlimit (0, 11, xml.getIntAttribute ("root", 0));
    auto s = findScale (xml.getStringAttribute ("scale"));
    k.scale = s >= 0 ? s : kDefaultScale;
    k.octave = juce::jlimit (kMinOctave, kMaxOctave, xml.getIntAttribute ("octave", 3));
    k.midiChannel = juce::jlimit (0, 16, xml.getIntAttribute ("midiChannel", 0));
    k.output = juce::jlimit (0, kNumAuxOutputs, xml.getIntAttribute ("output", 0));
    k.volumeDb = juce::jlimit (-60.0f, 12.0f, (float) xml.getDoubleAttribute ("volumeDb", 0.0));
    k.ringOut = xml.getBoolAttribute ("ringOut", false);
    return k;
}

Kit instrumentFromPad (const Pad& pad, const juce::String& name)
{
    Kit kit;
    kit.name = name;
    kit.isKeygroupProgram = true;
    kit.formatName = "Kaia instrument";

    Pad zone = pad;
    zone.note = -1;
    zone.noteLow = 0;
    zone.noteHigh = 127;
    zone.keyTrack = true;
    zone.rootNote = 60;
    zone.muteGroup = 0;
    zone.muteTargets = { -1, -1, -1, -1 };
    zone.simultTargets = { -1, -1, -1, -1 };
    zone.mute = zone.solo = false;
    zone.output = 0;
    // Drum pads usually stop in 2 ms; a played note gets a short tail when its key is let go
    zone.env.releaseMs = juce::jmax (zone.env.releaseMs, 60.0f);
    kit.pads = { zone };
    return kit;
}

}
