#include "MicRecorder.h"
#include <android/log.h>
#include <algorithm>
#include <cmath>

namespace kaia
{

bool MicRecorder::start (int sampleRate)
{
    stop();

    // Unprocessed first (no noise suppression to swallow the tap, no gain control), then the presets
    // most devices keep light
    for (auto preset : { oboe::InputPreset::Unprocessed, oboe::InputPreset::VoiceRecognition, oboe::InputPreset::Generic })
    {
        oboe::AudioStreamBuilder builder;
        builder.setDirection (oboe::Direction::Input)
               ->setPerformanceMode (oboe::PerformanceMode::LowLatency)
               ->setSharingMode (oboe::SharingMode::Shared)
               ->setFormat (oboe::AudioFormat::Float)
               ->setChannelCount (oboe::ChannelCount::Mono)
               ->setInputPreset (preset)
               ->setDataCallback (this);
        if (sampleRate > 0)
            builder.setSampleRate (sampleRate);

        std::shared_ptr<oboe::AudioStream> s;
        if (builder.openStream (s) != oboe::Result::OK || s == nullptr)
            continue;

        rate = s->getSampleRate();
        channels = std::max (1, s->getChannelCount());
        ring.assign ((size_t) rate * 3, 0.0f);             // 3 s; the analysis reads the last 1.4
        written.store (0);
        peak.store (0.0f);
        stream = s;
        if (stream->requestStart() == oboe::Result::OK)
            return true;
        stream->close();
        stream.reset();
    }
    __android_log_print (ANDROID_LOG_WARN, "Kaia", "Could not open the microphone for the latency test");
    return false;
}

void MicRecorder::stop()
{
    if (stream != nullptr)
    {
        stream->stop();
        stream->close();
        stream.reset();
    }
}

int MicRecorder::copyLast (float* dest, int frames) const
{
    const auto total = written.load (std::memory_order_acquire);
    const auto size = (int64_t) ring.size();
    // The callback keeps writing while we copy: stay a second clear of it
    const auto n = (int) std::min<int64_t> ({ (int64_t) frames, total, size - rate });
    if (n <= 0)
        return 0;
    for (int i = 0; i < n; ++i)
        dest[i] = ring[(size_t) ((total - n + i) % size)];
    return n;
}

oboe::DataCallbackResult MicRecorder::onAudioReady (oboe::AudioStream*, void* audioData, int32_t numFrames)
{
    const auto* in = static_cast<const float*> (audioData);
    const auto size = (int64_t) ring.size();
    auto pos = written.load (std::memory_order_relaxed);
    float blockPeak = 0.0f;
    for (int i = 0; i < numFrames; ++i)
    {
        const float v = in[(size_t) i * (size_t) channels];   // first channel if the device gives more
        ring[(size_t) ((pos + i) % size)] = v;
        blockPeak = std::max (blockPeak, std::abs (v));
    }
    written.store (pos + numFrames, std::memory_order_release);
    if (blockPeak > peak.load (std::memory_order_relaxed))
        peak.store (blockPeak, std::memory_order_relaxed);
    return oboe::DataCallbackResult::Continue;
}

} // namespace kaia
