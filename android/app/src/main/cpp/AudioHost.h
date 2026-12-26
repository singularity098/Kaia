#pragma once

#include "PluginProcessor.h"
#include "MidiStreamParser.h"
#if ! KAIA_HOST_TEST
 #include <oboe/Oboe.h>
#endif

namespace kaia
{

class MidiOut;

constexpr int kMidiStreams = 32;      // MIDI ports told apart (each its own MidiStreamParser)

// Plays the processor through an Oboe output stream (AAudio, or OpenSL ES on old devices) and feeds
// it the MIDI that arrives from Android's MIDI devices. The audio callback never allocates, locks
// or blocks: MIDI comes in through a lock-free FIFO, and the processor's own engine handles the rest.
#if KAIA_HOST_TEST
// The JVM tests (Tests/android): no audio device; renderForTest() pulls blocks like the callback does
class AudioHost
{
public:
    AudioHost (KaiaProcessor& p, MidiOut&) : processor (p)  { midi.ensureSize (32768); }
    bool start()                                { prepare(); running = true; return true; }
    void stop()                                 { running = false; }
    bool isRunning() const noexcept             { return running; }
    void pushMidi (int stream, const juce::uint8* data, int numBytes)
    {
        parsers[(size_t) stream % kMidiStreams].parse (data, numBytes, [this] (const juce::uint8* m, int size) { midi.addEvent (m, size, 0); });
    }
    void setBufferBursts (int) noexcept         {}
    void setAskForMMap (bool) noexcept          {}
    struct Info { int sampleRate = 0, framesPerBurst = 0, bufferFrames = 0, xruns = 0; double latencyMs = 0.0; bool lowLatency = false, aaudio = false, exclusive = false; int mmap = -1, mmapPolicy = 0, mmapExclusivePolicy = 0; bool askForMMap = false; };
    Info getInfo()                              { Info i; i.sampleRate = 48000; i.framesPerBurst = 192; i.bufferFrames = 384; return i; }
    static constexpr double kTestToneHz = 2000.0;
    uint32_t requestTestTone() noexcept         { return 0; }
    bool testToneTime (uint32_t, int64_t&)      { return false; }

    // Renders `frames` stereo frames (interleaved) through the processor
    void renderForTest (float* out, int frames)
    {
        prepare();
        juce::AudioBuffer<float> buffer (juce::jmax (2, processor.getTotalNumOutputChannels()), frames);
        processor.processBlock (buffer, midi);
        midi.clear();
        for (int i = 0; i < frames; ++i)
        {
            out[2 * i] = buffer.getSample (0, i);
            out[2 * i + 1] = buffer.getSample (1, i);
        }
    }

private:
    void prepare()
    {
        if (prepared) return;
        processor.setRateAndBufferSizeDetails (48000.0, 4096);
        processor.prepareToPlay (48000.0, 4096);
        prepared = true;
    }
    KaiaProcessor& processor;
    juce::MidiBuffer midi;
    std::array<MidiStreamParser, kMidiStreams> parsers;
    bool running = false, prepared = false;
};
#else
class AudioHost : public oboe::AudioStreamDataCallback,
                  public oboe::AudioStreamErrorCallback
{
public:
    explicit AudioHost (KaiaProcessor&, MidiOut&);
    ~AudioHost() override;

    bool start();                // opens the stream (no-op if it's running)
    void stop();
    bool isRunning() const noexcept             { return stream != nullptr; }

    // Any thread except the audio thread (several MIDI devices may call it at once). `stream` tells
    // the ports apart: each one's bytes are read on their own.
    void pushMidi (int stream, const juce::uint8* data, int numBytes);

    // 0 = let the device choose. Takes effect on the next start().
    void setBufferBursts (int bursts) noexcept  { bufferBursts = juce::jlimit (1, 8, bursts); }

    // Overrides the phone's MMAP policy for this app (AAudio's AAudio_setMMapPolicy, as OboeTester
    // does): AAudio then takes the MMAP path whenever the hardware offers one, even where the system
    // property turns it off for apps. Off = the phone's own policy. Takes effect on the next start().
    void setAskForMMap (bool ask) noexcept      { askForMMap = ask; }

    struct Info
    {
        int sampleRate = 0, framesPerBurst = 0, bufferFrames = 0, xruns = 0;
        double latencyMs = 0.0;
        bool lowLatency = false, aaudio = false;
        bool exclusive = false;    // Android granted the output exclusively (no system mixer)
        int mmap = -1;             // 1 = MMAP path (the app writes straight into the device's buffer), 0 = no, -1 = unknown
        int mmapPolicy = 0;        // system properties aaudio.mmap_policy / aaudio.mmap_exclusive_policy:
        int mmapExclusivePolicy = 0; //   0 not set, 1 never, 2 auto, 3 always
        bool askForMMap = false;
    };
    Info getInfo();

    // Latency test (Settings): a 30 ms beep that starts with the next callback, where a pad hit
    // started now would start too. Returns its number for testToneTime().
    static constexpr double kTestToneHz = 2000.0;
    uint32_t requestTestTone() noexcept         { return toneRequests.fetch_add (1) + 1; }
    // When that beep's first frame reaches the speaker, CLOCK_MONOTONIC ns (Oboe's timestamp); false
    // while it hasn't started, after a newer one replaced it, or without timestamps (OpenSL ES)
    bool testToneTime (uint32_t seq, int64_t& presentNs);

    oboe::DataCallbackResult onAudioReady (oboe::AudioStream*, void* audioData, int32_t numFrames) override;
    void onErrorAfterClose (oboe::AudioStream*, oboe::Result) override;

private:
    struct MidiEvent { juce::uint8 bytes[3]; juce::uint8 size; };
    static constexpr int kMidiFifoSize = 1024;
    static constexpr int kMaxBlock = 1024;     // longer callbacks are rendered in pieces

    bool openStream();
    void drainMidi();

    KaiaProcessor& processor;
    MidiOut& midiOut;
    std::shared_ptr<oboe::AudioStream> stream;
    std::mutex streamLock;                     // start/stop/restart (never taken by the audio thread)
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    int numChannels = 2;
    int bufferBursts = 2;
    bool askForMMap = false;

    std::atomic<int64_t> renderedFrames { 0 };        // frames this stream's callbacks produced
    std::atomic<uint32_t> toneRequests { 0 }, toneStartedSeq { 0 };
    std::atomic<int64_t> toneStartFrame { 0 };
    uint32_t toneServed = 0;                           // audio thread from here
    int toneLeft = 0, toneLength = 0;
    double tonePhase = 0.0, toneStep = 0.0;

    juce::AbstractFifo midiFifo { kMidiFifoSize };
    std::array<MidiEvent, kMidiFifoSize> midiEvents {};
    std::mutex midiWriteLock;                  // MIDI producers only (several devices may send at once)
    std::array<MidiStreamParser, kMidiStreams> parsers;
};
#endif

}
