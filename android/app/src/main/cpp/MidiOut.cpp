#if ! KAIA_HOST_TEST
#include "MidiOut.h"

namespace kaia
{

MidiOut::MidiOut() : juce::Thread ("Kaia MIDI out") {}

MidiOut::~MidiOut()
{
    close();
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
    wake.signal();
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
        wake.signal();
}

void MidiOut::run()
{
    while (! threadShouldExit())
    {
        wake.wait (100);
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
