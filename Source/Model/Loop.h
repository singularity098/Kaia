#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <vector>

namespace juce { class MidiFile; }

namespace kaia
{

// The drum loop of the Loop tab: up to kLoopPatterns patterns of hits on pads at positions in ticks
// (kLoopPpq per quarter note). Hits are kept in ticks, not in steps, so changing the grid (straight
// <-> triplets) never loses anything: a cell of the grid is lit when a hit lies inside it.
constexpr int kLoopPpq = 48;            // 32nds: 6 ticks, 32nd triplets: 4 ticks
constexpr int kLoopMaxBars = 8;
constexpr int kLoopPatterns = 8;
constexpr int kLoopMidiChannel = 10;    // MIDI out and exported files: the GM drum channel

// Stored as numbers in projects: only append
enum class LoopGrid : int { Quarter = 0, Eighth, Sixteenth, QuarterTriplet, EighthTriplet, SixteenthTriplet,
                            ThirtySecond, ThirtySecondTriplet };
constexpr int kNumLoopGrids = 8;
int gridTicks (LoopGrid) noexcept;
juce::String gridName (LoopGrid);       // "1/16", "1/8T" ...
const std::array<LoopGrid, kNumLoopGrids>& gridsInMenuOrder();   // straight ones first, short to long

// What the loop plays: the pads, MIDI out (the notes that play the pads), or both
enum class LoopOutput : int { Pads = 0, PadsAndMidi, Midi };

struct LoopHit
{
    int tick = 0;
    int pad = 0;
    int velocity = 100;                 // 1..127

    bool operator== (const LoopHit&) const = default;
};

struct LoopPattern
{
    int bars = 1;                       // 1..kLoopMaxBars
    std::vector<LoopHit> hits;          // sorted by tick, then pad; at most one hit per tick and pad

    bool isEmpty() const noexcept       { return hits.empty(); }
    bool operator== (const LoopPattern&) const = default;
};

struct Loop
{
    static constexpr int kNormalVelocity = 100, kAccentVelocity = 127;
    static constexpr int kMaxSwing = 75;

    int numerator = 4, denominator = 4;  // time signature: 1..16 / 2, 4, 8, 16
    LoopGrid grid = LoopGrid::Sixteenth;
    bool syncToHost = true;              // tempo and position follow the host's transport
    double bpm = 120.0;                  // own tempo (not synced, or no host transport)
    int swing = 50;                      // 50 (straight) .. kMaxSwing: where the second note of a pair falls, in %
    LoopGrid swingUnit = LoopGrid::Sixteenth;   // swung pairs: Eighth or Sixteenth
    LoopOutput output = LoopOutput::Pads;
    std::array<LoopPattern, kLoopPatterns> patterns;
    int current = 0;                     // the pattern shown, edited and played

    LoopPattern& pattern() noexcept                   { return patterns[(size_t) current]; }
    const LoopPattern& pattern() const noexcept       { return patterns[(size_t) current]; }

    int ticksPerBar() const noexcept     { return numerator * kLoopPpq * 4 / denominator; }
    int lengthTicks() const noexcept     { return ticksPerBar() * pattern().bars; }
    int lengthTicks (int patternIndex) const noexcept { return ticksPerBar() * patterns[(size_t) patternIndex].bars; }
    int stepTicks() const noexcept       { return gridTicks (grid); }
    int numSteps() const noexcept        { return (lengthTicks() + stepTicks() - 1) / stepTicks(); }
    int stepsPerBeat() const noexcept;   // grid steps per beat of the time signature (for shading), at least 1

    // Where a hit plays once swing is applied (ticks, fractional). Pairs of swing units are warped
    // inside each bar: the first note stays, the second moves to swing% of the pair.
    double swungTick (int tick) const noexcept;

    // The current pattern's cells. The hit shown in a cell: velocity of the first hit inside the
    // step, 0 if none. offGrid: the hit isn't on the step's start (written with another grid).
    int cellVelocity (int pad, int step, bool* offGrid = nullptr) const noexcept;
    // velocity 0 clears the cell; otherwise the cell gets a single hit on its start
    void setCell (int pad, int step, int velocity);
    // changes the velocity of the hits inside the cell, if there are any
    void setCellVelocity (int pad, int step, int velocity);
    void clearPad (int pad);
    bool padHasHits (int pad) const noexcept;
    void clampSettings();                // keeps the settings in range

    std::unique_ptr<juce::XmlElement> toXml() const;
    static Loop fromXml (const juce::XmlElement&);

    bool operator== (const Loop&) const = default;
};

void sortHits (std::vector<LoopHit>&);  // by tick, then pad; drops duplicates

// A pattern as a standard MIDI file (type 0, 960 ppq, channel kLoopMidiChannel): swing applied,
// notes one grid step long, tempo and time signature, and as long as the pattern (DAWs size the
// clip from the end of the track). padNotes: the MIDI note of each pad (-1 = left out).
juce::MidiFile makeLoopMidiFile (const Loop&, int patternIndex, const std::vector<int>& padNotes, double bpm);

}
