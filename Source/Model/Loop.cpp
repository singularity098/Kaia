#include "Loop.h"
#include "Kit.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace kaia
{

int gridTicks (LoopGrid g) noexcept
{
    switch (g)
    {
        case LoopGrid::Quarter:             return kLoopPpq;
        case LoopGrid::Eighth:              return kLoopPpq / 2;
        case LoopGrid::Sixteenth:           return kLoopPpq / 4;
        case LoopGrid::QuarterTriplet:      return kLoopPpq * 2 / 3;
        case LoopGrid::EighthTriplet:       return kLoopPpq / 3;
        case LoopGrid::SixteenthTriplet:    return kLoopPpq / 6;
        case LoopGrid::ThirtySecond:        return kLoopPpq / 8;
        case LoopGrid::ThirtySecondTriplet: return kLoopPpq / 12;
    }
    return kLoopPpq / 4;
}

juce::String gridName (LoopGrid g)
{
    switch (g)
    {
        case LoopGrid::Quarter:             return "1/4";
        case LoopGrid::Eighth:              return "1/8";
        case LoopGrid::Sixteenth:           return "1/16";
        case LoopGrid::QuarterTriplet:      return "1/4T";
        case LoopGrid::EighthTriplet:       return "1/8T";
        case LoopGrid::SixteenthTriplet:    return "1/16T";
        case LoopGrid::ThirtySecond:        return "1/32";
        case LoopGrid::ThirtySecondTriplet: return "1/32T";
    }
    return {};
}

const std::array<LoopGrid, kNumLoopGrids>& gridsInMenuOrder()
{
    static const std::array<LoopGrid, kNumLoopGrids> order { LoopGrid::Quarter, LoopGrid::Eighth, LoopGrid::Sixteenth,
                                                             LoopGrid::ThirtySecond, LoopGrid::QuarterTriplet,
                                                             LoopGrid::EighthTriplet, LoopGrid::SixteenthTriplet,
                                                             LoopGrid::ThirtySecondTriplet };
    return order;
}

void sortHits (std::vector<LoopHit>& hits)
{
    std::sort (hits.begin(), hits.end(), [] (const LoopHit& a, const LoopHit& b)
               { return a.tick != b.tick ? a.tick < b.tick : a.pad < b.pad; });
    hits.erase (std::unique (hits.begin(), hits.end(), [] (const LoopHit& a, const LoopHit& b)
                             { return a.tick == b.tick && a.pad == b.pad; }),
                hits.end());
}

int Loop::stepsPerBeat() const noexcept
{
    auto beat = kLoopPpq * 4 / denominator;
    return beat % stepTicks() == 0 ? juce::jmax (1, beat / stepTicks()) : 1;
}

double Loop::swungTick (int tick) const noexcept
{
    if (swing <= 50 || tick < 0)
        return (double) tick;
    const auto unit = gridTicks (swingUnit), pair = 2 * unit, bar = ticksPerBar();
    const auto inBar = tick % bar;
    const auto base = (inBar / pair) * pair;
    if (base + pair > bar)          // a pair cut off by the bar line (odd meters): left straight
        return (double) tick;
    const auto p = (double) (inBar - base);
    const auto s = pair * swing / 100.0;
    const auto warped = p < unit ? p * s / unit : s + (p - unit) * (pair - s) / unit;
    return (double) (tick - inBar + base) + warped;
}

int Loop::cellVelocity (int pad, int step, bool* offGrid) const noexcept
{
    auto& hits = pattern().hits;
    auto start = step * stepTicks(), end = juce::jmin (start + stepTicks(), lengthTicks());
    auto it = std::lower_bound (hits.begin(), hits.end(), start, [] (const LoopHit& h, int t) { return h.tick < t; });
    for (; it != hits.end() && it->tick < end; ++it)
    {
        if (it->pad == pad)
        {
            if (offGrid != nullptr)
                *offGrid = it->tick != start;
            return it->velocity;
        }
    }
    return 0;
}

void Loop::setCell (int pad, int step, int velocity)
{
    if (pad < 0 || pad >= kMaxPads || step < 0 || step >= numSteps())
        return;
    auto& hits = pattern().hits;
    auto start = step * stepTicks(), end = juce::jmin (start + stepTicks(), lengthTicks());
    hits.erase (std::remove_if (hits.begin(), hits.end(), [&] (const LoopHit& h)
                                { return h.pad == pad && h.tick >= start && h.tick < end; }),
                hits.end());
    if (velocity <= 0)
        return;
    LoopHit hit { start, pad, juce::jlimit (1, 127, velocity) };
    auto at = std::lower_bound (hits.begin(), hits.end(), hit, [] (const LoopHit& a, const LoopHit& b)
                                { return a.tick != b.tick ? a.tick < b.tick : a.pad < b.pad; });
    hits.insert (at, hit);
}

void Loop::setCellVelocity (int pad, int step, int velocity)
{
    if (step < 0 || step >= numSteps())
        return;
    auto start = step * stepTicks(), end = juce::jmin (start + stepTicks(), lengthTicks());
    for (auto& h : pattern().hits)
        if (h.pad == pad && h.tick >= start && h.tick < end)
            h.velocity = juce::jlimit (1, 127, velocity);
}

void Loop::clearPad (int pad)
{
    auto& hits = pattern().hits;
    hits.erase (std::remove_if (hits.begin(), hits.end(), [pad] (const LoopHit& h) { return h.pad == pad; }), hits.end());
}

bool Loop::padHasHits (int pad) const noexcept
{
    auto length = lengthTicks();
    auto& hits = pattern().hits;
    return std::any_of (hits.begin(), hits.end(), [pad, length] (const LoopHit& h) { return h.pad == pad && h.tick < length; });
}

void Loop::clampSettings()
{
    numerator = juce::jlimit (1, 16, numerator);
    if (denominator != 2 && denominator != 4 && denominator != 8 && denominator != 16)
        denominator = 4;
    grid = (LoopGrid) juce::jlimit (0, kNumLoopGrids - 1, (int) grid);
    bpm = juce::jlimit (20.0, 300.0, std::isfinite (bpm) ? bpm : 120.0);
    swing = juce::jlimit (50, kMaxSwing, swing);
    if (swingUnit != LoopGrid::Eighth)
        swingUnit = LoopGrid::Sixteenth;
    output = (LoopOutput) juce::jlimit (0, 2, (int) output);
    current = juce::jlimit (0, kLoopPatterns - 1, current);
    for (auto& p : patterns)
        p.bars = juce::jlimit (1, kLoopMaxBars, p.bars);
}

namespace
{
    // "tick:pad:velocity" separated by spaces: compact for long loops
    juce::String hitsToText (const std::vector<LoopHit>& hits)
    {
        juce::String text;
        text.preallocateBytes ((size_t) hits.size() * 10);
        for (auto& h : hits)
            text << (text.isEmpty() ? "" : " ") << h.tick << ":" << h.pad << ":" << h.velocity;
        return text;
    }

    std::vector<LoopHit> hitsFromText (const juce::String& text)
    {
        std::vector<LoopHit> hits;
        auto maxTick = kLoopMaxBars * 16 * kLoopPpq * 4 / 2;    // the longest possible loop
        for (auto& token : juce::StringArray::fromTokens (text, " ", {}))
        {
            auto parts = juce::StringArray::fromTokens (token, ":", {});
            if (parts.size() != 3)
                continue;
            LoopHit h { parts[0].getIntValue(), parts[1].getIntValue(), parts[2].getIntValue() };
            if (h.tick < 0 || h.tick >= maxTick || h.pad < 0 || h.pad >= kMaxPads || h.velocity < 1 || h.velocity > 127)
                continue;
            hits.push_back (h);
        }
        sortHits (hits);
        return hits;
    }
}

std::unique_ptr<juce::XmlElement> Loop::toXml() const
{
    auto xml = std::make_unique<juce::XmlElement> ("Loop");
    xml->setAttribute ("numerator", numerator);
    xml->setAttribute ("denominator", denominator);
    xml->setAttribute ("grid", (int) grid);
    xml->setAttribute ("sync", syncToHost);
    xml->setAttribute ("bpm", bpm);
    xml->setAttribute ("swing", swing);
    xml->setAttribute ("swingUnit", (int) swingUnit);
    xml->setAttribute ("output", (int) output);
    xml->setAttribute ("current", current);

    for (int i = 0; i < kLoopPatterns; ++i)
    {
        auto& p = patterns[(size_t) i];
        if (p == LoopPattern())
            continue;
        auto* e = xml->createNewChildElement ("Pattern");
        e->setAttribute ("index", i);
        e->setAttribute ("bars", p.bars);
        e->setAttribute ("hits", hitsToText (p.hits));
    }
    return xml;
}

Loop Loop::fromXml (const juce::XmlElement& xml)
{
    Loop loop;
    loop.numerator = xml.getIntAttribute ("numerator", 4);
    loop.denominator = xml.getIntAttribute ("denominator", 4);
    loop.grid = (LoopGrid) xml.getIntAttribute ("grid", (int) LoopGrid::Sixteenth);
    loop.syncToHost = xml.getBoolAttribute ("sync", true);
    loop.bpm = xml.getDoubleAttribute ("bpm", 120.0);
    loop.swing = xml.getIntAttribute ("swing", 50);
    loop.swingUnit = (LoopGrid) xml.getIntAttribute ("swingUnit", (int) LoopGrid::Sixteenth);
    loop.output = (LoopOutput) xml.getIntAttribute ("output", 0);
    loop.current = xml.getIntAttribute ("current", 0);

    // Single-pattern loops (the first version) keep bars and hits on <Loop> itself
    if (xml.hasAttribute ("hits") || xml.hasAttribute ("bars"))
    {
        loop.patterns[0].bars = xml.getIntAttribute ("bars", 1);
        loop.patterns[0].hits = hitsFromText (xml.getStringAttribute ("hits"));
    }
    for (auto* e : xml.getChildWithTagNameIterator ("Pattern"))
    {
        auto index = e->getIntAttribute ("index", -1);
        if (index < 0 || index >= kLoopPatterns)
            continue;
        auto& p = loop.patterns[(size_t) index];
        p.bars = e->getIntAttribute ("bars", 1);
        p.hits = hitsFromText (e->getStringAttribute ("hits"));
    }
    loop.clampSettings();
    return loop;
}

juce::MidiFile makeLoopMidiFile (const Loop& loop, int patternIndex, const std::vector<int>& padNotes, double bpm)
{
    constexpr int filePpq = 960, scale = filePpq / kLoopPpq;
    patternIndex = juce::jlimit (0, kLoopPatterns - 1, patternIndex);
    auto& pattern = loop.patterns[(size_t) patternIndex];
    const auto length = loop.lengthTicks (patternIndex);
    const auto gate = juce::jmax (1, loop.stepTicks()) * scale;
    const auto end = (double) length * scale;

    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::textMetaEvent (3, "Kaia pattern " + juce::String (patternIndex + 1)), 0.0);
    seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::round (60.0e6 / juce::jlimit (20.0, 999.0, bpm))), 0.0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (loop.numerator, loop.denominator), 0.0);

    struct Note { double on, off; int note, velocity; };
    std::vector<Note> notes;
    for (auto& h : pattern.hits)
    {
        if (h.tick >= length || h.pad < 0 || h.pad >= (int) padNotes.size())
            continue;
        auto note = padNotes[(size_t) h.pad];
        if (note < 0 || note > 127)
            continue;
        auto on = std::round (loop.swungTick (h.tick) * scale);
        notes.push_back ({ on, juce::jmin (end, on + gate), note, h.velocity });
    }
    std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.on < b.on; });

    // One note at a time per key: swing moves hits closer to the next one than a step, and pads can
    // share a note. A note-off after the next note-on would cut that one off (the engine's MIDI out
    // does the same as it plays).
    std::array<int, 128> last;
    last.fill (-1);
    for (size_t i = 0; i < notes.size(); ++i)
    {
        auto& n = notes[i];
        auto& previous = last[(size_t) n.note];
        if (previous >= 0)
        {
            auto& p = notes[(size_t) previous];
            if (juce::exactlyEqual (p.on, n.on))
            {
                p.velocity = juce::jmax (p.velocity, n.velocity);
                n.velocity = 0;     // plays with the other one
                continue;
            }
            p.off = juce::jmin (p.off, n.on);
        }
        previous = (int) i;
    }
    for (auto& n : notes)
    {
        if (n.velocity <= 0)
            continue;
        seq.addEvent (juce::MidiMessage::noteOn (kLoopMidiChannel, n.note, (juce::uint8) n.velocity), n.on);
        seq.addEvent (juce::MidiMessage::noteOff (kLoopMidiChannel, n.note), n.off);
    }
    seq.addEvent (juce::MidiMessage::endOfTrack(), end);
    seq.sort();
    seq.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (filePpq);
    file.addTrack (seq);
    return file;
}

}
