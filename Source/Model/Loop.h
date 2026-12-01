#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace kaia
{

// The drum loop of the Loop tab: hits on pads at positions in ticks (kLoopPpq per quarter note).
// Hits are kept in ticks, not in steps, so changing the grid (straight <-> triplets) never loses
// anything: a cell of the grid is lit when a hit lies inside it.
constexpr int kLoopPpq = 48;            // divisible by 4 (16ths: 12 ticks) and 6 (16th triplets: 8 ticks)
constexpr int kLoopMaxBars = 8;

enum class LoopGrid : int { Quarter = 0, Eighth, Sixteenth, QuarterTriplet, EighthTriplet, SixteenthTriplet };
constexpr int kNumLoopGrids = 6;
int gridTicks (LoopGrid) noexcept;
juce::String gridName (LoopGrid);       // "1/16", "1/8T" ...

struct LoopHit
{
    int tick = 0;
    int pad = 0;
    int velocity = 100;                 // 1..127

    bool operator== (const LoopHit&) const = default;
};

struct Loop
{
    static constexpr int kNormalVelocity = 100, kAccentVelocity = 127;

    int numerator = 4, denominator = 4;  // time signature: 1..16 / 2, 4, 8, 16
    int bars = 1;                        // 1..kLoopMaxBars
    LoopGrid grid = LoopGrid::Sixteenth;
    bool syncToHost = true;              // tempo and position follow the host's transport
    double bpm = 120.0;                  // own tempo (not synced, or no host transport)
    std::vector<LoopHit> hits;           // sorted by tick, then pad; at most one hit per tick and pad

    int ticksPerBar() const noexcept     { return numerator * kLoopPpq * 4 / denominator; }
    int lengthTicks() const noexcept     { return ticksPerBar() * bars; }
    int stepTicks() const noexcept       { return gridTicks (grid); }
    int numSteps() const noexcept        { return (lengthTicks() + stepTicks() - 1) / stepTicks(); }
    int stepsPerBeat() const noexcept;   // grid steps per beat of the time signature (for shading), at least 1

    // The hit shown in a cell: velocity of the first hit inside the step, 0 if none.
    // offGrid: the hit isn't on the step's start (written with another grid).
    int cellVelocity (int pad, int step, bool* offGrid = nullptr) const noexcept;
    // velocity 0 clears the cell; otherwise the cell gets a single hit on its start
    void setCell (int pad, int step, int velocity);
    void clearPad (int pad);
    bool padHasHits (int pad) const noexcept;
    void clampSettings();                // keeps the settings in range

    std::unique_ptr<juce::XmlElement> toXml() const;
    static Loop fromXml (const juce::XmlElement&);

    bool operator== (const Loop&) const = default;
};

}
