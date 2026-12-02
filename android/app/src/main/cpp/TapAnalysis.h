#pragma once

namespace kaia
{

// The microphone half of the latency test (Settings): finds the sound of a finger tapping the screen
// and the test tone Kaia played for that tap in a recording, and returns the time between them. Plain
// C++ without Oboe or JUCE, so it can be tried on synthetic recordings anywhere.
struct TapAnalysis
{
    double latencyMs = -1.0;        // tap -> tone; < 0 when not found (see error)
    const char* error = nullptr;
};

// x: mono recording (n frames at `rate`) that holds the tap and, after it, the tone (toneHz).
TapAnalysis analyseTap (const float* x, int n, double rate, double toneHz);

} // namespace kaia
