#pragma once

#include "PluginProcessor.h"
#if ! KAIA_HOST_TEST
 #include <oboe/Oboe.h>
#endif

namespace kaia
{

class MidiOut;

// Plays the processor through an Oboe output stream (AAudio, or OpenSL ES on old devices) and feeds
// it the MIDI that arrives from Android's MIDI devices. The audio callback never allocates, locks
// or blocks: MIDI comes in through a lock-free FIFO, and the processor's own engine handles the rest.
#if KAIA_HOST_TEST
// The JVM tests (Tests/android): no audio device; renderForTest() pulls blocks like the callback does
class AudioHost
{
public:
    AudioHost (KaiaProcessor& p, MidiOut&) : processor (p)  { midi.ensureSize (8192); }
    bool start()                                { prepare(); running = true; return true; }
    void stop()                                 { running = false; }
    bool isRunning() const noexcept             { return running; }
    void pushMidi (const juce::uint8* data, int numBytes)
    {
        for (int i = 0; i + 2 < numBytes; i += 3)
            midi.addEvent (data + i, 3, 0);
    }
    void setBufferBursts (int) noexcept         {}
    struct Info { int sampleRate = 0, framesPerBurst = 0, bufferFrames = 0, xruns = 0; double latencyMs = 0.0; bool lowLatency = false, aaudio = false, exclusive = false; int mmap = -1; };
    Info getInfo()                              { Info i; i.sampleRate = 48000; i.framesPerBurst = 192; i.bufferFrames = 384; return i; }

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

    // Any thread except the audio thread (several MIDI devices may call it at once)
    void pushMidi (const juce::uint8* data, int numBytes);

    // 0 = let the device choose. Takes effect on the next start().
    void setBufferBursts (int bursts) noexcept  { bufferBursts = juce::jlimit (1, 8, bursts); }

    struct Info
    {
        int sampleRate = 0, framesPerBurst = 0, bufferFrames = 0, xruns = 0;
        double latencyMs = 0.0;
        bool lowLatency = false, aaudio = false;
        bool exclusive = false;    // Android granted the output exclusively (no system mixer)
        int mmap = -1;             // 1 = MMAP path (the app writes straight into the device's buffer), 0 = no, -1 = unknown
    };
    Info getInfo();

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

    juce::AbstractFifo midiFifo { kMidiFifoSize };
    std::array<MidiEvent, kMidiFifoSize> midiEvents {};
    std::mutex midiWriteLock;                  // MIDI producers only (several devices may send at once)

    // The running MIDI status of each device stream ("running status": status byte omitted)
    juce::uint8 runningStatus = 0;
};
#endif

}
