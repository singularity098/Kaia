#include "Loop.h"
#include "Kit.h"

namespace kaia
{

int gridTicks (LoopGrid g) noexcept
{
    switch (g)
    {
        case LoopGrid::Quarter:          return kLoopPpq;
        case LoopGrid::Eighth:           return kLoopPpq / 2;
        case LoopGrid::Sixteenth:        return kLoopPpq / 4;
        case LoopGrid::QuarterTriplet:   return kLoopPpq * 2 / 3;
        case LoopGrid::EighthTriplet:    return kLoopPpq / 3;
        case LoopGrid::SixteenthTriplet: return kLoopPpq / 6;
    }
    return kLoopPpq / 4;
}

juce::String gridName (LoopGrid g)
{
    switch (g)
    {
        case LoopGrid::Quarter:          return "1/4";
        case LoopGrid::Eighth:           return "1/8";
        case LoopGrid::Sixteenth:        return "1/16";
        case LoopGrid::QuarterTriplet:   return "1/4T";
        case LoopGrid::EighthTriplet:    return "1/8T";
        case LoopGrid::SixteenthTriplet: return "1/16T";
    }
    return {};
}

int Loop::stepsPerBeat() const noexcept
{
    auto beat = kLoopPpq * 4 / denominator;
    return beat % stepTicks() == 0 ? juce::jmax (1, beat / stepTicks()) : 1;
}

int Loop::cellVelocity (int pad, int step, bool* offGrid) const noexcept
{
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

void Loop::clearPad (int pad)
{
    hits.erase (std::remove_if (hits.begin(), hits.end(), [pad] (const LoopHit& h) { return h.pad == pad; }), hits.end());
}

bool Loop::padHasHits (int pad) const noexcept
{
    auto length = lengthTicks();
    return std::any_of (hits.begin(), hits.end(), [pad, length] (const LoopHit& h) { return h.pad == pad && h.tick < length; });
}

void Loop::clampSettings()
{
    numerator = juce::jlimit (1, 16, numerator);
    if (denominator != 2 && denominator != 4 && denominator != 8 && denominator != 16)
        denominator = 4;
    bars = juce::jlimit (1, kLoopMaxBars, bars);
    grid = (LoopGrid) juce::jlimit (0, kNumLoopGrids - 1, (int) grid);
    bpm = juce::jlimit (20.0, 300.0, std::isfinite (bpm) ? bpm : 120.0);
}

std::unique_ptr<juce::XmlElement> Loop::toXml() const
{
    auto xml = std::make_unique<juce::XmlElement> ("Loop");
    xml->setAttribute ("numerator", numerator);
    xml->setAttribute ("denominator", denominator);
    xml->setAttribute ("bars", bars);
    xml->setAttribute ("grid", (int) grid);
    xml->setAttribute ("sync", syncToHost);
    xml->setAttribute ("bpm", bpm);

    // "tick:pad:velocity" separated by spaces: compact for long loops
    juce::String text;
    text.preallocateBytes ((size_t) hits.size() * 10);
    for (auto& h : hits)
        text << (text.isEmpty() ? "" : " ") << h.tick << ":" << h.pad << ":" << h.velocity;
    xml->setAttribute ("hits", text);
    return xml;
}

Loop Loop::fromXml (const juce::XmlElement& xml)
{
    Loop loop;
    loop.numerator = xml.getIntAttribute ("numerator", 4);
    loop.denominator = xml.getIntAttribute ("denominator", 4);
    loop.bars = xml.getIntAttribute ("bars", 1);
    loop.grid = (LoopGrid) xml.getIntAttribute ("grid", (int) LoopGrid::Sixteenth);
    loop.syncToHost = xml.getBoolAttribute ("sync", true);
    loop.bpm = xml.getDoubleAttribute ("bpm", 120.0);
    loop.clampSettings();

    auto maxTick = kLoopMaxBars * 16 * kLoopPpq * 4 / 2;    // the longest possible loop
    for (auto& token : juce::StringArray::fromTokens (xml.getStringAttribute ("hits"), " ", {}))
    {
        auto parts = juce::StringArray::fromTokens (token, ":", {});
        if (parts.size() != 3)
            continue;
        LoopHit h { parts[0].getIntValue(), parts[1].getIntValue(), parts[2].getIntValue() };
        if (h.tick < 0 || h.tick >= maxTick || h.pad < 0 || h.pad >= kMaxPads || h.velocity < 1 || h.velocity > 127)
            continue;
        loop.hits.push_back (h);
    }
    std::sort (loop.hits.begin(), loop.hits.end(), [] (const LoopHit& a, const LoopHit& b)
               { return a.tick != b.tick ? a.tick < b.tick : a.pad < b.pad; });
    loop.hits.erase (std::unique (loop.hits.begin(), loop.hits.end(), [] (const LoopHit& a, const LoopHit& b)
                                  { return a.tick == b.tick && a.pad == b.pad; }),
                     loop.hits.end());
    return loop;
}

}
