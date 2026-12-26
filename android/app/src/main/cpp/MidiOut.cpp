#if ! KAIA_HOST_TEST
#include "MidiOut.h"

namespace kaia
{

MidiOut::MidiOut() : juce::Thread ("Kaia MIDI out")
{
    sem_init (&wake, 0, 0);
}

MidiOut::~MidiOut()
{
    close();
    sem_destroy (&wake);
}

bool MidiOut::open (JNIEnv* env, jobject javaDevice, int portNumber)
{
    close();
    if (javaDevice == nullptr)
        return false;

    std::lock_guard<std::mutex> sl (portLock);
    AMidiDevice* d = nullptr;
    if (AMidiDevice_fromJava (env, javaDevice, &d) != AMEDIA_OK || d == nullptr)
        return false;

    AMidiInputPort* p = nullptr;
    if (AMidiInputPort_open (d, portNumber, &p) != AMEDIA_OK || p == nullptr)
    {
        AMidiDevice_release (d);
        return false;
    }

    device = d;
    port.store (p);
    startThread (juce::Thread::Priority::high);
    return true;
}

void MidiOut::close()
{
    signalThreadShouldExit();
    sem_post (&wake);
    stopThread (2000);

    std::lock_guard<std::mutex> sl (portLock);
    if (auto* p = port.exchange (nullptr))
        AMidiInputPort_close (p);
    if (device != nullptr)
        AMidiDevice_release (device);
    device = nullptr;
}

void MidiOut::push (const juce::MidiBuffer& buffer) noexcept
{
    if (port.load (std::memory_order_relaxed) == nullptr || buffer.isEmpty())
        return;

    bool any = false;
    for (const auto meta : buffer)
    {
        if (meta.numBytes > 3 || meta.numBytes <= 0)
            continue;
        auto scope = fifo.write (1);
        if (scope.blockSize1 + scope.blockSize2 == 0)
            break;
        auto& e = events[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
        for (int i = 0; i < meta.numBytes; ++i)
            e[(size_t) i] = meta.data[i];
        e[3] = (juce::uint8) meta.numBytes;
        any = true;
    }
    if (any)
        sem_post (&wake);
}

void MidiOut::run()
{
    while (! threadShouldExit())
    {
        timespec until {};
        clock_gettime (CLOCK_REALTIME, &until);
        until.tv_nsec += 100'000'000;
        if (until.tv_nsec >= 1'000'000'000)
        {
            until.tv_nsec -= 1'000'000'000;
            ++until.tv_sec;
        }
        sem_timedwait (&wake, &until);
        std::lock_guard<std::mutex> sl (portLock);
        auto* p = port.load();
        while (fifo.getNumReady() > 0)
        {
            auto scope = fifo.read (1);
            auto& e = events[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
            if (p != nullptr)
                AMidiInputPort_send (p, e.data(), e[3]);
        }
    }
}

}
#endif
