#include "TapAnalysis.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace kaia
{

namespace
{
    float percentile (const std::vector<float>& v, int begin, int end, double p)
    {
        std::vector<float> c (v.begin() + begin, v.begin() + end);
        auto k = (size_t) std::clamp ((int) (p * (double) c.size()), 0, (int) c.size() - 1);
        std::nth_element (c.begin(), c.begin() + (long) k, c.end());
        return c[k];
    }
}

TapAnalysis analyseTap (const float* x, int n, double rate, double toneHz)
{
    TapAnalysis result;
    const double twoPi = 6.283185307179586;
    if (x == nullptr || n < (int) (rate * 0.3))
    {
        result.error = "Not enough audio from the microphone yet.";
        return result;
    }

    // 1. High-pass at 150 Hz: handling noise and hum out
    std::vector<float> y ((size_t) n);
    {
        const double a = std::exp (-twoPi * 150.0 / rate);
        double prevX = x[0], prevY = 0.0;
        for (int i = 0; i < n; ++i)
        {
            prevY = a * (prevY + (double) x[i] - prevX);
            prevX = x[i];
            y[(size_t) i] = (float) prevY;
        }
    }

    // 2. The tone's envelope: demodulated at toneHz, two one-pole low-passes at 500 Hz
    std::vector<float> tone ((size_t) n);
    const double cutoff = 500.0;
    const double b = 1.0 - std::exp (-twoPi * cutoff / rate);
    {
        double i1 = 0, i2 = 0, q1 = 0, q2 = 0;
        const double w = twoPi * toneHz / rate;
        for (int k = 0; k < n; ++k)
        {
            const double s = y[(size_t) k];
            i1 += b * (s * std::cos (w * k) - i1);  i2 += b * (i1 - i2);
            q1 += b * (s * std::sin (w * k) - q1);  q2 += b * (q1 - q2);
            tone[(size_t) k] = (float) (2.0 * std::sqrt (i2 * i2 + q2 * q2));
        }
    }
    // Located by its length: the tone lasts 30 ms, a tap's click a few. The strongest 15 ms average
    // marks it, its peak is looked for around there.
    const int avgLen = (int) (0.015 * rate);
    int centre = 0;
    {
        double sum = 0.0, best = -1.0;
        for (int k = 0; k < n; ++k)
        {
            sum += tone[(size_t) k];
            if (k >= avgLen)
                sum -= tone[(size_t) (k - avgLen)];
            if (k >= avgLen - 1 && sum > best)
            {
                best = sum;
                centre = k - avgLen / 2;
            }
        }
    }
    const auto peakIt = std::max_element (tone.begin() + std::max (0, centre - avgLen),
                                          tone.begin() + std::min (n, centre + avgLen));
    const int peak = (int) (peakIt - tone.begin());
    const float tonePeak = *peakIt;
    const float toneNoise = percentile (tone, 0, n, 0.5);
    if (tonePeak < 1.0e-4f || tonePeak < 8.0f * toneNoise)
    {
        result.error = "Kaia's beep didn't reach the microphone: turn the volume up.";
        return result;
    }
    // Onset = where the envelope rises through 25% of its peak, found walking back from the peak (so
    // a tap with energy near toneHz can't be taken for it). The two low-passes reach 25% of a step
    // after about 0.96 time constants: that delay is taken off below.
    int toneOnset = peak;
    while (toneOnset > 0 && tone[(size_t) toneOnset - 1] > 0.25f * tonePeak)
        --toneOnset;
    const double toneDelay = 0.96 / (twoPi * cutoff) * rate;

    // 3. The tap: the strongest click in the half second before the tone, on a peak-hold envelope
    std::vector<float> env ((size_t) n);
    {
        const float decay = (float) std::exp (-1.0 / (0.002 * rate));
        float e = 0.0f;
        for (int k = 0; k < n; ++k)
            env[(size_t) k] = e = std::max (std::abs (y[(size_t) k]), e * decay);
    }
    const int regionStart = std::max (0, toneOnset - (int) (0.5 * rate));
    const int regionEnd = toneOnset - (int) (0.003 * rate);      // the tone's first cycles stay out
    if (regionEnd - regionStart < (int) (0.05 * rate))
    {
        result.error = "The recording started too late: tap again.";
        return result;
    }
    const float floor = std::max (percentile (env, regionStart, regionEnd, 0.2), 1.0e-6f);
    const auto tapIt = std::max_element (env.begin() + regionStart, env.begin() + regionEnd);
    const int tapPeak = (int) (tapIt - env.begin());
    if (*tapIt < 6.0f * floor)
    {
        result.error = "The tap wasn't heard: tap firmly with a fingernail, close to the microphone.";
        return result;
    }
    const float threshold = std::max (3.0f * floor, 0.1f * *tapIt);
    int tapOnset = tapPeak;
    while (tapOnset > regionStart && env[(size_t) tapOnset - 1] > threshold)
        --tapOnset;

    const double ms = ((double) toneOnset - toneDelay - (double) tapOnset) * 1000.0 / rate;
    if (ms < 2.0)
    {
        result.error = "The tap and the beep couldn't be told apart: tap again.";
        return result;
    }
    result.latencyMs = ms;
    return result;
}

} // namespace kaia
