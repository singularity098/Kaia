#if ! KAIA_HOST_TEST
#include "AudioHost.h"
#include "MidiOut.h"
#include <android/log.h>
#include <sys/system_properties.h>
#include <dlfcn.h>
#include <cmath>
#include <ctime>
#include <thread>

namespace kaia
{

namespace
{
    int intProperty (const char* name)
    {
        char value[PROP_VALUE_MAX] = {};
        return __system_property_get (name, value) > 0 ? atoi (value) : 0;
    }

    // AAudio's MMAP policy for this process: 0 = unspecified (the phone's own), 2 = auto. A test
    // function of libaaudio (not in the NDK headers), so looked up at run time.
    void setMMapPolicy (int policy)
    {
        using Fn = int32_t (*) (int32_t);
        static Fn fn = []
        {
            auto* lib = dlopen ("libaaudio.so", RTLD_NOW);
            return lib != nullptr ? (Fn) dlsym (lib, "AAudio_setMMapPolicy") : nullptr;
        }();
        if (fn != nullptr)
        {
            auto r = fn (policy);
            if (r != 0)
                __android_log_print (ANDROID_LOG_WARN, "Kaia", "AAudio_setMMapPolicy (%d) failed: %d", policy, (int) r);
        }
    }
}

AudioHost::AudioHost (KaiaProcessor& p, MidiOut& out) : processor (p), midiOut (out)
{
    numChannels = juce::jmax (2, processor.getTotalNumOutputChannels());
    buffer.setSize (numChannels, kMaxBlock);
    midi.ensureSize (8192);
}

AudioHost::~AudioHost()
{
    stop();
}

bool AudioHost::start()
{
    std::lock_guard<std::mutex> sl (streamLock);
    if (stream != nullptr)
        return true;
    return openStream();
}

bool AudioHost::openStream()
{
    setMMapPolicy (askForMMap ? 2 : 0);

    oboe::AudioStreamBuilder builder;
    builder.setDirection (oboe::Direction::Output)
           ->setPerformanceMode (oboe::PerformanceMode::LowLatency)
           ->setSharingMode (oboe::SharingMode::Exclusive)
           ->setFormat (oboe::AudioFormat::Float)
           ->setChannelCount (oboe::ChannelCount::Stereo)
           ->setUsage (oboe::Usage::Game)                // the lowest-latency path on most devices
           ->setContentType (oboe::ContentType::Music)
           ->setDataCallback (this)
           ->setErrorCallback (this);

    std::shared_ptr<oboe::AudioStream> s;
    auto result = builder.openStream (s);
    if (result != oboe::Result::OK)
    {
        // Some devices refuse exclusive mode: try shared
        builder.setSharingMode (oboe::SharingMode::Shared);
        result = builder.openStream (s);
    }
    if (result != oboe::Result::OK || s == nullptr)
    {
        __android_log_print (ANDROID_LOG_ERROR, "Kaia", "Could not open the audio stream: %s", oboe::convertToText (result));
        return false;
    }

    s->setBufferSizeInFrames (s->getFramesPerBurst() * bufferBursts);

    // Lets Android raise the CPU clock for the callback thread from the callbacks' own timing (ADPF,
    // Android 12+; a no-op where the phone doesn't have it), so short buffers drop out less
    s->setPerformanceHintEnabled (true);

    const auto rate = (double) s->getSampleRate();
    processor.setRateAndBufferSizeDetails (rate, kMaxBlock);
    processor.prepareToPlay (rate, kMaxBlock);

    renderedFrames.store (0);
    toneServed = toneRequests.load();                  // no beep left over from an earlier stream
    toneLeft = 0;
    toneLength = (int) (rate * 0.03);
    toneStep = 6.283185307179586 * kTestToneHz / rate;

    stream = s;
    if (stream->requestStart() != oboe::Result::OK)
    {
        stream->close();
        stream.reset();
        return false;
    }
    return true;
}

void AudioHost::stop()
{
    std::lock_guard<std::mutex> sl (streamLock);
    if (stream != nullptr)
    {
        stream->stop();
        stream->close();
        stream.reset();
    }
}

void AudioHost::onErrorAfterClose (oboe::AudioStream*, oboe::Result error)
{
    // Headphones plugged in or out, a USB interface removed...: reopen on the new default device
    if (error != oboe::Result::ErrorDisconnected)
        return;
    std::thread ([this]
    {
        std::lock_guard<std::mutex> sl (streamLock);
        if (stream == nullptr)
            return;           // stopped meanwhile
        stream.reset();
        openStream();
    }).detach();
}

AudioHost::Info AudioHost::getInfo()
{
    std::lock_guard<std::mutex> sl (streamLock);
    Info info;
    if (stream == nullptr)
        return info;
    info.sampleRate = stream->getSampleRate();
    info.framesPerBurst = stream->getFramesPerBurst();
    info.bufferFrames = stream->getBufferSizeInFrames();
    if (auto x = stream->getXRunCount())
        info.xruns = x.value();
    if (auto l = stream->calculateLatencyMillis())
        info.latencyMs = l.value();
    info.lowLatency = stream->getPerformanceMode() == oboe::PerformanceMode::LowLatency;
    info.aaudio = stream->getAudioApi() == oboe::AudioApi::AAudio;
    info.exclusive = stream->getSharingMode() == oboe::SharingMode::Exclusive;
    info.mmap = info.aaudio ? (oboe::OboeExtensions::isMMapUsed (stream.get()) ? 1 : 0) : -1;
    info.mmapPolicy = intProperty ("aaudio.mmap_policy");
    info.mmapExclusivePolicy = intProperty ("aaudio.mmap_exclusive_policy");
    info.askForMMap = askForMMap;
    return info;
}

//==============================================================================
void AudioHost::pushMidi (const juce::uint8* data, int numBytes)
{
    std::lock_guard<std::mutex> sl (midiWriteLock);

    // Splits a byte stream into channel messages (running status allowed); system messages are skipped
    for (int i = 0; i < numBytes;)
    {
        auto b = data[i];
        if (b >= 0xf8) { ++i; continue; }                      // realtime (clock, active sensing)
        if (b >= 0xf0)                                         // sysex and other system messages
        {
            runningStatus = 0;
            ++i;
            while (i < numBytes && data[i] < 0x80)
                ++i;
            continue;
        }

        juce::uint8 status;
        if (b & 0x80) { status = b; ++i; runningStatus = status; }
        else if (runningStatus != 0) status = runningStatus;
        else { ++i; continue; }

        const auto type = status & 0xf0;
        const int dataBytes = (type == 0xc0 || type == 0xd0) ? 1 : 2;
        if (i + dataBytes > numBytes)
            break;

        MidiEvent e {};
        e.bytes[0] = status;
        for (int d = 0; d < dataBytes; ++d)
            e.bytes[1 + d] = data[i + d] & 0x7f;
        e.size = (juce::uint8) (1 + dataBytes);
        i += dataBytes;

        auto scope = midiFifo.write (1);
        if (scope.blockSize1 + scope.blockSize2 == 0)
            break;                                              // full: drop
        midiEvents[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = e;
    }
}

void AudioHost::drainMidi()
{
    midi.clear();
    auto ready = midiFifo.getNumReady();
    if (ready <= 0)
        return;
    auto scope = midiFifo.read (ready);
    auto add = [this] (int start, int size)
    {
        for (int k = 0; k < size; ++k)
        {
            auto& e = midiEvents[(size_t) (start + k)];
            midi.addEvent (e.bytes, e.size, 0);                // zero latency: everything at the block start
        }
    };
    add (scope.startIndex1, scope.blockSize1);
    add (scope.startIndex2, scope.blockSize2);
}

bool AudioHost::testToneTime (uint32_t seq, int64_t& presentNs)
{
    if (toneStartedSeq.load (std::memory_order_acquire) != seq)
        return false;
    const auto frame = toneStartFrame.load (std::memory_order_relaxed);
    if (toneStartedSeq.load (std::memory_order_acquire) != seq)
        return false;

    std::lock_guard<std::mutex> sl (streamLock);
    if (stream == nullptr)
        return false;
    auto ts = stream->getTimestamp (CLOCK_MONOTONIC);
    if (! ts)
        return false;

    // Our frame count -> the stream's (AAudio may skip its counter ahead at the start). Read when no
    // callback ended in between.
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const auto before = renderedFrames.load (std::memory_order_acquire);
        const auto streamFrames = stream->getFramesWritten();
        if (renderedFrames.load (std::memory_order_acquire) != before)
            continue;
        const auto position = frame + (streamFrames - before);
        presentNs = ts.value().timestamp
                  + (int64_t) ((double) (position - ts.value().position) * 1.0e9 / stream->getSampleRate());
        return true;
    }
    return false;
}

oboe::DataCallbackResult AudioHost::onAudioReady (oboe::AudioStream* s, void* audioData, int32_t numFrames)
{
    auto* out = static_cast<float*> (audioData);
    const int outChannels = s->getChannelCount();
    drainMidi();

    // A requested test beep starts with this callback, like the pad hits drained just now
    const auto frameAtStart = renderedFrames.load (std::memory_order_relaxed);
    const auto toneRequest = toneRequests.load (std::memory_order_acquire);
    if (toneRequest != toneServed)
    {
        toneServed = toneRequest;
        toneLeft = toneLength;
        tonePhase = 0.0;
        toneStartFrame.store (frameAtStart, std::memory_order_relaxed);
        toneStartedSeq.store (toneRequest, std::memory_order_release);
    }

    for (int done = 0; done < numFrames;)
    {
        const int n = juce::jmin (kMaxBlock, numFrames - done);
        juce::AudioBuffer<float> block (buffer.getArrayOfWritePointers(), numChannels, n);
        if (done > 0)
            midi.clear();
        processor.processBlock (block, midi);
        midiOut.push (midi);                                   // the Loop tab's MIDI out

        auto* l = block.getReadPointer (0);
        auto* r = block.getReadPointer (1);
        auto* dst = out + (size_t) done * (size_t) outChannels;
        if (outChannels == 2)
        {
            for (int i = 0; i < n; ++i)
            {
                dst[2 * i] = l[i];
                dst[2 * i + 1] = r[i];
            }
        }
        else
        {
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < outChannels; ++c)
                    dst[i * outChannels + c] = c == 0 ? l[i] : (c == 1 ? r[i] : 0.0f);
        }
        done += n;
    }

    // The beep: full level at once (a sharp onset for the microphone), a 3 ms fade at the end
    if (toneLeft > 0)
    {
        const int n = juce::jmin ((int) numFrames, toneLeft);
        const int fade = juce::jmax (1, toneLength / 10);
        for (int i = 0; i < n; ++i)
        {
            const int left = toneLeft - i;
            const float v = 0.5f * (float) std::sin (tonePhase) * (left < fade ? (float) left / (float) fade : 1.0f);
            tonePhase += toneStep;
            for (int c = 0; c < juce::jmin (2, outChannels); ++c)
                out[(size_t) i * (size_t) outChannels + (size_t) c] += v;
        }
        toneLeft -= n;
        if (tonePhase > 6.283185307179586)
            tonePhase = std::fmod (tonePhase, 6.283185307179586);
    }

    renderedFrames.store (frameAtStart + numFrames, std::memory_order_release);
    return oboe::DataCallbackResult::Continue;
}

}
#endif
