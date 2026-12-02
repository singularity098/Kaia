#pragma once

#include <oboe/Oboe.h>
#include <atomic>
#include <memory>
#include <vector>

namespace kaia
{

// Records the microphone into a ring buffer for the latency test (Settings): only while the test is
// open. The callback only copies into memory allocated before the stream starts.
class MicRecorder : public oboe::AudioStreamDataCallback
{
public:
    ~MicRecorder() override { stop(); }

    bool start (int sampleRate);     // main thread; false if no input stream could be opened
    void stop();
    bool isRunning() const noexcept  { return stream != nullptr; }
    int getSampleRate() const noexcept  { return rate; }

    // The last `frames` frames (mono), oldest first; returns how many were copied
    int copyLast (float* dest, int frames) const;
    // The loudest sample since the last call (for a level meter)
    float takePeak() noexcept        { return peak.exchange (0.0f); }

    oboe::DataCallbackResult onAudioReady (oboe::AudioStream*, void* audioData, int32_t numFrames) override;

private:
    std::shared_ptr<oboe::AudioStream> stream;
    std::vector<float> ring;
    std::atomic<int64_t> written { 0 };
    std::atomic<float> peak { 0.0f };
    int rate = 0, channels = 1;
};

} // namespace kaia
