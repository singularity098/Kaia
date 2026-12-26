#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <jni.h>
#if ! KAIA_HOST_TEST
 #include <amidi/AMidi.h>
 #include <semaphore.h>
#endif

namespace kaia
{

#if KAIA_HOST_TEST
class MidiOut      // no MIDI devices in the JVM tests
{
public:
    bool open (JNIEnv*, jobject, int)               { return false; }
    void close()                                    {}
    bool isOpen() const noexcept                    { return false; }
    void push (const juce::MidiBuffer&) noexcept    {}
};
#else

// The Loop tab's MIDI output to an Android MIDI device. The audio thread pushes the notes the
// processor wrote into its MIDI buffer onto a lock-free FIFO; a sender thread writes them to the
// device's input port (AMidiInputPort_send can block, so it never runs on the audio thread).
class MidiOut : private juce::Thread
{
public:
    MidiOut();
    ~MidiOut() override;

    // Message thread. `device` is an opened android.media.midi.MidiDevice (or null to close).
    bool open (JNIEnv*, jobject device, int portNumber);
    void close();
    bool isOpen() const noexcept        { return port.load() != nullptr; }

    // Audio thread: lock-free, drops events when the FIFO is full
    void push (const juce::MidiBuffer& events) noexcept;

private:
    void run() override;

    static constexpr int kFifoSize = 2048;
    juce::AbstractFifo fifo { kFifoSize };
    std::array<std::array<juce::uint8, 4>, kFifoSize> events {};   // 3 bytes + size
    sem_t wake;                 // not a juce::WaitableEvent: signalling one takes a lock

    std::mutex portLock;
    AMidiDevice* device = nullptr;
    std::atomic<AMidiInputPort*> port { nullptr };
};

#endif

}
