#pragma once

#include <juce_core/juce_core.h>

namespace kaia
{

// Splits one MIDI port's byte stream into channel messages. It keeps its place between calls, so
// running status (the status byte left out) and a message cut by the end of a packet both work; every
// port needs its own, as the bytes of several devices would mix. System messages are skipped.
class MidiStreamParser
{
public:
    // message (const juce::uint8* bytes, int size), called for each complete channel message
    template <typename Callback>
    void parse (const juce::uint8* data, int numBytes, Callback&& message)
    {
        for (int i = 0; i < numBytes; ++i)
        {
            const auto b = data[i];
            if (b >= 0xf8)                                  // realtime (clock, active sensing): may come anywhere
                continue;
            if (b & 0x80)
            {
                bytes[0] = b >= 0xf0 ? (juce::uint8) 0 : b; // sysex and other system messages end the running status
                numData = 0;
                continue;
            }
            if (bytes[0] == 0)
                continue;

            bytes[1 + numData++] = b;
            const auto type = bytes[0] & 0xf0;
            const int needed = (type == 0xc0 || type == 0xd0) ? 1 : 2;
            if (numData == needed)
            {
                message (bytes, 1 + needed);
                numData = 0;
            }
        }
    }

private:
    juce::uint8 bytes[3] {};    // the status (0 = none yet) and the data bytes so far
    int numData = 0;
};

}
