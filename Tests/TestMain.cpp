// Offline tests for the Kaia parsers and engine.
// Usage: KaiaTests [--real-data <dir>] [--only <name,name...>] [--workdir <dir>] [--keep] [--write-fuzz-corpus <dir>]
// --only runs some of the tests (the names in main()); runs at the same time need their own --workdir.
//
// Generates synthetic MPC programs in every supported format (XPM XML, XPM JSON, XPN, PGM for
// MPC1000 / MPC2000XL / MPC3000), loads them, renders MIDI through the engine and checks the audio.

#include <juce_audio_formats/juce_audio_formats.h>
#include "Model/UpdateCheck.h"
#include "Formats/KitLoader.h"
#include "Formats/Parsers.h"
#include "Formats/SndDecoder.h"
#include "Engine/SamplerEngine.h"
#include "Engine/KitRuntime.h"
#include "Model/TriggerMap.h"
#include "Model/Keys.h"
#include "Model/LoopTemplates.h"
#include "Model/UserFiles.h"
#include "Formats/Library.h"
#include "Formats/XpnEditor.h"
#include "Formats/ProgramName.h"
#include <atomic>
#include <set>
#include <chrono>
#include <cstdlib>
#include <new>

//==============================================================================
// Allocation tracking: counts heap allocations made while `trackAllocations` is set on this thread.
static thread_local bool trackAllocations = false;
static std::atomic<int> trackedAllocations { 0 };

void* operator new (std::size_t size)
{
    if (trackAllocations)
        ++trackedAllocations;
    if (auto* p = std::malloc (size == 0 ? 1 : size))
        return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t size) { return operator new (size); }
void* operator new (std::size_t size, const std::nothrow_t&) noexcept
{
    if (trackAllocations)
        ++trackedAllocations;
    return std::malloc (size == 0 ? 1 : size);
}
void* operator new[] (std::size_t size, const std::nothrow_t& nt) noexcept { return operator new (size, nt); }
void operator delete (void* p, const std::nothrow_t&) noexcept { std::free (p); }
void operator delete[] (void* p, const std::nothrow_t&) noexcept { std::free (p); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

using namespace kaia;

//==============================================================================
static int failures = 0, checks = 0;

#define CHECK(cond, msg) do { ++checks; if (! (cond)) { ++failures; std::cout << "  FAIL: " << msg << "  [" #cond "] (line " << __LINE__ << ")\n"; } } while (0)
#define SECTION(name) std::cout << "\n== " << name << "\n"

static juce::File workDir;

//==============================================================================
// Fixture helpers
struct Tone { double freq; float amp; double seconds; int channels = 1; double rate = 44100.0; int bits = 16; };

static juce::MemoryBlock makeWav (const Tone& t)
{
    juce::MemoryBlock mb;
    auto* out = new juce::MemoryOutputStream (mb, false);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (out, t.rate, (unsigned int) t.channels, t.bits, {}, 0));
    auto frames = (int) (t.seconds * t.rate);
    juce::AudioBuffer<float> buf (t.channels, frames);
    for (int i = 0; i < frames; ++i)
    {
        auto v = t.amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * t.freq * i / t.rate);
        for (int c = 0; c < t.channels; ++c)
            buf.setSample (c, i, c == 0 ? v : v * 0.5f);   // right channel at half level for stereo files
    }
    writer->writeFromAudioSampleBuffer (buf, 0, frames);
    writer.reset();
    return mb;
}

static juce::File writeWav (const juce::File& f, const Tone& t)
{
    f.getParentDirectory().createDirectory();
    auto mb = makeWav (t);
    f.replaceWithData (mb.getData(), mb.getSize());
    return f;
}

static juce::MemoryBlock makeSnd2000 (const juce::String& name, const Tone& t, int tuneTenths = 0)
{
    auto frames = (int) (t.seconds * t.rate);
    juce::MemoryOutputStream o;
    o.writeByte (0x01); o.writeByte (0x04);
    auto n = name.paddedRight (' ', 16).substring (0, 16);
    o.write (n.toRawUTF8(), 16); o.writeByte (0);
    o.writeByte (100);                 // level
    o.writeByte ((char) tuneTenths);   // tune
    o.writeByte (0);                   // mono
    o.writeInt (0);                    // start
    o.writeInt (frames);               // end
    o.writeInt (frames);               // frames
    o.writeInt (0);                    // loop length
    o.writeByte (0); o.writeByte (4);
    o.writeShort ((short) (int) t.rate);
    for (int i = 0; i < frames; ++i)
        o.writeShort ((short) juce::roundToInt (32767.0 * t.amp * std::sin (2.0 * juce::MathConstants<double>::pi * t.freq * i / t.rate)));
    return o.getMemoryBlock();
}

static juce::MemoryBlock makeSnd3000 (const juce::String& name, const Tone& t)
{
    auto frames = (int) (t.seconds * 44100.0);
    juce::MemoryOutputStream o;
    o.writeByte (0x01); o.writeByte (0x02);
    auto n = name.paddedRight (' ', 16).substring (0, 16);
    o.write (n.toRawUTF8(), 16); o.writeByte (0);
    o.writeByte (100); o.writeByte (0); o.writeByte (0);
    o.writeInt (0); o.writeInt (frames); o.writeInt (frames); o.writeInt (0);
    for (int i = 0; i < frames; ++i)
        o.writeShort ((short) juce::roundToInt (32767.0 * t.amp * std::sin (2.0 * juce::MathConstants<double>::pi * t.freq * i / 44100.0)));
    return o.getMemoryBlock();
}

//==============================================================================
// XPM XML writer (mirrors what MPC software 2.x writes)
struct XLayer { juce::String sample; int velLo = 0, velHi = 127; double volume = 1.0; double pitch = 0; int direction = 0; };
struct XPad
{
    int number;        // 1-based pad number
    std::vector<XLayer> layers;
    int zonePlay = 1;  // 0 cycle, 1 velocity, 2 random
    int muteGroup = 0;
    int triggerMode = 0;
    bool mono = false;
    double volume = 0.707946;
    double pan = 0.5;
    int tuneCoarse = 0;
    bool decayFromEnd = true;
    double decay = 0.047244;
    int filterType = 0;
    double cutoff = 1.0;
};

static juce::String makeXpmXml (const juce::String& name, const std::vector<XPad>& pads, const std::map<int, int>& noteMap,
                                bool keygroup = false, bool allPads = true)
{
    juce::String x;
    x << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n<MPCVObject>\n  <Version>\n    <File_Version>2.1</File_Version>\n"
      << "    <Application>MPC-V</Application>\n    <Application_Version>2.10.1.0</Application_Version>\n    <Platform>Linux</Platform>\n  </Version>\n"
      << "  <Program type=\"" << (keygroup ? "Keygroup" : "Drum") << "\">\n    <ProgramName>" << name << "</ProgramName>\n"
      << "    <Volume>0.707946</Volume>\n    <Pan>0.500000</Pan>\n";
    if (keygroup)
        x << "    <KeygroupNumKeygroups>" << (int) pads.size() << "</KeygroupNumKeygroups>\n";
    x << "    <Instruments>\n";

    int maxPad = keygroup ? (int) pads.size() : 128;
    for (int n = 1; n <= maxPad; ++n)
    {
        const XPad* p = nullptr;
        for (auto& pp : pads)
            if (pp.number == n)
                p = &pp;

        XPad empty { n, {} };
        if (p == nullptr && ! allPads)
            continue;
        if (p == nullptr)
            p = &empty;

        x << "      <Instrument number=\"" << n << "\">\n"
          << "        <Volume>" << p->volume << "</Volume>\n        <Mute>False</Mute>\n        <Pan>" << p->pan << "</Pan>\n"
          << "        <TuneCoarse>" << p->tuneCoarse << "</TuneCoarse>\n        <TuneFine>0</TuneFine>\n"
          << "        <Mono>" << (p->mono ? "True" : "False") << "</Mono>\n        <Polyphony>1</Polyphony>\n";
        if (keygroup)
            x << "        <LowNote>" << (48 + (n - 1) * 12) << "</LowNote>\n        <HighNote>" << (59 + (n - 1) * 12) << "</HighNote>\n"
              << "        <IgnoreBaseNote>False</IgnoreBaseNote>\n";
        x << "        <ZonePlay>" << p->zonePlay << "</ZonePlay>\n        <MuteGroup>" << p->muteGroup << "</MuteGroup>\n"
          << "        <MuteTarget1>0</MuteTarget1>\n        <TriggerMode>" << p->triggerMode << "</TriggerMode>\n"
          << "        <FilterType>" << p->filterType << "</FilterType>\n        <Cutoff>" << p->cutoff << "</Cutoff>\n        <Resonance>0.000000</Resonance>\n"
          << "        <VolumeHold>0.000000</VolumeHold>\n        <VolumeDecayType>" << (p->decayFromEnd ? "True" : "False") << "</VolumeDecayType>\n"
          << "        <VolumeADEnvelope>True</VolumeADEnvelope>\n        <VolumeAttack>0.000000</VolumeAttack>\n"
          << "        <VolumeDecay>" << p->decay << "</VolumeDecay>\n        <VolumeSustain>1.000000</VolumeSustain>\n        <VolumeRelease>0.000000</VolumeRelease>\n"
          << "        <VelocitySensitivity>1.000000</VelocitySensitivity>\n        <Layers>\n";
        for (int l = 0; l < 4; ++l)
        {
            XLayer layer;
            if (l < (int) p->layers.size())
                layer = p->layers[(size_t) l];
            x << "          <Layer number=\"" << (l + 1) << "\">\n            <Active>True</Active>\n"
              << "            <Volume>" << layer.volume << "</Volume>\n            <Pan>0.500000</Pan>\n"
              << "            <Pitch>" << layer.pitch << "</Pitch>\n            <TuneCoarse>0</TuneCoarse>\n            <TuneFine>0</TuneFine>\n"
              << "            <VelStart>" << layer.velLo << "</VelStart>\n            <VelEnd>" << layer.velHi << "</VelEnd>\n"
              << "            <SampleStart>0</SampleStart>\n            <SampleEnd>0</SampleEnd>\n            <Loop>False</Loop>\n"
              << "            <RootNote>0</RootNote>\n            <KeyTrack>False</KeyTrack>\n"
              << "            <SampleName>" << layer.sample << "</SampleName>\n            <SampleFile></SampleFile>\n"
              << "            <SliceIndex>128</SliceIndex>\n            <Direction>" << layer.direction << "</Direction>\n            <Offset>0</Offset>\n"
              << "            <SliceStart>0</SliceStart>\n            <SliceEnd>0</SliceEnd>\n            <SliceLoopStart>0</SliceLoopStart>\n            <SliceLoop>0</SliceLoop>\n"
              << "          </Layer>\n";
        }
        x << "        </Layers>\n      </Instrument>\n";
    }
    x << "    </Instruments>\n";
    if (! keygroup)
    {
        x << "    <PadNoteMap>\n";
        for (auto& [pad, note] : noteMap)
            x << "      <PadNote number=\"" << pad << "\">\n        <Note>" << note << "</Note>\n      </PadNote>\n";
        x << "    </PadNoteMap>\n";
    }
    x << "  </Program>\n</MPCVObject>\n";
    return x;
}

//==============================================================================
// MPC 3 JSON program writer (gzip "ACVS" container)
static juce::MemoryBlock makeXpmJson (const juce::String& name)
{
    auto layer = [] (const juce::String& sample, int lo, int hi)
    {
        auto* l = new juce::DynamicObject();
        l->setProperty ("active", true);
        auto* vol = new juce::DynamicObject();
        vol->setProperty ("gainCoefficient", 1.0);
        l->setProperty ("volume", juce::var (vol));
        l->setProperty ("pan", 0.5);
        l->setProperty ("pitch", 0.0);
        l->setProperty ("coarseTune", 0);
        l->setProperty ("fineTune", 0);
        l->setProperty ("velocityStart", lo);
        l->setProperty ("velocityEnd", hi);
        l->setProperty ("sampleStart", 0);
        l->setProperty ("sampleEnd", 0);
        l->setProperty ("rootNote", 0);
        l->setProperty ("keyTrackEnable", false);
        l->setProperty ("sampleName", sample);
        l->setProperty ("sampleFile", sample.isEmpty() ? juce::String() : sample + ".WAV");
        l->setProperty ("direction", 0);
        l->setProperty ("offset", 0);
        auto* slice = new juce::DynamicObject();
        slice->setProperty ("Start", 0);
        slice->setProperty ("End", 0);
        slice->setProperty ("LoopMode", 0);
        l->setProperty ("sliceInfo", juce::var (slice));
        return juce::var (l);
    };

    juce::Array<juce::var> instruments;
    for (int i = 0; i < 128; ++i)
    {
        auto* inst = new juce::DynamicObject();
        inst->setProperty ("coarseTune", 0);
        inst->setProperty ("fineTune", 0);
        inst->setProperty ("monophonic", false);
        inst->setProperty ("triggerMode", 0);
        inst->setProperty ("zonePlay", 1);
        inst->setProperty ("whichMuteGroup", i == 2 || i == 3 ? 1 : 0);
        auto* mix = new juce::DynamicObject();
        mix->setProperty ("volume", 0.707946);
        mix->setProperty ("pan", 0.5);
        inst->setProperty ("mixable", juce::var (mix));
        juce::Array<juce::var> layers;
        juce::String s = i == 0 ? "JKick" : i == 1 ? "JSnare" : "";
        layers.add (layer (s, 0, 127));
        layers.add (layer ("", 0, 127));
        inst->setProperty ("layersv", layers);
        instruments.add (juce::var (inst));
    }

    auto* drum = new juce::DynamicObject();
    drum->setProperty ("instruments", instruments);
    auto* noteForPad = new juce::DynamicObject();
    for (int i = 0; i < 128; ++i)
        noteForPad->setProperty (("value" + juce::String (i)).toRawUTF8(), i == 0 ? 36 : i == 1 ? 38 : defaultPadNote (i));
    auto* padNoteMap = new juce::DynamicObject();
    padNoteMap->setProperty ("noteForPad", juce::var (noteForPad));

    auto* program = new juce::DynamicObject();
    program->setProperty ("name", name);
    program->setProperty ("type", 0);
    program->setProperty ("drum", juce::var (drum));
    program->setProperty ("padNoteMap", juce::var (padNoteMap));

    auto* root = new juce::DynamicObject();
    root->setProperty ("data", juce::var (program));

    juce::String text = "ACVS\n3.7.0.38\nSerialisableProgramData\njson\nLinux\n" + juce::JSON::toString (juce::var (root));

    juce::MemoryBlock mb;
    {
        juce::MemoryOutputStream raw (mb, false);
        juce::GZIPCompressorOutputStream gz (raw, 6, juce::GZIPCompressorOutputStream::windowBitsGZIP);
        gz.writeText (text, false, false, nullptr);
    }
    return mb;
}

//==============================================================================
// MPC1000 PGM writer
static juce::MemoryBlock makePgm1000 (const std::vector<std::tuple<int, int, juce::String, int, int, int>>& samples,
                                      std::map<int, int> padNotes, int muteGroupPad = -1)
{
    // samples: pad, slot, name, velLo, velHi, tuneCents
    juce::MemoryBlock mb (0x2A04, true);
    auto* d = static_cast<juce::uint8*> (mb.getData());
    d[0] = 0x04; d[1] = 0x2A;
    std::memcpy (d + 4, "MPC1000 PGM 1.00", 16);
    for (int p = 0; p < 64; ++p)
    {
        auto* pd = d + 0x18 + p * 0xA4;
        for (int s = 0; s < 4; ++s)
        {
            auto* sd = pd + s * 0x18;
            sd[0x11] = 100; sd[0x12] = 0; sd[0x13] = 127;
        }
        pd[0x65] = 1; pd[0x66] = 0; pd[0x67] = 5; pd[0x68] = 0; pd[0x6B] = 100;
        pd[0x72] = 100; pd[0x8F] = 100; pd[0x90] = 50;
        if (p == muteGroupPad || p == muteGroupPad + 1)
            pd[0x63] = 1;
        d[0x2918 + p] = (juce::uint8) defaultPadNote (p);
    }
    for (auto& [pad, slot, name, lo, hi, tune] : samples)
    {
        auto* sd = d + 0x18 + pad * 0xA4 + slot * 0x18;
        std::memcpy (sd, name.toRawUTF8(), (size_t) juce::jmin (16, name.length()));
        sd[0x12] = (juce::uint8) lo; sd[0x13] = (juce::uint8) hi;
        auto t = (juce::int16) tune;
        sd[0x14] = (juce::uint8) (t & 0xff); sd[0x15] = (juce::uint8) ((t >> 8) & 0xff);
    }
    for (auto& [pad, note] : padNotes)
        d[0x2918 + pad] = (juce::uint8) note;
    return mb;
}

// MPC2000XL PGM writer: sounds, per-note params (index = note - 35), pad -> note map
static juce::MemoryBlock makePgm2000 (const juce::StringArray& sounds, const std::map<int, int>& noteSound,
                                      const std::map<int, int>& padNote, int velSwitchNote = -1, int velSwitchTarget = -1)
{
    juce::MemoryOutputStream o;
    o.writeByte (0x07); o.writeByte (0x04);
    o.writeShort ((short) sounds.size());
    for (auto& s : sounds)
    {
        auto n = s.paddedRight (' ', 16).substring (0, 16);
        o.write (n.toRawUTF8(), 16);
        o.writeByte (0);
    }
    o.writeByte (0x1e); o.writeByte (0);
    auto pname = juce::String ("TESTPGM").paddedRight (' ', 16);
    o.write (pname.toRawUTF8(), 16); o.writeByte (0);
    for (int i = 0; i < 9; ++i) o.writeByte (0);
    o.writeByte (0);
    o.writeByte (0x23); o.writeByte (0x40); o.writeByte (0); o.writeByte (0x19); o.writeByte (0);
    for (int i = 0; i < 64; ++i)
    {
        auto note = 35 + i;
        auto it = noteSound.find (note);
        juce::uint8 rec[25] = {};
        rec[0] = it != noteSound.end() ? (juce::uint8) it->second : 0xff;
        rec[1] = 0;
        rec[2] = 44; rec[3] = 34; rec[4] = 88; rec[5] = 34;
        if (note == velSwitchNote)
        {
            rec[1] = 2;            // velocity switch
            rec[2] = 64;           // > 64 plays the target note's sound
            rec[3] = (juce::uint8) velSwitchTarget;
            rec[4] = 127;
            rec[5] = 34;
        }
        rec[6] = 0; rec[12] = 5; rec[13] = 0; rec[14] = 100; rec[19] = 100;
        o.write (rec, 25);
    }
    o.writeByte (0);
    for (int i = 0; i < 64; ++i)
    {
        juce::uint8 mix[6] = { 0, 100, 50, 100, 0, 0 };
        o.write (mix, 6);
    }
    o.writeByte (0); o.writeByte (0x40); o.writeByte (0);
    for (int p = 0; p < 64; ++p)
    {
        auto it = padNote.find (p);
        o.writeByte ((char) (it != padNote.end() ? it->second : defaultPadNote (p)));
    }
    for (int i = 0; i < 200; ++i) o.writeByte (0);
    return o.getMemoryBlock();
}

static juce::MemoryBlock makePgm3000 (const juce::StringArray& sounds, const std::map<int, int>& noteSound)
{
    juce::MemoryBlock mb (4608, true);
    auto* d = static_cast<juce::uint8*> (mb.getData());
    d[0] = 0x07; d[1] = 0x00;
    for (int i = 0; i < sounds.size(); ++i)
        std::memcpy (d + 2 + i * 17, sounds[i].toRawUTF8(), (size_t) juce::jmin (16, sounds[i].length()));
    std::memcpy (d + 2690, "PGM3000", 7);
    const int notes = 2752, mixers = notes + 64 * 24, pads = mixers + 64 * 4;
    for (int i = 0; i < 64; ++i)
    {
        auto* n = d + notes + i * 24;
        auto it = noteSound.find (35 + i);
        n[0] = it != noteSound.end() ? (juce::uint8) it->second : 0xff;
        n[12] = 6; n[14] = 100; n[19] = 100;
        d[mixers + i * 4] = 100;
        d[mixers + i * 4 + 1] = 50;
        d[pads + i] = (juce::uint8) defaultPadNote (i);
    }
    return mb;
}

//==============================================================================
// Rendering + analysis
struct Render
{
    std::vector<std::vector<float>> ch;   // 2 * outputs channels
    int numSamples = 0;
    float* get (int output, int c) { return ch[(size_t) (output * 2 + c)].data(); }
};

struct Ev { int sample; int note; int vel; };   // vel 0 = note off

static Render render (SamplerEngine& engine, const std::vector<Ev>& events, double seconds, double rate, int block = 256, bool countAllocs = false)
{
    Render r;
    r.numSamples = (int) (seconds * rate);
    r.ch.assign (SamplerEngine::kNumOutputs * 2, std::vector<float> ((size_t) r.numSamples + (size_t) block, 0.0f));

    juce::MidiBuffer midi;
    midi.ensureSize (4096);
    OutputBus outs[SamplerEngine::kNumOutputs];

    for (int pos = 0; pos < r.numSamples; pos += block)
    {
        auto n = juce::jmin (block, r.numSamples - pos);
        midi.clear();
        for (auto& e : events)
            if (e.sample >= pos && e.sample < pos + n)
                midi.addEvent (e.vel > 0 ? juce::MidiMessage::noteOn (1, e.note, (juce::uint8) e.vel)
                                         : juce::MidiMessage::noteOff (1, e.note), e.sample - pos);
        for (int o = 0; o < SamplerEngine::kNumOutputs; ++o)
            outs[o] = { r.get (o, 0) + pos, r.get (o, 1) + pos };

        trackAllocations = countAllocs;
        engine.process (outs, n, midi);
        trackAllocations = false;
    }
    return r;
}

static double rms (const float* d, int start, int len)
{
    double s = 0;
    for (int i = start; i < start + len; ++i)
        s += (double) d[i] * d[i];
    return std::sqrt (s / juce::jmax (1, len));
}

static double zeroCrossFreq (const float* d, int start, int len, double rate)
{
    int crossings = 0;
    for (int i = start + 1; i < start + len; ++i)
        if ((d[i - 1] < 0) != (d[i] < 0))
            ++crossings;
    return crossings / 2.0 / (len / rate);
}

// Silences everything still ringing from a previous sub-test
static void reset (SamplerEngine& engine)
{
    engine.allSoundOff();
    render (engine, {}, 0.05, engine.getSampleRate());
}

static LoadResult loadFile (const juce::File& f)
{
    return KitLoader::loadProgram ({ f, {} });
}

static void install (SamplerEngine& engine, const LoadResult& r)
{
    engine.setRuntime (buildRuntime (r.kit, &r.samples));
}

static const Pad* padWithNote (const Kit& k, int note)
{
    for (auto& p : k.pads)
        if (p.note == note && ! p.layers.empty())
            return &p;
    return nullptr;
}

//==============================================================================
static void testXpmXml()
{
    SECTION ("XPM drum program (XML, MPC 2.x)");
    auto dir = workDir.getChildFile ("XmlKit");
    // Samples in a sub folder, as MPC packs often do
    writeWav (dir.getChildFile ("Samples/Kick Soft.wav"), { 100, 0.5f, 0.5 });
    writeWav (dir.getChildFile ("Samples/Kick Hard.WAV"), { 200, 0.5f, 0.5 });
    writeWav (dir.getChildFile ("Samples/Snare RR1.wav"), { 300, 0.5f, 0.5 });
    writeWav (dir.getChildFile ("Samples/Snare RR2.wav"), { 400, 0.5f, 0.5 });
    writeWav (dir.getChildFile ("Samples/Snare RR3.wav"), { 500, 0.5f, 0.5 });
    writeWav (dir.getChildFile ("Samples/Hat Open.wav"),  { 1000, 0.5f, 2.0 });
    writeWav (dir.getChildFile ("Samples/Hat Closed.wav"), { 2000, 0.5f, 0.3 });
    writeWav (dir.getChildFile ("Samples/Tom 48k Stereo.wav"), { 440, 0.5f, 1.0, 2, 48000.0, 24 });

    std::vector<XPad> pads;
    XPad kick { 1, { { "Kick Soft", 0, 63 }, { "Kick Hard", 64, 127 } } };
    XPad snare { 2, { { "Snare RR1" }, { "Snare RR2" }, { "Snare RR3" } } };
    snare.zonePlay = 0;   // cycle
    XPad openHat { 3, { { "Hat Open" } } };
    openHat.muteGroup = 1;
    XPad closedHat { 4, { { "Hat Closed" } } };
    closedHat.muteGroup = 1;
    XPad tom { 5, { { "Tom 48k Stereo" } } };
    tom.tuneCoarse = 12;
    XPad missing { 6, { { "Does Not Exist" } } };
    XPad noteOn { 7, { { "Hat Open" } } };
    noteOn.triggerMode = 2;
    XPad reversed { 8, { { "Kick Hard", 0, 127, 1.0, 0, 1 } } };
    XPad layered { 9, { { "Kick Soft" }, { "Hat Closed" } } };
    pads = { kick, snare, openHat, closedHat, tom, missing, noteOn, reversed, layered };

    std::map<int, int> noteMap { { 1, 36 }, { 2, 38 }, { 3, 46 }, { 4, 42 }, { 5, 50 }, { 6, 51 }, { 7, 52 }, { 8, 53 }, { 9, 54 } };
    auto xpm = dir.getChildFile ("Test Kit.xpm");
    xpm.replaceWithText (makeXpmXml ("Test Kit", pads, noteMap));

    auto r = loadFile (xpm);
    CHECK (r.ok, "load XPM: " << r.error);
    if (! r.ok) return;

    CHECK (r.kit.name == "Test Kit", "program name");
    CHECK (! r.kit.isKeygroupProgram, "drum program");
    CHECK ((int) r.kit.pads.size() == 128, "128 pads");
    CHECK (r.kit.pads[0].note == 36 && r.kit.pads[1].note == 38 && r.kit.pads[2].note == 46, "pad note map applied");
    CHECK (r.kit.pads[0].layers.size() == 2, "kick has 2 layers");
    CHECK (r.kit.pads[0].layers[0].velHigh == 63 && r.kit.pads[0].layers[1].velLow == 64, "velocity ranges");
    CHECK (r.kit.pads[1].layerMode == LayerMode::Cycle, "snare cycles");
    CHECK (r.kit.pads[2].muteGroup == 1 && r.kit.pads[3].muteGroup == 1, "mute groups");
    CHECK (std::abs (r.kit.pads[0].volumeDb) < 0.05f, "0.707946 is 0 dB (got " << r.kit.pads[0].volumeDb << ")");
    CHECK (r.kit.pads[4].tuneSemis == 12.0f, "pad tune");
    CHECK (r.kit.pads[5].layers.size() == 1 && r.kit.pads[5].layers[0].missing, "missing sample flagged");
    CHECK (r.warnings.joinIntoString (" ").contains ("Does Not Exist"), "missing sample reported: " << r.warnings.joinIntoString ("|"));
    CHECK (r.kit.pads[6].trigger == TriggerMode::NoteOn, "trigger mode note on");
    CHECK (r.kit.pads[7].layers[0].reverse, "reverse layer");
    CHECK (r.kit.countSamples() == 12, "sample count " << r.kit.countSamples());
    CHECK (r.samples.size() == 8, "unique samples decoded: " << (int) r.samples.size());

    SamplerEngine engine;
    const double rate = 48000.0;
    engine.prepare (rate);
    install (engine, r);

    // Velocity layers: soft -> 100 Hz, hard -> 200 Hz (44.1 kHz files played at 48 kHz: pitch must be preserved)
    {
        reset (engine);
        auto out = render (engine, { { 0, 36, 40 }, { 24000, 36, 120 } }, 1.0, rate);
        auto f1 = zeroCrossFreq (out.get (0, 0), 1000, 12000, rate);
        auto f2 = zeroCrossFreq (out.get (0, 0), 25000, 12000, rate);
        CHECK (std::abs (f1 - 100) < 3, "soft velocity plays soft layer at correct pitch (" << f1 << " Hz)");
        CHECK (std::abs (f2 - 200) < 3, "hard velocity plays hard layer (" << f2 << " Hz)");
        // velocity sensitivity: vel 40 quieter than 120
        auto a1 = rms (out.get (0, 0), 1000, 4000), a2 = rms (out.get (0, 0), 25000, 4000);
        CHECK (a1 < a2 * 0.5, "velocity scales level (" << a1 << " vs " << a2 << ")");
        CHECK (std::abs (a2 - 0.5 / std::sqrt (2.0) * 120.0 / 127.0) < 0.02, "unity gain at 0 dB (" << a2 << ")");
    }

    // Round robin: 3 hits on the snare -> 300, 400, 500 Hz
    {
        reset (engine);
        auto out = render (engine, { { 0, 38, 100 }, { 24000, 38, 100 }, { 48000, 38, 100 }, { 72000, 38, 100 } }, 2.0, rate);
        auto f1 = zeroCrossFreq (out.get (0, 0), 500, 9000, rate);
        auto f2 = zeroCrossFreq (out.get (0, 0), 24500, 9000, rate);
        auto f3 = zeroCrossFreq (out.get (0, 0), 48500, 9000, rate);
        auto f4 = zeroCrossFreq (out.get (0, 0), 72500, 9000, rate);
        // The round-robin counter continues from earlier tests, so check that 3 consecutive hits are all different
        CHECK (std::abs (f1 - f2) > 50 && std::abs (f2 - f3) > 50 && std::abs (f1 - f3) > 50,
               "cycle plays three different layers (" << f1 << ", " << f2 << ", " << f3 << ")");
        CHECK (std::abs (f4 - f1) < 5, "cycle wraps around (" << f4 << " vs " << f1 << ")");
    }

    // Choke: open hat (2 s), closed hat at 0.25 s must cut it within ~6 ms
    {
        reset (engine);
        auto out = render (engine, { { 0, 46, 100 }, { 12000, 42, 100 } }, 1.0, rate);
        auto before = rms (out.get (0, 0), 6000, 4800);
        // After the choke only the 2 kHz closed hat (0.3 s) should remain; check that 1 kHz is gone:
        // after the closed hat ends (0.25 s + 0.3 s = 0.55 s) everything must be silent.
        auto after = rms (out.get (0, 0), (int) (0.6 * rate), 4800);
        CHECK (before > 0.2, "open hat plays (" << before << ")");
        CHECK (after < 1e-4, "open hat choked by closed hat (" << after << ")");
        auto f = zeroCrossFreq (out.get (0, 0), 12000 + 600, 4800, rate);
        CHECK (std::abs (f - 2000) < 30, "only the closed hat after the choke (" << f << " Hz)");
    }

    // Pitch: 440 Hz stereo 48 kHz sample tuned +12 -> 880 Hz; right channel at half level
    {
        reset (engine);
        auto out = render (engine, { { 0, 50, 127 } }, 0.5, rate);
        auto f = zeroCrossFreq (out.get (0, 0), 1000, 9600, rate);
        CHECK (std::abs (f - 880) < 5, "tune +12 doubles the pitch (" << f << " Hz)");
        auto l = rms (out.get (0, 0), 1000, 4800), rr = rms (out.get (0, 1), 1000, 4800);
        CHECK (std::abs (rr / l - 0.5) < 0.02, "stereo sample keeps channel balance (" << rr / l << ")");
        // pitched up one octave the 1 s sample lasts 0.5 s
        auto tail = rms (out.get (0, 0), (int) (0.49 * rate), 200);
        juce::ignoreUnused (tail);
    }

    // Note-on trigger mode: releases on note off
    {
        reset (engine);
        auto out = render (engine, { { 0, 52, 100 }, { 4800, 52, 0 } }, 0.5, rate);
        auto during = rms (out.get (0, 0), 1000, 3000);
        auto after = rms (out.get (0, 0), 4800 + 960, 4800);
        CHECK (during > 0.2 && after < 1e-4, "note-on mode stops at note off (" << during << " / " << after << ")");
    }

    // One-shot ignores note off
    {
        reset (engine);
        auto out = render (engine, { { 0, 46, 100 }, { 4800, 46, 0 } }, 0.5, rate);
        auto after = rms (out.get (0, 0), 9600, 4800);
        CHECK (after > 0.2, "one-shot keeps playing after note off (" << after << ")");
    }

    // Layered pad: both layers sound together (100 Hz + 2 kHz)
    {
        reset (engine);
        auto out = render (engine, { { 0, 54, 127 } }, 0.2, rate);
        auto level = rms (out.get (0, 0), 500, 4000);
        CHECK (level > 0.45, "velocity-mode layers play together (" << level << ")");
    }

    // Reverse: plays the 200 Hz kick backwards (fade near the end of playback is the sample start)
    {
        reset (engine);
        auto out = render (engine, { { 0, 53, 127 } }, 0.6, rate);
        auto f = zeroCrossFreq (out.get (0, 0), 1000, 9600, rate);
        CHECK (std::abs (f - 200) < 4, "reverse playback (" << f << " Hz)");
    }

    // Multi-out: route the kick to aux 3
    {
        auto copy = r.kit;
        copy.pads[0].output = 3;
        engine.setRuntime (buildRuntime (copy, &r.samples));
        reset (engine);
        auto out = render (engine, { { 0, 36, 127 } }, 0.2, rate);
        CHECK (rms (out.get (3, 0), 500, 4000) > 0.3 && rms (out.get (0, 0), 500, 4000) < 1e-6, "pad routed to aux output 3");
        install (engine, r);
    }

    // Kit snapshot swap while voices ring + no allocations on the audio thread
    {
        trackedAllocations = 0;
        std::vector<Ev> evs;
        for (int i = 0; i < 200; ++i)
            evs.push_back ({ i * 480, 36 + (i % 20), 30 + (i * 7) % 97 });
        reset (engine);
        auto out = render (engine, evs, 2.5, rate, 128, true);
        CHECK (trackedAllocations.load() == 0, "no heap allocations in process() (" << trackedAllocations.load() << ")");

        engine.setRuntime (buildRuntime (r.kit, &r.samples));
        trackedAllocations = 0;
        render (engine, { { 0, 36, 100 } }, 0.1, rate, 128, true);
        CHECK (trackedAllocations.load() == 0, "no heap allocations when swapping kits");
        engine.collectGarbage();
    }
}

//==============================================================================
static void testXpmJson()
{
    SECTION ("XPM drum program (gzip JSON, MPC 3.x)");
    auto dir = workDir.getChildFile ("JsonKit");
    writeWav (dir.getChildFile ("JsonKit_[ProgramData]/JKick.WAV"), { 150, 0.5f, 0.5 });
    writeWav (dir.getChildFile ("JsonKit_[ProgramData]/JSnare.WAV"), { 350, 0.5f, 0.5 });
    auto f = dir.getChildFile ("JsonKit.xpm");
    auto mb = makeXpmJson ("Json Kit");
    f.replaceWithData (mb.getData(), mb.getSize());

    auto r = loadFile (f);
    CHECK (r.ok, "load JSON XPM: " << r.error);
    if (! r.ok) return;
    CHECK (r.kit.name == "Json Kit", "name");
    CHECK (r.kit.pads[0].note == 36 && r.kit.pads[1].note == 38, "JSON pad note map");
    CHECK (r.kit.countSamples() == 2 && r.kit.countMissing() == 0, "JSON samples resolved");
    CHECK (r.kit.pads[2].muteGroup == 1, "JSON mute group");
    CHECK (r.kit.formatName.contains ("3.7"), "format version noted: " << r.kit.formatName);

    SamplerEngine engine;
    engine.prepare (44100.0);
    install (engine, r);
    auto out = render (engine, { { 0, 38, 127 } }, 0.3, 44100.0);
    auto freq = zeroCrossFreq (out.get (0, 0), 500, 8000, 44100.0);
    CHECK (std::abs (freq - 350) < 4, "JSON kit plays (" << freq << " Hz)");
}

//==============================================================================
static void testXpnDelete()
{
    SECTION ("Deleting programs from an XPN");
    auto xpnFile = workDir.getChildFile ("Delete Test.xpn");

    auto build = [&] (bool withBroken)
    {
        juce::ZipFile::Builder builder;
        auto add = [&] (const juce::String& path, juce::MemoryBlock mb, int compression = 9)
        {
            builder.addEntry (new juce::MemoryInputStream (mb, true), compression, path, juce::Time::getCurrentTime());
        };
        auto addText = [&] (const juce::String& path, const juce::String& text)
        {
            add (path, juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()));
        };
        addText ("Expansion.xml", "<?xml version=\"1.0\"?><expansion version=\"2.0.0.0\"><title>Delete Test</title></expansion>");
        add ("[Samples]/DKick.wav", makeWav ({ 120, 0.3f, 0.5 }));
        add ("[Samples]/DSnare.wav", makeWav ({ 330, 0.3f, 0.5 }), 0);
        add ("[Samples]/DHat.wav", makeWav ({ 900, 0.3f, 0.5 }));
        add ("[Samples]/Unused.wav", makeWav ({ 500, 0.3f, 0.5 }));
        addText ("Kits/Kit One.xpm", makeXpmXml ("Kit One", { XPad { 1, { { "DKick" } } }, XPad { 2, { { "DSnare" } } } }, { { 1, 36 }, { 2, 38 } }));
        addText ("Kits/Kit Two.xpm", makeXpmXml ("Kit Two", { XPad { 1, { { "DSnare" } } } }, { { 1, 38 } }));
        addText ("Kits/Kit Three.xpm", makeXpmXml ("Kit Three", { XPad { 1, { { "DHat" } } } }, { { 1, 42 } }));
        add ("[Previews]/Kit One.xpm.wav", makeWav ({ 200, 0.3f, 0.5 }));
        add ("__MACOSX/Kits/._Kit One.xpm", juce::MemoryBlock (16, true));
        if (withBroken)
            addText ("Kits/Broken.xpm", "<MPCVObject><Program type=\"Drum\"><Instruments><Instrument number=");
        xpnFile.deleteFile();
        juce::FileOutputStream out (xpnFile);
        builder.writeToStream (out, nullptr);
    };

    auto names = [&]
    {
        std::set<juce::String> n;
        ZipReader zip (xpnFile);
        for (auto& e : zip.getEntries())
            n.insert (e.name);
        return n;
    };

    build (false);
    auto plan = XpnEditor::makePlan (xpnFile, { "Kits/Kit One.xpm" });
    CHECK (plan.error.isEmpty(), "plan: " << plan.error);
    CHECK (plan.programFiles.contains ("[Previews]/Kit One.xpm.wav"), "the program's preview goes with it");
    CHECK (plan.orphanSamples == juce::StringArray ("[Samples]/DKick.wav"), "only the kick is orphaned (the snare is used by Kit Two): "
                                                                            << plan.orphanSamples.joinIntoString (", "));
    CHECK (plan.canDeleteOrphans() && plan.orphanBytes > 0, "orphans offered");

    auto favs = Favourites::load();
    favs.insert ("program\t" + xpnFile.getFullPathName() + "\tKits/Kit One.xpm");
    favs.insert ("program\t" + xpnFile.getFullPathName() + "\tKits/Kit Two.xpm");
    Favourites::save (favs);

    juce::String error;
    float lastProgress = 0.0f;
    CHECK (XpnEditor::apply (plan, true, error, [&] (float p) { lastProgress = p; }), "apply: " << error);
    CHECK (lastProgress > 0.99f, "progress reaches the end");
    auto left = names();
    CHECK (left.count ("Kits/Kit One.xpm") == 0 && left.count ("[Previews]/Kit One.xpm.wav") == 0
           && left.count ("[Samples]/DKick.wav") == 0 && left.count ("__MACOSX/Kits/._Kit One.xpm") == 0,
           "program, preview, orphan and macOS companion removed");
    CHECK (left.count ("Kits/Kit Two.xpm") == 1 && left.count ("[Samples]/DSnare.wav") == 1 && left.count ("[Samples]/Unused.wav") == 1,
           "the rest is kept (also samples no program used before)");
    CHECK (! xpnFile.getSiblingFile (xpnFile.getFileName() + ".kaia-tmp").exists(), "no temp file left");
    favs = Favourites::load();
    CHECK (favs.count ("program\t" + xpnFile.getFullPathName() + "\tKits/Kit One.xpm") == 0
           && favs.count ("program\t" + xpnFile.getFullPathName() + "\tKits/Kit Two.xpm") == 1, "the deleted program's favourite is gone");

    auto r = KitLoader::loadProgram ({ xpnFile, "Kits/Kit Two.xpm" });
    CHECK (r.ok && r.kit.countSamples() == 1 && r.kit.countMissing() == 0, "the remaining programs still load: " << r.error);
    auto pack = Library::scanArchive (xpnFile);
    CHECK (pack.programs.size() == 2, "rescan lists 2 programs (got " << pack.programs.size() << ")");

    // Without orphans: the sample stays
    plan = XpnEditor::makePlan (xpnFile, { "Kits/Kit Three.xpm" });
    CHECK (plan.orphanSamples == juce::StringArray ("[Samples]/DHat.wav"), "hat orphaned");
    CHECK (XpnEditor::apply (plan, false, error), "apply without orphans: " << error);
    left = names();
    CHECK (left.count ("Kits/Kit Three.xpm") == 0 && left.count ("[Samples]/DHat.wav") == 1, "program removed, its sample kept");

    // Several at once, and a program that can't be read keeps orphans from being offered
    build (true);
    plan = XpnEditor::makePlan (xpnFile, { "Kits/Kit One.xpm", "Kits/Kit Two.xpm" });
    CHECK (plan.error.isEmpty() && plan.programs.size() == 2, "two programs planned: " << plan.error);
    CHECK (plan.unreadable.contains ("Kits/Broken.xpm") && ! plan.canDeleteOrphans(), "an unreadable program: no orphans offered");
    CHECK (XpnEditor::apply (plan, true, error), "apply: " << error);
    left = names();
    CHECK (left.count ("Kits/Kit One.xpm") == 0 && left.count ("Kits/Kit Two.xpm") == 0 && left.count ("[Samples]/DKick.wav") == 1,
           "both removed, samples kept");

    plan = XpnEditor::makePlan (xpnFile, { "Kits/Nope.xpm" });
    CHECK (plan.error.isNotEmpty(), "a program that isn't there is refused");
    xpnFile.deleteFile();
}

//==============================================================================
static void testXpnRename()
{
    SECTION ("Renaming programs in an XPN");
    auto xpnFile = workDir.getChildFile ("Rename Test.xpn");
    auto pack = xpnFile.getFullPathName();
    auto jsonKit = makeXpmJson ("Json Kit");
    {
        juce::ZipFile::Builder builder;
        auto add = [&] (const juce::String& path, const juce::MemoryBlock& mb, int compression = 9)
        {
            builder.addEntry (new juce::MemoryInputStream (mb, true), compression, path, juce::Time::getCurrentTime());
        };
        auto addText = [&] (const juce::String& path, const juce::String& text)
        {
            add (path, juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()));
        };
        addText ("Kits/Kit One.xpm", makeXpmXml ("Kit One", { XPad { 1, { { "RKick" } } } }, { { 1, 36 } }));
        addText ("Kits/Kit Two.xpm", makeXpmXml ("Kit Two", { XPad { 1, { { "RSnare" } } } }, { { 1, 38 } }));
        add ("Json Kit.xpm", jsonKit);
        add ("Json Kit_[ProgramData]/JKick.WAV", makeWav ({ 150, 0.3f, 0.5 }));
        add ("Json Kit_[ProgramData]/JSnare.WAV", makeWav ({ 350, 0.3f, 0.5 }), 0);
        add ("[Previews]/Kit One.xpm.wav", makeWav ({ 200, 0.3f, 0.5 }));
        add ("[Samples]/RKick.wav", makeWav ({ 120, 0.3f, 0.5 }));
        add ("[Samples]/RSnare.wav", makeWav ({ 330, 0.3f, 0.5 }), 0);
        add ("__MACOSX/Kits/._Kit One.xpm", juce::MemoryBlock (16, true));
        addText ("Broken.xpm", "<MPCVObject><Program type=\"Drum\"><Instruments><Instrument number=");
        xpnFile.deleteFile();
        juce::FileOutputStream out (xpnFile);
        builder.writeToStream (out, nullptr);
    }

    auto contents = [&]
    {
        std::map<juce::String, juce::MemoryBlock> c;
        ZipReader zip (xpnFile);
        for (int i = 0; i < (int) zip.getEntries().size(); ++i)
        {
            juce::String err;
            CHECK (zip.readEntry (i, c[zip.getEntries()[(size_t) i].name], err), "every entry reads: " << err);
        }
        return c;
    };
    auto before = contents();
    auto favs = Favourites::load();
    favs.insert ("program\t" + pack + "\tKits/Kit One.xpm");
    Favourites::save (favs);

    // XML program: entry, inner name, preview, macOS companion and favourite; characters that need escaping
    juce::String entry, error;
    float lastProgress = 0.0f;
    auto umlaut = juce::String (juce::CharPointer_UTF8 ("K\xc3\xbc" "che & Bad 1.5"));
    CHECK (XpnEditor::renameProgram (xpnFile, "Kits/Kit One.xpm", " " + umlaut + " ", entry, error, [&] (float p) { lastProgress = p; }), "rename: " << error);
    CHECK (entry == "Kits/" + umlaut + ".xpm", "the new entry: " << entry);
    CHECK (std::abs (lastProgress - 1.0f) < 0.001f, "progress ends at 1 (" << lastProgress << ")");
    auto after = contents();
    CHECK (after.size() == before.size(), "as many entries as before");
    CHECK (after.count (entry) == 1 && after.count ("[Previews]/" + umlaut + ".xpm.wav") == 1
           && after.count ("__MACOSX/Kits/._" + umlaut + ".xpm") == 1 && after.count ("Kits/Kit One.xpm") == 0, "program, preview and companion renamed");
    int same = 0;
    for (auto& [name, data] : before)
        same += after.count (name) > 0 && after[name] == data ? 1 : 0;
    CHECK (same == (int) before.size() - 3, "everything else is as it was");
    CHECK (after["[Previews]/" + umlaut + ".xpm.wav"] == before["[Previews]/Kit One.xpm.wav"], "the preview's audio is unchanged");
    auto r = KitLoader::loadProgram ({ xpnFile, entry });
    CHECK (r.ok && r.kit.name == umlaut && r.kit.countSamples() == 1 && r.kit.countMissing() == 0, "loads with its new name: " << r.kit.name << r.error);
    favs = Favourites::load();
    CHECK (favs.count ("program\t" + pack + "\t" + entry) == 1 && favs.count ("program\t" + pack + "\tKits/Kit One.xpm") == 0, "the favourite follows");
    CHECK (! xpnFile.getSiblingFile (xpnFile.getFileName() + ".kaia-tmp").exists(), "no temp file left");
    juce::ZipFile other (xpnFile);
    std::unique_ptr<juce::InputStream> stream (other.createStreamForEntry (other.getIndexOfFileName (entry)));
    CHECK (stream != nullptr && stream->readEntireStreamAsString().contains ("&amp; Bad 1.5</ProgramName>"), "another zip reader reads it too");

    // JSON program: the sample folder goes along, and a kit saved with the old paths still finds its samples
    auto saved = KitLoader::loadProgram ({ xpnFile, "Json Kit.xpm" });
    CHECK (saved.ok && saved.kit.countMissing() == 0, "JSON kit loads");
    CHECK (XpnEditor::renameProgram (xpnFile, "Json Kit.xpm", "Say 5", entry, error), "rename JSON: " << error);
    r = KitLoader::loadProgram ({ xpnFile, "Say 5.xpm" });
    CHECK (r.ok && r.kit.name == "Say 5" && r.kit.countSamples() == 2 && r.kit.countMissing() == 0, "JSON kit has its new name: " << r.kit.name << r.error);
    CHECK (contents().count ("Say 5_[ProgramData]/JKick.WAV") == 1 && contents().count ("Json Kit_[ProgramData]/JKick.WAV") == 0, "sample folder renamed");
    auto reloaded = KitLoader::reloadKit (saved.kit);
    CHECK (reloaded.ok && reloaded.kit.countSamples() == 2 && reloaded.kit.countMissing() == 0, "a saved kit finds the moved samples");

    // Only the letter case, a program that can't be read, and what is refused
    CHECK (XpnEditor::renameProgram (xpnFile, "Kits/Kit Two.xpm", "KIT two", entry, error) && entry == "Kits/KIT two.xpm", "change of case: " << error);
    CHECK (XpnEditor::renameProgram (xpnFile, "Broken.xpm", "Still Broken", entry, error), "an unreadable program is renamed: " << error);
    CHECK (contents()["Still Broken.xpm"] == before["Broken.xpm"], "...with its contents untouched");
    auto size = xpnFile.getSize();
    CHECK (! XpnEditor::renameProgram (xpnFile, "Kits/KIT two.xpm", umlaut.toUpperCase(), entry, error) && error.contains ("already"), "a taken name is refused");
    for (auto* bad : { "", "  ", "a/b", "a\\b", "a:b", ".hidden", "dot." })
        CHECK (! XpnEditor::renameProgram (xpnFile, "Kits/KIT two.xpm", bad, entry, error) && error.isNotEmpty(), "refused: \"" << bad << "\"");
    CHECK (! XpnEditor::renameProgram (xpnFile, "Kits/Nope.xpm", "Yes", entry, error), "a program that isn't there is refused");
    CHECK (xpnFile.getSize() == size, "a refused rename changes nothing");
    xpnFile.deleteFile();

    // The names inside PGM programs: 16 characters, only that field changes
    for (int type : { 4, 0 })
    {
        juce::MemoryBlock pgm (8192, true);
        auto* d = static_cast<char*> (pgm.getData());
        d[0] = 7;
        d[1] = (char) type;
        d[2] = (char) (type == 4 ? 1 : 0);
        auto at = (size_t) (type == 4 ? 4 + 17 + 2 : 2 + 128 * 17 + 128 * 4);
        std::memcpy (d + at, "OLD NAME        ", 16);
        juce::MemoryBlock out;
        CHECK (withProgramName (pgm, true, "OLD NAME", "A rather long new name", false, out), "PGM renamed");
        CHECK (std::memcmp (static_cast<char*> (out.getData()) + at, "A rather long ne", 16) == 0, "PGM name in place");
        std::memcpy (static_cast<char*> (out.getData()) + at, "OLD NAME        ", 16);
        CHECK (out == pgm, "nothing else in the PGM changed");
    }
}

//==============================================================================
static void testXpn()
{
    SECTION ("XPN expansion (zip)");
    auto xpnFile = workDir.getChildFile ("Test Expansion.xpn");

    juce::ZipFile::Builder builder;
    std::vector<std::unique_ptr<juce::MemoryBlock>> keep;
    auto add = [&] (const juce::String& path, juce::MemoryBlock mb, int compression = 9)
    {
        auto* stream = new juce::MemoryInputStream (mb, true);
        builder.addEntry (stream, compression, path, juce::Time::getCurrentTime());
    };

    const juce::String expansionXml ("<?xml version=\"1.0\"?><expansion version=\"2.0.0.0\"><title>Test Expansion</title>"
                                     "<manufacturer>Kaia Tests</manufacturer><img>Cover.png</img></expansion>");
    add ("Expansion.xml", juce::MemoryBlock (expansionXml.toRawUTF8(), expansionXml.getNumBytesAsUTF8()));
    add ("[Samples]/XKick.wav", makeWav ({ 120, 0.5f, 0.5 }));
    add ("[Samples]/XSnare.wav", makeWav ({ 330, 0.5f, 0.5 }), 0);   // stored, not deflated
    std::vector<XPad> pads { XPad { 1, { { "XKick" } } }, XPad { 2, { { "XSnare" } } } };
    add ("Kits/Kit One.xpm", juce::MemoryBlock (makeXpmXml ("Kit One", pads, { { 1, 36 }, { 2, 38 } }).toRawUTF8(),
                                                 makeXpmXml ("Kit One", pads, { { 1, 36 }, { 2, 38 } }).getNumBytesAsUTF8()));
    add ("Kits/Kit Two.xpm", juce::MemoryBlock (makeXpmXml ("Kit Two", { XPad { 1, { { "XSnare" } } } }, { { 1, 40 } }).toRawUTF8(),
                                                 makeXpmXml ("Kit Two", { XPad { 1, { { "XSnare" } } } }, { { 1, 40 } }).getNumBytesAsUTF8()));
    add ("__MACOSX/Kits/._Kit One.xpm", juce::MemoryBlock (16, true));
    add ("Cover.png", juce::MemoryBlock ("cover bytes", 11));
    add ("other.jpg", juce::MemoryBlock ("other", 5));

    xpnFile.deleteFile();
    {
        juce::FileOutputStream out (xpnFile);
        builder.writeToStream (out, nullptr);
    }

    PackInfo info;
    juce::String error;
    auto list = KitLoader::listPrograms (xpnFile, &info, error);
    CHECK (list.size() == 2, "two programs listed (got " << (int) list.size() << ") " << error);
    CHECK (info.title == "Test Expansion" && info.manufacturer == "Kaia Tests", "expansion info: " << info.title);
    if (list.size() != 2) return;
    CHECK (list[0].name == "Kit One" && list[0].location.inArchive(), "program inside archive");
    {
        juce::MemoryBlock cover;
        CHECK (KitLoader::readPackArtwork (xpnFile, cover) && cover == juce::MemoryBlock ("cover bytes", 11), "cover art named by Expansion.xml");
        auto folder = workDir.getChildFile ("Cover Folder");
        folder.createDirectory();
        folder.getChildFile ("a.png").replaceWithText ("a");
        folder.getChildFile ("Folder.jpg").replaceWithText ("folder art");
        CHECK (KitLoader::readPackArtwork (folder, cover) && cover.toString() == "folder art", "folder pack: folder.jpg preferred");
        folder.deleteRecursively();
    }

    auto r = KitLoader::loadProgram (list[0].location);
    CHECK (r.ok, "load program from XPN: " << r.error);
    CHECK (r.kit.countSamples() == 2 && r.kit.countMissing() == 0, "XPN samples resolved inside the archive");
    CHECK (r.kit.pads[0].layers[0].sample.isInArchive(), "sample ref points into the archive");

    SamplerEngine engine;
    engine.prepare (44100.0);
    install (engine, r);
    auto out = render (engine, { { 0, 36, 127 }, { 22050, 38, 127 } }, 1.0, 44100.0);
    CHECK (std::abs (zeroCrossFreq (out.get (0, 0), 500, 8000, 44100.0) - 120) < 3, "deflated sample plays");
    CHECK (std::abs (zeroCrossFreq (out.get (0, 0), 22550, 8000, 44100.0) - 330) < 3, "stored sample plays");

    // State round trip: kit XML -> kit -> reload from archive
    auto xml = r.kit.toXml();
    auto restored = KitLoader::reloadKit (Kit::fromXml (*xml));
    CHECK (restored.ok && restored.kit.countSamples() == 2, "kit restored from saved state");
    CHECK (restored.kit.pads[1].note == 38 && restored.kit.name == "Kit One", "restored settings");

    // Not a zip
    auto bogus = workDir.getChildFile ("Bogus.xpn");
    bogus.replaceWithText ("this is not a zip file");
    auto bl = KitLoader::listPrograms (bogus, nullptr, error);
    CHECK (bl.empty() && error.isNotEmpty(), "non-zip XPN reports an error: " << error);

    {
        // Directory entry claiming ~1.9 GB for a small stored sample (found by the fuzzer: it was
        // allocated before reading). Must fail without allocating.
        juce::MemoryBlock zipBytes;
        xpnFile.loadFileAsData (zipBytes);
        auto* z = static_cast<juce::uint8*> (zipBytes.getData());
        bool patched = false;
        for (size_t i = 0; i + 46 < zipBytes.getSize(); ++i)
        {
            if (z[i] != 'P' || z[i + 1] != 'K' || z[i + 2] != 1 || z[i + 3] != 2)
                continue;
            auto nameLen = (size_t) (z[i + 28] | (z[i + 29] << 8));
            if (juce::String::fromUTF8 (reinterpret_cast<const char*> (z + i + 46), (int) nameLen) == "[Samples]/XSnare.wav")
            {
                const juce::uint8 huge[4] { 0x00, 0x00, 0x00, 0x70 };
                std::memcpy (z + i + 24, huge, 4);
                patched = true;
            }
        }
        auto damaged = workDir.getChildFile ("Damaged.xpn");
        damaged.replaceWithData (zipBytes.getData(), zipBytes.getSize());
        ZipReader zip (damaged);
        juce::MemoryBlock out;
        juce::String err;
        auto idx = zip.indexOf ("[Samples]/XSnare.wav");
        CHECK (patched && idx >= 0 && ! zip.readEntry (idx, out, err) && err.contains ("Damaged") && out.getSize() == 0,
               "zip entry with an impossible size refused before allocating: " << err);
        damaged.deleteFile();
    }
}

//==============================================================================
static void testPgm1000()
{
    SECTION ("MPC1000/2500 PGM");
    auto dir = workDir.getChildFile ("Pgm1000");
    writeWav (dir.getChildFile ("BD_SOFT.WAV"), { 90, 0.5f, 0.4 });
    writeWav (dir.getChildFile ("BD_HARD.WAV"), { 180, 0.5f, 0.4 });
    writeWav (dir.getChildFile ("SN_1.wav"), { 270, 0.5f, 0.4 });
    writeWav (dir.getChildFile ("OH.WAV"), { 900, 0.5f, 2.0 });
    writeWav (dir.getChildFile ("CH.WAV"), { 1800, 0.5f, 0.2 });

    auto pgm = makePgm1000 ({ { 0, 0, "BD_SOFT", 0, 70, 0 }, { 0, 1, "BD_HARD", 71, 127, 0 },
                              { 1, 0, "SN_1", 0, 127, 1200 },
                              { 6, 0, "OH", 0, 127, 0 }, { 7, 0, "CH", 0, 127, 0 } },
                            { { 0, 36 }, { 1, 38 }, { 6, 46 }, { 7, 42 } }, 6);
    auto f = dir.getChildFile ("KIT1000.PGM");
    f.replaceWithData (pgm.getData(), pgm.getSize());

    auto r = loadFile (f);
    CHECK (r.ok, "load MPC1000 PGM: " << r.error);
    if (! r.ok) return;
    CHECK (r.kit.formatName.contains ("MPC1000"), "format " << r.kit.formatName);
    CHECK (r.kit.pads[0].note == 36 && r.kit.pads[0].layers.size() == 2, "pad 1 with two velocity samples");
    CHECK (r.kit.pads[1].layers[0].tuneSemis == 12.0f, "tuning in cents");
    CHECK (r.kit.pads[6].muteGroup == 1 && r.kit.pads[7].muteGroup == 1, "mute group");
    CHECK (r.kit.countMissing() == 0 && r.kit.countSamples() == 5, "samples found (case-insensitive extension)");

    SamplerEngine engine;
    engine.prepare (44100.0);
    install (engine, r);
    auto out = render (engine, { { 0, 36, 50 }, { 22050, 36, 110 }, { 44100, 38, 100 }, { 66150, 46, 100 }, { 70000, 42, 100 } }, 2.5, 44100.0);
    CHECK (std::abs (zeroCrossFreq (out.get (0, 0), 500, 8000, 44100.0) - 90) < 3, "soft sample at low velocity");
    CHECK (std::abs (zeroCrossFreq (out.get (0, 0), 22550, 8000, 44100.0) - 180) < 3, "hard sample at high velocity");
    CHECK (std::abs (zeroCrossFreq (out.get (0, 0), 44600, 8000, 44100.0) - 540) < 6, "+12 semitones");
    CHECK (rms (out.get (0, 0), 70000 + 10000, 20000) < 1e-4, "hats choke each other");
}

static void testPgm2000()
{
    SECTION ("MPC2000XL PGM + SND");
    auto dir = workDir.getChildFile ("Pgm2000");
    dir.createDirectory();
    auto write = [&] (const juce::String& file, const juce::MemoryBlock& mb) { dir.getChildFile (file).replaceWithData (mb.getData(), mb.getSize()); };
    write ("KICK1.SND", makeSnd2000 ("KICK1", { 110, 0.5f, 0.5 }));
    write ("SNARE1.SND", makeSnd2000 ("SNARE1", { 220, 0.5f, 0.5 }, 120));   // +12 semitones in the sound itself
    write ("SNARE2.SND", makeSnd2000 ("SNARE2", { 660, 0.5f, 0.5 }));
    write ("HAT.WAV", makeWav ({ 1500, 0.5f, 0.3 }));

    // notes: 36 kick (sound 0), 38 snare (sound 1) velocity-switching to note 40 (sound 2), 42 hat (wav)
    auto pgm = makePgm2000 ({ "KICK1", "SNARE1", "SNARE2", "HAT" }, { { 36, 0 }, { 38, 1 }, { 40, 2 }, { 42, 3 } },
                            { { 0, 36 }, { 1, 38 }, { 2, 42 } }, 38, 40);
    write ("TESTPGM.PGM", pgm);

    auto r = loadFile (dir.getChildFile ("TESTPGM.PGM"));
    CHECK (r.ok, "load MPC2000XL PGM: " << r.error);
    if (! r.ok) return;
    CHECK (r.kit.name == "TESTPGM", "program name '" << r.kit.name << "'");
    CHECK (r.kit.pads[0].note == 36 && r.kit.pads[1].note == 38 && r.kit.pads[2].note == 42, "pad to note map");
    CHECK (r.kit.pads[1].layers.size() == 2, "velocity switch becomes two layers");
    CHECK (r.kit.countMissing() == 0, "SND and WAV samples found");
    // Note 40 has a sound but no pad: it must still play from MIDI
    CHECK (padWithNote (r.kit, 40) != nullptr, "unmapped note with a sound gets a pad");

    SamplerEngine engine;
    engine.prepare (44100.0);
    install (engine, r);
    auto out = render (engine, { { 0, 36, 100 }, { 22050, 38, 50 }, { 44100, 38, 100 } }, 1.5, 44100.0);
    CHECK (std::abs (zeroCrossFreq (out.get (0, 0), 500, 8000, 44100.0) - 110) < 3, "SND sample plays");
    CHECK (std::abs (zeroCrossFreq (out.get (0, 0), 22550, 8000, 44100.0) - 440) < 5, "SND header tuning applied");
    CHECK (std::abs (zeroCrossFreq (out.get (0, 0), 44600, 8000, 44100.0) - 660) < 6, "velocity switch to the other note's sound");
}

static void testPgm3000()
{
    SECTION ("MPC3000 PGM + SND");
    auto dir = workDir.getChildFile ("Pgm3000");
    dir.createDirectory();
    auto snd = makeSnd3000 ("BD3000", { 130, 0.5f, 0.4 });
    dir.getChildFile ("BD3000.SND").replaceWithData (snd.getData(), snd.getSize());
    auto pgm = makePgm3000 ({ "BD3000" }, { { 37, 0 } });
    dir.getChildFile ("PGM3000.PGM").replaceWithData (pgm.getData(), pgm.getSize());

    auto r = loadFile (dir.getChildFile ("PGM3000.PGM"));
    CHECK (r.ok, "load MPC3000 PGM: " << r.error);
    if (! r.ok) return;
    CHECK (r.kit.formatName.contains ("3000"), "format");
    auto* pad = padWithNote (r.kit, 37);
    CHECK (pad != nullptr && pad->layers.size() == 1 && ! pad->layers[0].missing, "MPC3000 note 37 has its sound");

    SamplerEngine engine;
    engine.prepare (48000.0);
    install (engine, r);
    auto out = render (engine, { { 0, 37, 127 } }, 0.3, 48000.0);
    CHECK (std::abs (zeroCrossFreq (out.get (0, 0), 500, 8000, 48000.0) - 130) < 3, "MPC3000 SND plays at 44.1k in a 48k session");
}

//==============================================================================
static void testUpdateCheck()
{
    SECTION ("update check");
    CHECK (Update::versionLine ("1.0.0", 0, "local") == juce::String::fromUTF8 ("Version 1.0.0 \xc2\xb7 Local build"), "local line");
    CHECK (Update::versionLine ("1.0.0", 80, "dev") == juce::String::fromUTF8 ("Version 1.0.0 \xc2\xb7 Build 80 \xc2\xb7 Dev"), "dev line");
    CHECK (Update::versionLine ("1.0.0", 80, "release") == juce::String::fromUTF8 ("Version 1.0.0 \xc2\xb7 Build 80"), "release line");
    CHECK (! Update::parse ("nonsense") && ! Update::parse ("{\"version\":\"<x>\",\"build\":3}"), "bad build.json");
    auto p = Update::parse ("{\"version\":\"1.0.0\",\"build\":81,\"channel\":\"dev\"}");
    CHECK (p && p->build == 81, "build.json read");
    CHECK (Update::isNewer (*p, 80, "1.0.0") && ! Update::isNewer (*p, 81, "1.0.0") && ! Update::isNewer (*p, 90, "1.0.0"),
           "only later builds");
    CHECK (! Update::isNewer (*p, 0, "1.0.0") && Update::isNewer (*p, 0, "0.9.0"), "local builds go by version");

    juce::PropertiesFile::Options o;
    juce::PropertiesFile s (workDir.getChildFile ("update-check.settings"), o);
    CHECK (Update::enabled (s) == (Update::build() > 0), "off by default in local builds");
    CHECK (! Update::takeTurn (s, 1000000) || Update::build() > 0, "no check while off");
    Update::setEnabled (s, true);
    Update::setDevChannel (s, false);
    CHECK (Update::takeTurn (s, 2000000) && ! Update::takeTurn (s, 2000100) && Update::takeTurn (s, 2100000), "once a day");
    CHECK (Update::jsonUrl (s).endsWith ("/releases/latest/download/build.json"), "release address");
    Update::store (s, false, *p);
    CHECK (Update::notice (s, 80, "1.0.0") == "Kaia 1.0.0 build 81 is out", "notice");
    CHECK (Update::notice (s, 81, "1.0.0").isEmpty(), "nothing for the same build");
    Update::dismiss (s);
    CHECK (Update::notice (s, 80, "1.0.0").isEmpty(), "dismissed");
    CHECK (Update::status (s, Update::Asked::no, 80, "1.0.0").newer, "a closed notice's build can still be opened");
    CHECK (Update::status (s, Update::Asked::checking, 80, "1.0.0").line.startsWith ("Checking"), "checking");
    CHECK (Update::status (s, Update::Asked::failed, 80, "1.0.0").line == "No answer, or no build there yet", "failed");
    CHECK (Update::status (s, Update::Asked::answered, 81, "1.0.0").line == "You have the latest build", "latest");
    CHECK (Update::status (s, Update::Asked::answered, 0, "1.0.0").line == "The latest is build 81", "local build");
    Update::setEnabled (s, false);
    CHECK (Update::status (s, Update::Asked::no, 81, "1.0.0").line == "Only when you ask", "off");
    Update::setDevChannel (s, true);
    CHECK (Update::pageUrl (s).endsWith ("/releases/tag/dev"), "dev page");
}

static void testKeygroup()
{
    SECTION ("XPM keygroup program");
    auto dir = workDir.getChildFile ("Keys");
    writeWav (dir.getChildFile ("Piano C3.wav"), { 261.63, 0.5f, 1.0 });
    writeWav (dir.getChildFile ("Piano C4.wav"), { 523.25, 0.5f, 1.0 });
    // Root notes: XPM stores MIDI note + 1
    auto xml = makeXpmXml ("Keys", { XPad { 1, { { "Piano C3" } } }, XPad { 2, { { "Piano C4" } } } }, {}, true);
    xml = xml.replace ("<RootNote>0</RootNote>\n            <KeyTrack>False</KeyTrack>\n            <SampleName>Piano C3",
                       "<RootNote>61</RootNote>\n            <KeyTrack>True</KeyTrack>\n            <SampleName>Piano C3")
             .replace ("<RootNote>0</RootNote>\n            <KeyTrack>False</KeyTrack>\n            <SampleName>Piano C4",
                       "<RootNote>73</RootNote>\n            <KeyTrack>True</KeyTrack>\n            <SampleName>Piano C4");
    dir.getChildFile ("Keys.xpm").replaceWithText (xml);

    auto r = loadFile (dir.getChildFile ("Keys.xpm"));
    CHECK (r.ok, "load keygroup: " << r.error);
    if (! r.ok) return;
    CHECK (r.kit.isKeygroupProgram && r.kit.pads.size() == 2, "two keygroups");
    CHECK (r.kit.pads[0].noteLow == 48 && r.kit.pads[0].noteHigh == 59, "key range");
    CHECK (r.kit.pads[0].layers[0].rootNote == 60, "root note decoded (+1 offset)");

    SamplerEngine engine;
    engine.prepare (44100.0);
    install (engine, r);
    // note 55 (G2) in keygroup 1 -> 261.63 * 2^(-5/12) = 196.0 Hz ; note 67 in keygroup 2 -> 523.25*2^(-5/12) = 392 Hz
    auto out = render (engine, { { 0, 55, 100 }, { 0, 55, 0 } , { 22050, 67, 100 } }, 1.0, 44100.0);
    auto f2 = zeroCrossFreq (out.get (0, 0), 22550, 8000, 44100.0);
    CHECK (std::abs (f2 - 392.0) < 4, "keygroup transposes from the root note (" << f2 << " Hz)");
}

//==============================================================================
static void testFolderAndEdgeCases()
{
    SECTION ("Folder kit, listing and edge cases");
    {
        // Invalid UTF-8 that JUCE's own check accepts (C4 3E); JUCE's XML parser then read past
        // the end of the string (found by the fuzzer). bytesToText must fall back to Latin-1.
        CHECK (isValidUtf8 ("caf\xc3\xa9", 5) && ! isValidUtf8 ("\xc4>", 2) && ! isValidUtf8 ("\xc0\xaf", 2)
               && ! isValidUtf8 ("\xed\xa0\x80", 3) && ! isValidUtf8 ("\xf4\x90\x80\x80", 4) && ! isValidUtf8 ("\xe2\x82", 2),
               "strict UTF-8 check");
        juce::MemoryBlock bad ("<C><n></\xc4>", 10);
        CHECK (bytesToText (bad) == juce::String (juce::CharPointer_UTF8 ("<C><n></\xc3\x84>")), "invalid UTF-8 read as Latin-1");
        Kit k;
        juce::StringArray w;
        juce::String err;
        parseXpm (bad, k, w, err);   // must not read out of bounds (checked under ASan by the fuzzer)
    }
    auto dir = workDir.getChildFile ("LooseSamples");
    for (int i = 1; i <= 20; ++i)
        writeWav (dir.getChildFile ("Hit " + juce::String (i) + ".wav"), { 100.0 + i * 10, 0.3f, 0.1 });

    juce::Array<juce::File> files;
    for (const auto& e : juce::RangedDirectoryIterator (dir, false, "*.wav"))
        files.add (e.getFile());
    auto kit = KitLoader::kitFromAudioFiles (files, "Loose");
    CHECK (kit.pads[0].layers.size() == 1 && kit.pads[0].layers[0].name == "Hit 1", "natural sort: Hit 1 first");
    CHECK (kit.pads[1].layers[0].name == "Hit 2", "natural sort: Hit 2 second (not Hit 10)");

    {
        // WAV whose smpl chunk claims ~1.7 GB in a small file (found by the fuzzer: JUCE allocated
        // it and expanded millions of loop entries). Refused quickly; a slightly cut-off trailing
        // chunk still loads.
        auto wav = makeWav ({ 220, 0.5f, 0.02 });
        auto withChunk = [&] (juce::uint32 claimed, int actual)
        {
            juce::MemoryOutputStream o;
            o.write (wav.getData(), wav.getSize());
            o.write ("smpl", 4);
            o.writeInt ((int) claimed);
            for (int i = 0; i < actual; ++i)
                o.writeByte (i < 32 ? 0 : (char) 0xff);   // numSampleLoops etc. at offset 28
            auto mb = o.getMemoryBlock();
            auto riffSize = (juce::uint32) mb.getSize() - 8;
            std::memcpy (mb.begin() + 4, &riffSize, 4);
            return mb;
        };
        auto bad = dir.getChildFile ("bad smpl.wav");
        auto huge = withChunk (0x674f003c, 64);
        bad.replaceWithData (huge.getData(), huge.getSize());
        auto start = juce::Time::getMillisecondCounterHiRes();
        juce::String err;
        auto sd = loadSample ({ bad.getFullPathName(), {} }, err);
        CHECK (sd == nullptr && err.contains ("damaged"), "WAV with an oversized smpl chunk refused: " << err);
        CHECK (juce::Time::getMillisecondCounterHiRes() - start < 1000, "... and quickly");

        auto cut = dir.getChildFile ("cut smpl.wav");
        auto shortChunk = withChunk (60, 40);
        cut.replaceWithData (shortChunk.getData(), shortChunk.getSize());
        err = {};
        CHECK (loadSample ({ cut.getFullPathName(), {} }, err) != nullptr, "WAV with a slightly cut-off chunk still loads: " << err);
        bad.deleteFile();
        cut.deleteFile();
    }
    CHECK (kit.pads[19].layers.size() == 1 && kit.pads[20].layers.empty(), "20 samples on 20 pads");

    // Program listing in a folder
    juce::String error;
    auto progs = KitLoader::listPrograms (workDir, nullptr, error);
    int xpm = 0, pgm = 0, xpn = 0;
    for (auto& p : progs)
    {
        if (p.isArchive) ++xpn;
        else if (p.location.file.hasFileExtension ("xpm")) ++xpm;
        else ++pgm;
    }
    CHECK (xpm >= 3 && pgm >= 3 && xpn >= 1, "folder listing finds programs and expansions (" << xpm << "/" << pgm << "/" << xpn << ")");

    // Garbage input never crashes
    juce::Random rnd (1234);
    for (int i = 0; i < 300; ++i)
    {
        juce::MemoryBlock junk ((size_t) rnd.nextInt (12000), false);
        for (size_t b = 0; b < junk.getSize(); ++b)
            static_cast<juce::uint8*> (junk.getData())[b] = (juce::uint8) rnd.nextInt (256);
        if (i % 3 == 0 && junk.getSize() > 2) { static_cast<juce::uint8*> (junk.getData())[0] = 0x07; static_cast<juce::uint8*> (junk.getData())[1] = 0x04; }
        if (i % 3 == 1 && junk.getSize() > 20) std::memcpy (junk.getData(), "\x04\x2A\0\0MPC1000 PGM 1.00", 20);
        Kit k;
        juce::StringArray w;
        juce::String e;
        parsePgm (junk, k, w, e);
        parseXpm (junk, k, w, e);
        SampleData sd;
        if (junk.getSize() > 2) { static_cast<juce::uint8*> (junk.getData())[0] = 0x01; static_cast<juce::uint8*> (junk.getData())[1] = (i & 1) ? 0x04 : 0x02; }
        decodeMpcSnd (junk.getData(), junk.getSize(), sd, e);
    }
    CHECK (true, "fuzzed parsers survived");

    // Truncated XML
    Kit k;
    juce::StringArray w;
    juce::String e;
    auto partial = makeXpmXml ("X", { XPad { 1, { { "a" } } } }, {}).substring (0, 900);
    CHECK (! parseXpm (juce::MemoryBlock (partial.toRawUTF8(), (size_t) partial.getNumBytesAsUTF8()), k, w, e), "truncated XPM rejected: " << e);
}

//==============================================================================
static void testPerformance()
{
    SECTION ("Performance");
    auto dir = workDir.getChildFile ("XmlKit");
    auto r = loadFile (dir.getChildFile ("Test Kit.xpm"));
    if (! r.ok) return;

    SamplerEngine engine;
    const double rate = 48000.0;
    engine.prepare (rate);
    install (engine, r);

    // A busy pattern: 16th notes on 6 pads at 180 BPM with long open hats -> ~40-60 voices, all resampled
    std::vector<Ev> evs;
    const int notes[] = { 36, 38, 46, 50, 54, 53 };
    for (int i = 0; i < 2000; ++i)
        for (auto n : notes)
            evs.push_back ({ i * (int) (rate * 60.0 / 180.0 / 4.0), n, 60 + (i * 13) % 67 });

    const double seconds = 20.0;
    auto t0 = std::chrono::steady_clock::now();
    auto out = render (engine, evs, seconds, rate, 256);
    auto t1 = std::chrono::steady_clock::now();
    {
        // measure typical polyphony of this pattern
        reset (engine);
        int maxVoices = 0;
        double sum = 0;
        int blocks = 0;
        juce::MidiBuffer midi;
        std::vector<float> l (256), r (256);
        OutputBus outs[SamplerEngine::kNumOutputs];
        for (auto& o : outs) o = { l.data(), r.data() };
        for (int pos = 0; pos < (int) (4 * rate); pos += 256, ++blocks)
        {
            midi.clear();
            for (auto& e : evs)
                if (e.sample >= pos && e.sample < pos + 256)
                    midi.addEvent (juce::MidiMessage::noteOn (1, e.note, (juce::uint8) e.vel), e.sample - pos);
            engine.process (outs, 256, midi);
            maxVoices = juce::jmax (maxVoices, engine.getActiveVoiceCount());
            sum += engine.getActiveVoiceCount();
        }
        std::cout << "  polyphony: average " << juce::String (sum / blocks, 1) << " voices, peak " << maxVoices << "\n";
    }
    auto elapsed = std::chrono::duration<double> (t1 - t0).count();
    auto load = elapsed / seconds * 100.0;
    std::cout << "  rendered " << seconds << " s of busy drums in " << juce::String (elapsed, 3) << " s = "
              << juce::String (load, 2) << "% of one core\n";
    CHECK (load < 15.0, "engine is cheap (" << load << "% of a core)");

    float peak = 0;
    for (int i = 0; i < out.numSamples; ++i)
        peak = juce::jmax (peak, std::abs (out.get (0, 0)[i]));
    CHECK (std::isfinite (peak) && peak > 0.1f, "output is finite and non-silent");
}

//==============================================================================
static void testRealFiles (const juce::File& root)
{
    SECTION ("Real MPC files from open-source projects");
    if (! root.isDirectory())
    {
        std::cout << "  (skipped: no --real-data folder)\n";
        return;
    }

    // MPC1000 program written by an MPC (mpcmaid test data). Samples are not included.
    {
        juce::MemoryBlock mb;
        auto f = root.getChildFile ("mpcmaid/test.pgm");
        if (f.loadFileAsData (mb))
        {
            Kit k;
            juce::StringArray w;
            juce::String e;
            CHECK (parsePgm (mb, k, w, e), "mpcmaid test.pgm parses: " << e);
            CHECK (k.pads[0].layers.size() == 4 && k.pads[0].layers[0].name == "1KSN_001", "pad 1 sample names");
            CHECK (k.pads[0].note == 37 && k.pads[1].note == 36 && k.pads[2].note == 42, "MPC1000 default notes");
            CHECK (k.pads[0].layers[1].velLow == 2 && k.pads[0].layers[1].velHigh == 3, "velocity range bytes");
            CHECK (std::abs (k.pads[0].layers[3].tuneSemis - 0.04f) < 1e-4, "tuning");
        }
    }

    // MPC2000XL demo kits with their SND files (vmpc2000xl demo data)
    for (auto name : { "vmpc/TEST1/BASIC_KIT.PGM", "vmpc/TEST2/FRUTZLE.PGM" })
    {
        auto f = root.getChildFile (name);
        if (! f.existsAsFile())
            continue;
        auto r = loadFile (f);
        CHECK (r.ok, juce::String (name) << " loads: " << r.error);
        std::cout << "  " << name << ": \"" << r.kit.name << "\", " << r.kit.countSamples() << " samples, "
                  << r.kit.countMissing() << " missing, " << r.warnings.joinIntoString ("; ") << "\n";
        CHECK (r.kit.countSamples() > 0 && r.kit.countMissing() == 0, juce::String (name) << " all sounds found");

        SamplerEngine engine;
        engine.prepare (44100.0);
        install (engine, r);
        std::vector<Ev> evs;
        int t = 0;
        for (auto& p : r.kit.pads)
            if (! p.layers.empty())
            {
                evs.push_back ({ t, p.note, 110 });
                t += 11025;
            }
        auto out = render (engine, evs, t / 44100.0 + 1.0, 44100.0);
        int silentHits = 0;
        for (auto& e : evs)
            if (rms (out.get (0, 0), e.sample, 2048) + rms (out.get (0, 1), e.sample, 2048) < 1e-4)
                ++silentHits;
        CHECK (silentHits == 0, juce::String (name) << ": every pad makes sound (" << silentHits << " silent)");

        // write a preview so a human can listen
        auto wavOut = workDir.getChildFile (juce::File (name).getFileNameWithoutExtension() + "_render.wav");
        if (auto os = std::unique_ptr<juce::FileOutputStream> (wavOut.createOutputStream()))
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (os.release(), 44100.0, 2, 24, {}, 0));
            const float* chans[2] = { out.get (0, 0), out.get (0, 1) };
            writer->writeFromFloatArrays (chans, 2, out.numSamples);
        }
    }

    // MPC2000XL program saved by real hardware
    {
        auto f = root.getChildFile ("vmpc/RealMpc2000xl/NEWPGM-A.PGM");
        juce::MemoryBlock mb;
        if (f.loadFileAsData (mb))
        {
            Kit k;
            juce::StringArray w;
            juce::String e;
            CHECK (parsePgm (mb, k, w, e), "real MPC2000XL program parses: " << e);
            std::cout << "  NEWPGM-A.PGM: \"" << k.name << "\", pads with sounds: " << k.countSamples() + k.countMissing() << "\n";
        }
    }

    // MPC3000 programs saved by real hardware / MAME
    for (const auto& entry : juce::RangedDirectoryIterator (root.getChildFile ("vmpc/RealMpc3000"), false, "*.pgm"))
    {
        juce::MemoryBlock mb;
        entry.getFile().loadFileAsData (mb);
        Kit k;
        juce::StringArray w;
        juce::String e;
        auto ok = parsePgm (mb, k, w, e);
        CHECK (ok, entry.getFile().getFileName() << " parses: " << e);
        juce::StringArray names;
        for (auto& p : k.pads)
            for (auto& l : p.layers)
                names.addIfNotAlreadyThere (l.name);
        std::cout << "  " << entry.getFile().getFileName() << ": \"" << k.name << "\" sounds: " << names.joinIntoString (", ") << "\n";
    }

    // Keygroup program saved by MPC software 2.1 (mpc_valet reference file): parses, has no samples
    {
        auto f = root.getChildFile ("mpc_valet/Reference.xpm");
        juce::MemoryBlock mb;
        if (f.loadFileAsData (mb))
        {
            Kit k;
            juce::StringArray w;
            juce::String e;
            auto ok = parseXpm (mb, k, w, e);
            CHECK (! ok && e.contains ("no samples"), "MPC 2.1 keygroup template parses (empty): " << e);
        }
    }
}


//==============================================================================
// In-memory kit: pad i plays a sine of freqs[i] (no files involved)
static SampleDataPtr makeTone (double freq, double seconds, double rate = 44100.0)
{
    auto sd = std::make_shared<SampleData>();
    sd->sampleRate = rate;
    sd->allocate (1, (juce::int64) (seconds * rate));
    auto* d = sd->writePointer (0);
    for (juce::int64 i = 0; i < sd->numFrames; ++i)
        d[i] = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * freq * (double) i / rate);
    return sd;
}

static void addTonePad (Kit& kit, SampleMap& samples, int pad, double freq, double seconds)
{
    Layer l;
    l.sample = { "/mem/tone" + juce::String (pad), {} };
    l.name = "tone" + juce::String (pad);
    kit.pads[(size_t) pad].layers = { l };
    samples[l.sample.toString()] = makeTone (freq, seconds);
}

static double freqAt (Render& out, int start, int len = 4000)
{
    return zeroCrossFreq (out.get (0, 0), start, len, 44100.0);
}

static void testTriggerMap()
{
    SECTION ("Drum module trigger maps and MIDI learn");

    auto kit = Kit::makeEmpty();
    SampleMap samples;
    for (int i = 0; i < 16; ++i)
        addTonePad (kit, samples, i, 200.0 + 100.0 * i, 0.3);    // A01 200 Hz, A02 300 Hz, ...

    TriggerMap td10;
    CHECK (td10.selectModule ("roland-td10") && td10.usesModule() && td10.moduleName() == "Roland TD-10", "TD-10 module exists");
    CHECK (! td10.isEdited() && ! td10.isCustom(), "factory notes are not an edit");
    for (auto& m : drumModules())
    {
        bool ok = ! m.notes.empty();
        for (auto& [note, zone] : m.notes)
            ok = ok && note >= 0 && note < 128 && (int) zone < (int) DrumZone::NumZones;
        CHECK (ok, "module note table valid: " << m.name);

        std::set<int> zones;
        for (auto& [note, zone] : m.notes)
            zones.insert ((int) zone);
        CHECK (zones.size() == (size_t) DrumZone::NumZones, "every pad has a note: " << m.name);
    }

    auto table = td10.resolve (kit);
    auto plays = [&table] (int note) { return table[(size_t) note].size() == 1 ? table[(size_t) note].front() : -1; };
    CHECK (plays (36) == 0, "TD-10 kick (36) -> A01");
    CHECK (plays (38) == 1, "TD-10 snare (38) -> A02");
    CHECK (plays (42) == 2 && plays (22) == 2, "TD-10 closed hi-hat (42, 22) -> A03");
    CHECK (table[46] == std::vector<int> ({ 7, 3 }) && table[26] == std::vector<int> ({ 7, 3 }), "TD-10 open hi-hat (46, 26) -> A08 and A04");
    CHECK (plays (44) == 3, "TD-10 pedal hi-hat (44) -> A04");
    CHECK (plays (40) == 4, "TD-10 snare rim (40) -> A05");
    CHECK (plays (41) == 8 && plays (39) == 8, "TD-10 floor tom head and rim -> A09");
    CHECK (plays (48) == 11 && plays (50) == 11, "TD-10 high tom head and rim -> A12");
    CHECK (plays (49) == 12 && plays (59) == 12 && plays (55) == 15 && plays (52) == 14 && plays (10) == 14,
           "TD-10 ride 49/59 -> A13, crash 2 55 -> A16, its edge 52/10 -> A15");
    CHECK (plays (57) == 6 && plays (51) == 12 && plays (53) == 13 && plays (37) == 5,
           "TD-10 fills the other pads: 57 -> A07 crash 1, 51 -> A13 ride, 53 -> A14 bell, 37 -> A06 cross-stick");
    CHECK (table[35].empty() && table[60].empty(), "notes the module doesn't send are ignored");
    CHECK (td10.notesForPad (kit, 7) == std::vector<int> ({ 26, 46 }), "notes for the open hi-hat pad");

    // Editing the note table
    {
        auto edited = td10;
        edited.moveNoteToZone (59, 15);
        CHECK (edited.isEdited() && edited.notesForZone (15) == std::vector<int> ({ 55, 59 }) && edited.notesForZone (12) == std::vector<int> ({ 49, 51 }),
               "moving a note to another pad");
        edited.setZoneNotes (2, { 42, 22, 21 });
        edited.removeNote (22, 2);
        CHECK (edited.notesForZone (2) == std::vector<int> ({ 42, 21 }), "setting and removing a pad's notes");
        auto back = TriggerMap::fromXml (*edited.toXml());
        CHECK (back == edited, "edited map XML round trip");
        edited.resetToFactory();
        CHECK (edited == td10, "back to the factory notes");

        // Saved custom maps
        juce::String error;
        CHECK (CustomDrumMaps::save ("My TD-10", back.notes, error), "save a custom map: " << error);
        auto customs = CustomDrumMaps::list();
        CHECK (customs.size() == 1 && customs[0].name == "My TD-10" && customs[0].notes == back.notes, "custom maps listed");
        TriggerMap custom;
        CHECK (custom.selectModule ("custom:My TD-10") && custom.isCustom() && custom.moduleName() == "My TD-10"
                 && custom.notes == back.notes, "select a custom map");
        TriggerMap restored;
        restored.restore ("custom:Gone", TriggerMap::notesToString (back.notes));
        CHECK (restored.usesModule() && restored.notes == back.notes, "a project keeps its custom map even without the file");
        restored.restore ("custom:Gone", {});
        CHECK (! restored.usesModule(), "unknown map without notes falls back to the program's notes");
        CHECK (CustomDrumMaps::remove ("My TD-10") && CustomDrumMaps::list().empty(), "delete a custom map");
    }

    SamplerEngine engine;
    engine.prepare (44100.0);

    // Through the engine: note 36 now plays A01 (200 Hz); note 35 (a program note, not in the map) is silent
    engine.setRuntime (buildRuntime (kit, &samples, &td10));
    auto out = render (engine, { { 0, 36, 127 }, { 22050, 35, 127 } }, 1.0, 44100.0, 256, true);
    CHECK (std::abs (freqAt (out, 500) - 200.0) < 3, "MIDI 36 plays A01 through the TD-10 map (" << freqAt (out, 500) << " Hz)");
    CHECK (rms (out.get (0, 0), 22550, 4000) < 1.0e-6, "unmapped note is silent");
    CHECK (trackedAllocations.load() == 0, "no allocations with a trigger map");
    auto seq = engine.getLastInputNote();
    CHECK ((seq & 0x7f) == 35 && (seq >> 8) == 2, "last input note reported for MIDI Learn");

    // Pad audition from the UI uses program notes and bypasses the map
    reset (engine);
    engine.auditionNoteOn (kit.pads[1].note, 100);
    out = render (engine, {}, 0.2, 44100.0);
    CHECK (std::abs (freqAt (out, 500, 7000) - 300.0) < 3, "UI audition of A02 still works (" << freqAt (out, 500) << " Hz, rms " << rms (out.get (0, 0), 500, 4000) << ")");

    // Learned notes win over the module
    auto learnedMap = td10;
    learnedMap.learn (60, 5);
    learnedMap.learn (36, 9);
    table = learnedMap.resolve (kit);
    CHECK (plays (60) == 5 && plays (36) == 9 && plays (38) == 1, "learned notes override the module map");
    learnedMap.forgetPad (9);
    CHECK (learnedMap.resolve (kit)[36].front() == 0, "forgetting a pad restores the module note");

    // Without a module, learning adds a note to the program's map
    TriggerMap plain;
    CHECK (plain.isDefault(), "default map");
    plain.learn (36, 2);
    table = plain.resolve (kit);
    CHECK (plays (36) == 2 && plays (37) == 0 && plays (42) == 2, "learned note on top of the program note map");

    // XML round trip
    auto xml = learnedMap.toXml();
    auto back = TriggerMap::fromXml (*xml);
    CHECK (back == learnedMap, "trigger map XML round trip");
    TriggerMap junk;
    junk.learnedFromString ("x,1:2:3,200:1,5:900,7:3");
    CHECK (junk.learned.size() == 2 && junk.learned[7] == 3, "learned-notes parser ignores junk");

    // Note-on pads release on the *input* note's note-off
    {
        auto k2 = kit;
        SampleMap s2 = samples;
        addTonePad (k2, s2, 0, 200.0, 2.0);
        k2.pads[0].trigger = TriggerMode::NoteOn;
        k2.pads[0].env.adMode = false;
        k2.pads[0].env.releaseMs = 5.0f;
        reset (engine);
        engine.setRuntime (buildRuntime (k2, &s2, &td10));
        out = render (engine, { { 0, 36, 127 }, { 11025, 36, 0 } }, 1.0, 44100.0);
        CHECK (rms (out.get (0, 0), 2000, 4000) > 0.1 && rms (out.get (0, 0), 14000, 4000) < 1.0e-4,
               "note-off of the mapped note releases the pad");
    }

    // Hi-hat choke: the closed hi-hat cuts the ringing open hi-hat
    {
        auto k3 = kit;
        SampleMap s3 = samples;
        addTonePad (k3, s3, 7, 900.0, 2.0);     // open hi-hat rings for 2 s
        addTonePad (k3, s3, 2, 400.0, 0.05);    // short closed hi-hat
        for (bool choke : { true, false })
        {
            auto m = td10;
            m.hiHatChoke = choke;
            reset (engine);
            engine.setRuntime (buildRuntime (k3, &s3, &m));
            out = render (engine, { { 0, 46, 127 }, { 11025, 42, 127 } }, 1.0, 44100.0);
            auto tail = rms (out.get (0, 0), 22050, 4000);
            if (choke)
                CHECK (tail < 1.0e-4, "closed hi-hat chokes the open hi-hat (" << tail << ")");
            else
                CHECK (tail > 0.1, "without hi-hat choke the open hi-hat keeps ringing");
        }
        // The kit's own choke groups are kept
        k3.pads[7].muteGroup = 5;
        auto rt = buildRuntime (k3, &s3, &td10);
        CHECK (rt->pads[7].muteGroup == 5 && rt->pads[2].muteGroup == kHiHatChokeGroup, "existing mute groups win");
        CHECK (k3.pads[2].muteGroup == 0, "the kit itself is not modified");
    }

    // The open hi-hat plays A08 and A04 together: pads hit by the same note don't choke each other
    {
        auto k4 = kit;
        SampleMap s4 = samples;
        addTonePad (k4, s4, 7, 900.0, 1.0);
        addTonePad (k4, s4, 3, 500.0, 1.0);
        reset (engine);
        engine.setRuntime (buildRuntime (k4, &s4, &td10));
        out = render (engine, { { 0, 46, 127 } }, 0.5, 44100.0);
        auto both = rms (out.get (0, 0), 4000, 8000);
        k4.pads[3].layers.clear();
        reset (engine);
        engine.setRuntime (buildRuntime (k4, &s4, &td10));
        out = render (engine, { { 0, 46, 127 } }, 0.5, 44100.0);
        auto single = rms (out.get (0, 0), 4000, 8000);
        CHECK (both > single * 1.2, "open hi-hat layers A08 and A04 (" << both << " vs " << single << ")");
    }

    // Simult pads stop with the note-off of the note that started them
    {
        auto k5 = kit;
        SampleMap s5 = samples;
        addTonePad (k5, s5, 0, 200.0, 2.0);
        addTonePad (k5, s5, 5, 700.0, 2.0);
        for (int p : { 0, 5 })
        {
            k5.pads[(size_t) p].trigger = TriggerMode::NoteOn;
            k5.pads[(size_t) p].env.adMode = false;
            k5.pads[(size_t) p].env.releaseMs = 5.0f;
        }
        k5.pads[0].simultTargets[0] = k5.pads[5].note;
        reset (engine);
        engine.setRuntime (buildRuntime (k5, &s5, &td10));
        out = render (engine, { { 0, 36, 127 }, { 11025, 36, 0 } }, 1.0, 44100.0);
        CHECK (rms (out.get (0, 0), 2000, 4000) > 0.1 && rms (out.get (0, 0), 14000, 4000) < 1.0e-4,
               "note-off releases the simult pad too");
    }

    // Sample loops only play when enabled
    {
        auto k6 = kit;
        SampleMap s6 = samples;
        addTonePad (k6, s6, 0, 200.0, 0.2);
        k6.pads[0].trigger = TriggerMode::NoteOn;
        k6.pads[0].layers[0].loop = true;
        for (bool loops : { true, false })
        {
            reset (engine);
            engine.setRuntime (buildRuntime (k6, &s6, &td10, nullptr, loops));
            out = render (engine, { { 0, 36, 127 } }, 1.0, 44100.0);
            auto tail = rms (out.get (0, 0), 22050, 4000);
            if (loops)
                CHECK (tail > 0.1, "looped sample keeps playing while held");
            else
                CHECK (tail < 1.0e-6 && engine.getActiveVoiceCount() == 0, "with loops off the sample plays once (" << tail << ")");
        }
    }

    // Keygroup programs keep their key ranges
    {
        Kit kg;
        kg.isKeygroupProgram = true;
        kg.pads.resize (1);
        kg.pads[0].noteLow = 40;
        kg.pads[0].noteHigh = 50;
        auto t = td10.resolve (kg);
        CHECK (t[36].empty() && t[45].size() == 1, "keygroup programs ignore the drum map");
    }

    // A map change doesn't affect what the default (no module) path plays
    reset (engine);
    engine.setRuntime (buildRuntime (kit, &samples, &plain));
    out = render (engine, { { 0, 37, 127 } }, 0.3, 44100.0);
    CHECK (std::abs (freqAt (out, 500) - 200.0) < 3, "program note 37 still plays A01 without a module");
}

static void testClonePad()
{
    SECTION ("Clone pad");
    auto kit = Kit::makeEmpty();
    SampleMap samples;
    addTonePad (kit, samples, 0, 200.0, 0.5);    // A01
    kit.pads[0].name = "Kick";
    kit.pads[0].tuneSemis = 3.0f;
    kit.pads[0].muteGroup = 5;
    auto targetNote = kit.pads[20].note;
    copyPadKeepingNotes (kit.pads[20], kit.pads[0]);
    CHECK (kit.pads[20].note == targetNote, "a cloned pad keeps its own note");
    CHECK (kit.pads[20].layers.size() == kit.pads[0].layers.size() && kit.pads[20].name == "Kick"
             && kit.pads[20].tuneSemis == 3.0f && kit.pads[20].muteGroup == 5, "a cloned pad gets layers and settings");

    auto rt = buildRuntime (kit, &samples, nullptr, nullptr, false, PadMask());
    SamplerEngine engine;
    engine.prepare (44100.0);
    engine.setRuntime (std::move (rt));
    auto out = render (engine, { { 0, targetNote, 127 } }, 0.3, 44100.0);
    CHECK (std::abs (freqAt (out, 500) - 200.0 * std::pow (2.0, 3.0 / 12.0)) < 4, "the clone plays the source's sample on its own note");

    Pad kgSource, kgTarget;
    kgSource.noteLow = 40; kgSource.noteHigh = 50;
    kgTarget.noteLow = 60; kgTarget.noteHigh = 72;
    copyPadKeepingNotes (kgTarget, kgSource);
    CHECK (kgTarget.noteLow == 60 && kgTarget.noteHigh == 72, "a cloned keygroup keeps its key range");
}

static void testDisabledPads()
{
    SECTION ("Disabled pads");
    auto kit = Kit::makeEmpty();
    SampleMap samples;
    addTonePad (kit, samples, 0, 200.0, 0.5);    // A01
    addTonePad (kit, samples, 12, 400.0, 0.5);   // A13
    addTonePad (kit, samples, 28, 600.0, 0.5);   // B13
    kit.pads[12].simultTargets = { kit.pads[0].note, -1, -1, -1 };

    auto off = padMaskForSlots (1 << 12);   // pad 13 of every bank
    auto rt = buildRuntime (kit, &samples, nullptr, nullptr, false, off);
    CHECK (rt->pads[12].numLayers == 0 && rt->pads[28].numLayers == 0, "a disabled pad is silent in every bank");
    CHECK (rt->pads[0].numLayers == 1, "other pads still play");
    CHECK (rt->padsForInput[(size_t) kit.pads[12].note].empty(), "no note reaches a disabled pad");

    SamplerEngine engine;
    engine.prepare (44100.0);
    engine.setRuntime (buildRuntime (kit, &samples, nullptr, nullptr, false, off));
    auto out = render (engine, { { 0, kit.pads[12].note, 127 } }, 0.3, 44100.0);
    CHECK (rms (out.get (0, 0), 2000, 4000) < 1.0e-6, "hitting a disabled pad makes no sound");
    out = render (engine, { { 0, kit.pads[0].note, 127 } }, 0.3, 44100.0);
    CHECK (std::abs (freqAt (out, 500) - 200.0) < 3, "an enabled pad still plays");

    Kit kg = kit;
    kg.isKeygroupProgram = true;
    rt = buildRuntime (kg, &samples, nullptr, nullptr, false, PadMask().set());
    CHECK (rt->pads[12].numLayers == 1, "keygroup programs ignore disabled pads");

    auto all = padMaskForSlots (1 << 12);
    CHECK (all.count() == 8 && all.test (12) && all.test (28) && all.test (124) && ! all.test (13), "a pad position is off in every bank");
    CHECK (slotsFromRows (1 << 3) == 0xf000 && slotsFromRows (1) == 0xf, "old projects' row switches: that row's positions");
    CHECK (slotsFromPadList ("3, x, 28,200,-1") == ((1 << 3) | (1 << 12)), "old projects' pad list: positions");
}

// First sample at or after `from` where the main output isn't silent, -1 if none
static int firstSound (Render& out, int from = 0)
{
    auto* d = out.get (0, 0);
    for (int i = from; i < out.numSamples; ++i)
        if (std::abs (d[i]) > 1.0e-6f)
            return i;
    return -1;
}

static void testLoop()
{
    SECTION ("Loop tab: pattern model and sequencer");
    {
        Loop loop;
        CHECK (loop.numSteps() == 16 && loop.stepTicks() == 12, "4/4, one bar of 16ths = 16 steps");
        loop.grid = LoopGrid::SixteenthTriplet;
        CHECK (loop.numSteps() == 24, "16th triplets: 24 steps in 4/4 (" << loop.numSteps() << ")");
        loop.grid = LoopGrid::QuarterTriplet;
        loop.numerator = 3;
        CHECK (loop.numSteps() == 5, "3/4 in quarter triplets: 4.5 steps, the last one short (" << loop.numSteps() << ")");
        loop.numerator = 7;
        loop.denominator = 8;
        loop.grid = LoopGrid::Eighth;
        loop.pattern().bars = 2;
        CHECK (loop.numSteps() == 14 && loop.stepsPerBeat() == 1, "7/8, two bars of 8ths = 14 steps");

        Loop l2;
        l2.setCell (0, 1, Loop::kNormalVelocity);            // tick 12
        l2.setCell (3, 4, Loop::kAccentVelocity);            // tick 48
        CHECK (l2.cellVelocity (0, 1) == 100 && l2.cellVelocity (3, 4) == 127 && l2.cellVelocity (0, 0) == 0, "cells set");
        l2.grid = LoopGrid::Eighth;
        bool offGrid = false;
        CHECK (l2.cellVelocity (0, 0, &offGrid) == 100 && offGrid, "a 16th hit shows (off the grid) in the 8th grid");
        l2.grid = LoopGrid::Sixteenth;
        CHECK (l2.cellVelocity (0, 1) == 100, "changing the grid keeps the hits");
        l2.setCell (0, 1, 0);
        CHECK (l2.cellVelocity (0, 1) == 0 && l2.pattern().hits.size() == 1, "clearing a cell removes its hit");
        l2.setCell (0, 2, 90);
        l2.setCell (0, 2, 80);
        CHECK (l2.pattern().hits.size() == 2 && l2.cellVelocity (0, 2) == 80, "one hit per cell");

        l2.numerator = 5;
        l2.bpm = 97.5;
        l2.syncToHost = false;
        l2.grid = LoopGrid::EighthTriplet;
        auto back = Loop::fromXml (*l2.toXml());
        CHECK (back == l2, "loop survives XML");

        juce::XmlElement bad ("Loop");
        bad.setAttribute ("numerator", 99);
        bad.setAttribute ("denominator", 3);
        bad.setAttribute ("bars", -4);
        bad.setAttribute ("grid", 42);
        bad.setAttribute ("bpm", 1.0e9);
        bad.setAttribute ("hits", "0:0:100 0:0:100 -5:1:100 12:999:100 24:2:0 garbage 36:3:127");
        auto clamped = Loop::fromXml (bad);
        CHECK (clamped.numerator == 16 && clamped.denominator == 4 && clamped.pattern().bars == 1 && clamped.bpm == 300.0
               && (int) clamped.grid < kNumLoopGrids, "bad loop settings are clamped");
        CHECK (clamped.pattern().hits.size() == 2, "bad and duplicate hits are dropped (" << (int) clamped.pattern().hits.size() << ")");
    }

    auto kit = Kit::makeEmpty();
    SampleMap samples;
    addTonePad (kit, samples, 0, 200.0, 0.2);
    addTonePad (kit, samples, 1, 400.0, 0.2);
    addTonePad (kit, samples, 2, 300.0, 3.0);
    kit.pads[2].trigger = TriggerMode::NoteOn;

    // Own tempo: 120 BPM = 22050 samples per quarter at 44.1 kHz
    {
        SamplerEngine engine;
        engine.prepare (44100.0);
        engine.setRuntime (buildRuntime (kit, &samples));
        Loop loop;
        loop.syncToHost = false;
        loop.bpm = 120.0;
        loop.setCell (1, 8, 100);                 // pad A02 on beat 3 (tick 96)
        engine.setLoop (LoopRuntime::build (loop));
        engine.setLoopTempo (loop.bpm, loop.syncToHost);
        render (engine, {}, 0.1, 44100.0);
        auto silent = render (engine, {}, 0.2, 44100.0);
        CHECK (firstSound (silent) < 0, "nothing plays before Play");

        engine.setLoopPlaying (true);
        auto out = render (engine, {}, 2.2, 44100.0, 256, true);
        auto onset = firstSound (out);
        CHECK (std::abs (onset - 44100) <= 1, "the hit on beat 3 plays two quarters after Play (sample " << onset << ")");
        CHECK (trackedAllocations.load() == 0, "the sequencer doesn't allocate");
        CHECK (std::abs (freqAt (out, onset + 500, 3000) - 400.0) < 5, "the hit plays its pad");
        auto second = firstSound (out, onset + (int) (0.3 * 44100));
        CHECK (second < 0, "one hit per bar (" << second << ")");
        CHECK (engine.getPadHitCount (1) == 1 && engine.getPadHitCount (0) == 0, "the hit counts as a pad hit");
        out = render (engine, {}, 2.0, 44100.0, 512);
        onset = firstSound (out);
        CHECK (std::abs (onset - (88200 + 44100 - (int) (2.2 * 44100.0))) <= 1, "the loop wraps around (" << onset << ")");

        // Tempo change and stop
        engine.setLoopPlaying (false);
        render (engine, {}, 0.3, 44100.0);
        engine.setLoopTempo (60.0, false);
        engine.setLoopPlaying (true);
        out = render (engine, {}, 2.2, 44100.0, 300);
        onset = firstSound (out);
        CHECK (std::abs (onset - 88200) <= 1, "Play restarts from the top; 60 BPM doubles the time (" << onset << ")");
        engine.setLoopPlaying (false);
        out = render (engine, {}, 4.5, 44100.0);
        CHECK (firstSound (out, (int) (0.3 * 44100)) < 0, "Stop stops the loop");

        // Note-on pads are let go of after one step
        engine.setLoopTempo (120.0, false);
        Loop gate;
        gate.syncToHost = false;
        gate.setCell (2, 0, 127);
        engine.setLoop (LoopRuntime::build (gate));
        engine.setLoopPlaying (true);
        out = render (engine, {}, 0.5, 44100.0);
        CHECK (rms (out.get (0, 0), 1000, 3000) > 0.05, "a note-on pad plays");
        CHECK (rms (out.get (0, 0), 7000, 4000) < 1.0e-4, "and is released after a 16th (" << rms (out.get (0, 0), 7000, 4000) << ")");
        engine.setLoopPlaying (false);
        render (engine, {}, 0.2, 44100.0);
        engine.collectGarbage();
    }

    // Synced to the host: positions come from the host's ppq, nothing plays while it's stopped
    {
        SamplerEngine engine;
        engine.prepare (44100.0);
        engine.setRuntime (buildRuntime (kit, &samples));
        Loop loop;
        loop.setCell (0, 8, 100);                 // tick 96 = ppq 2.0
        engine.setLoop (LoopRuntime::build (loop));
        engine.setLoopTempo (90.0, true);
        engine.setLoopPlaying (true);

        auto run = [&engine] (double startPpq, bool playing, double seconds, int block)
        {
            Render r;
            r.numSamples = (int) (seconds * 44100.0);
            r.ch.assign (SamplerEngine::kNumOutputs * 2, std::vector<float> ((size_t) r.numSamples + (size_t) block, 0.0f));
            juce::MidiBuffer midi;
            OutputBus outs[SamplerEngine::kNumOutputs];
            auto ppq = startPpq;
            for (int pos = 0; pos < r.numSamples; pos += block)
            {
                auto n = juce::jmin (block, r.numSamples - pos);
                for (int o = 0; o < SamplerEngine::kNumOutputs; ++o)
                    outs[o] = { r.get (o, 0) + pos, r.get (o, 1) + pos };
                HostTransport t;
                t.hasPosition = true;
                t.playing = playing;
                t.ppq = ppq;
                t.bpm = 120.0;
                engine.setHostTransport (t);
                engine.process (outs, n, midi);
                if (playing)
                    ppq += n / 22050.0;
            }
            return r;
        };

        auto out = run (1.0, false, 1.0, 256);
        CHECK (firstSound (out) < 0, "a synced loop waits for the host to play");
        CHECK (engine.getLoopPosition() < 0.0f && engine.isFollowingHost(), "waiting is reported");
        out = run (1.0, true, 1.0, 333);
        auto onset = firstSound (out);
        CHECK (std::abs (onset - 22050) <= 1, "the host's position and tempo place the hit (" << onset << ")");
        CHECK (std::abs (engine.getLoopTempo() - 120.0f) < 0.01f && engine.isTempoFromHost(), "the host's tempo is used");
        out = run (6.0 - 1.0 / 22050.0 * 100.0, true, 0.5, 64);     // bar 2, ppq 6 = tick 96 of the loop again
        onset = firstSound (out);
        CHECK (std::abs (onset - 100) <= 1, "position follows the host's jumps (" << onset << ")");
        engine.setLoopPlaying (false);
        engine.collectGarbage();
    }
}

// Loop tab: swing, 32nds, patterns, velocities, MIDI out, MIDI files and templates
static void testLoopFeatures()
{
    SECTION ("Loop tab: patterns, swing, MIDI and templates");
    {
        Loop loop;
        loop.grid = LoopGrid::ThirtySecond;
        CHECK (loop.numSteps() == 32 && loop.stepTicks() == 6, "1/32: 32 steps per 4/4 bar");
        loop.grid = LoopGrid::ThirtySecondTriplet;
        CHECK (loop.numSteps() == 48 && loop.stepTicks() == 4, "1/32T: 48 steps per 4/4 bar");
        CHECK (gridsInMenuOrder().size() == (size_t) kNumLoopGrids, "every grid is in the menu");

        // Swing warps the second note of each pair
        Loop sw;
        CHECK (sw.swungTick (12) == 12.0, "no swing: straight");
        sw.swing = 75;
        CHECK (std::abs (sw.swungTick (12) - 18.0) < 1.0e-9 && sw.swungTick (0) == 0.0 && sw.swungTick (24) == 24.0,
               "16th swing 75%: the off 16th moves to 3/4 of the pair (" << sw.swungTick (12) << ")");
        sw.swing = 66;
        CHECK (std::abs (sw.swungTick (12) - 15.84) < 1.0e-9 && std::abs (sw.swungTick (18) - (15.84 + 6.0 * 8.16 / 12.0)) < 1.0e-9,
               "16th swing 66%; 32nds in between follow");
        sw.swingUnit = LoopGrid::Eighth;
        sw.swing = 75;
        CHECK (std::abs (sw.swungTick (24) - 36.0) < 1.0e-9 && sw.swungTick (12) == 18.0 && sw.swungTick (48) == 48.0, "8th swing");
        sw.numerator = 7;
        sw.denominator = 8;     // 7 eighths: the last 8th of the bar has no partner and stays put
        CHECK (sw.swungTick (6 * 24) == 144.0 && sw.swungTick (168) == 168.0 && std::abs (sw.swungTick (168 + 24) - 204.0) < 1.0e-9,
               "odd meters: the cut-off pair stays straight, the next bar starts again");

        // Patterns: cells, bars and velocities belong to the current one
        Loop pl;
        pl.setCell (0, 0, 100);
        pl.current = 3;
        CHECK (pl.cellVelocity (0, 0) == 0 && pl.pattern().isEmpty(), "another pattern is empty");
        pl.setCell (5, 2, 90);
        pl.pattern().bars = 2;
        pl.setCellVelocity (5, 2, 33);
        pl.setCellVelocity (5, 3, 99);  // no hit: nothing happens
        CHECK (pl.cellVelocity (5, 2) == 33 && pl.pattern().hits.size() == 1 && pl.lengthTicks() == 384, "velocity of a cell");
        pl.swing = 61;
        pl.swingUnit = LoopGrid::Eighth;
        pl.output = LoopOutput::PadsAndMidi;
        pl.grid = LoopGrid::ThirtySecond;
        auto back = Loop::fromXml (*pl.toXml());
        CHECK (back == pl, "patterns, swing and output survive XML");

        juce::XmlElement old ("Loop");    // the first version: one pattern on <Loop>
        old.setAttribute ("bars", 2);
        old.setAttribute ("grid", 5);
        old.setAttribute ("hits", "0:0:100 12:1:127");
        auto upgraded = Loop::fromXml (old);
        CHECK (upgraded.current == 0 && upgraded.patterns[0].bars == 2 && upgraded.patterns[0].hits.size() == 2
               && upgraded.grid == LoopGrid::SixteenthTriplet && upgraded.swing == 50 && upgraded.output == LoopOutput::Pads,
               "single-pattern loops load into pattern 1");
        juce::XmlElement bad ("Loop");
        bad.setAttribute ("current", 99);
        bad.setAttribute ("swing", 3);
        bad.setAttribute ("swingUnit", 0);
        bad.setAttribute ("output", 7);
        bad.createNewChildElement ("Pattern")->setAttribute ("index", 42);
        auto clamped = Loop::fromXml (bad);
        CHECK (clamped.current == kLoopPatterns - 1 && clamped.swing == 50 && clamped.swingUnit == LoopGrid::Sixteenth
               && (int) clamped.output <= 2, "bad pattern settings are clamped");

        // Templates: the step strings match their grids, and every role plays
        for (auto& t : loopTemplates())
        {
            Loop tl;
            tl.numerator = t.numerator;
            tl.denominator = t.denominator;
            tl.grid = t.grid;
            tl.pattern().bars = t.bars;
            auto steps = [] (const char* text) { int n = 0; for (auto* c = text; *c != 0; ++c) if (*c != ' ') ++n; return n; };
            CHECK (steps (t.kick) == tl.numSteps() && steps (t.snare) == tl.numSteps() && steps (t.hat) == tl.numSteps(),
                   "template \"" << t.name << "\" has " << tl.numSteps() << " steps per voice");
            DrumRolePads roles { 10, 20, 30 };
            applyLoopTemplate (tl, t, roles);
            CHECK (tl.padHasHits (10) && tl.padHasHits (20) && tl.padHasHits (30) && tl.pattern().bars == t.bars,
                   "template \"" << t.name << "\" plays kick, snare and hi-hat");
        }
    }

    // My beats: saved patterns
    {
        auto dir = workDir.getChildFile ("Beats");
        dir.deleteRecursively();
        CHECK (LoopBeats::list (dir).empty(), "no beats folder: no beats");
        CHECK (LoopBeats::directoryFor ("") == LoopBeats::defaultDirectory() && LoopBeats::directoryFor ("relative/x") == LoopBeats::defaultDirectory()
               && LoopBeats::directoryFor (dir.getFullPathName()) == dir, "beats folder setting");
        CHECK (LoopBeats::defaultDirectory().isAChildOf (UserFiles::configDirectory()), "default beats folder is in the config folder");

        Loop src;
        src.current = 3;
        src.numerator = 7;
        src.denominator = 8;
        src.grid = LoopGrid::EighthTriplet;
        src.swing = 60;
        src.swingUnit = LoopGrid::Eighth;
        src.bpm = 93.0;
        src.pattern().bars = 2;
        src.pattern().hits = { { 0, 0, 127 }, { 16, 21, 50 }, { 40, 100, 90 } };
        src.pattern().hits.push_back ({ src.lengthTicks() + 4, 2, 100 });     // past the end: not saved
        src.patterns[0].hits = { { 0, 5, 100 } };
        // Pad i plays note 30 + i (pad 100 has none: it only comes back through Kaia's data)
        std::vector<int> padNotes ((size_t) kMaxPads, -1);
        for (int i = 0; i < 64; ++i)
            padNotes[(size_t) i] = 30 + i;
        std::array<std::vector<int>, 128> noInput;
        auto pads = LoopBeats::notePads (padNotes, noInput);
        juce::String error;
        juce::File saved;
        CHECK (LoopBeats::save (src, "  Odd/Groove: 7  ", dir, padNotes, 93.0, error, &saved), "save beat: " << error);
        CHECK (saved.isAChildOf (dir) && saved.hasFileExtension (LoopBeats::kExtension) && ! saved.getFileName().contains ("/"),
               "beat file name is safe: " << saved.getFullPathName());

        // It's a standard MIDI file: swung notes on channel 10, tempo and time signature
        {
            juce::MidiFile midi;
            juce::FileInputStream in (saved);
            CHECK (in.openedOk() && midi.readFrom (in, false) && midi.getNumTracks() == 1, "beat is a MIDI file");
            std::vector<std::pair<int, int>> notes;     // (time in ticks, note)
            bool tempo = false, timeSig = false;
            if (midi.getNumTracks() == 1)
                for (auto* e : *midi.getTrack (0))
                {
                    auto& m = e->message;
                    if (m.isNoteOn())
                    {
                        CHECK (m.getChannel() == kLoopMidiChannel, "beat notes on the drum channel");
                        notes.emplace_back ((int) m.getTimeStamp(), m.getNoteNumber());
                    }
                    if (m.isTempoMetaEvent())
                        tempo = std::abs (60.0 / m.getTempoSecondsPerQuarterNote() - 93.0) < 0.01;
                    if (m.isTimeSignatureMetaEvent())
                    {
                        int n = 0, d = 0;
                        m.getTimeSignatureInfo (n, d);
                        timeSig = n == 7 && d == 8;
                    }
                }
            auto scale = (int) midi.getTimeFormat() / kLoopPpq;
            CHECK (tempo && timeSig, "beat file has tempo and time signature");
            CHECK (notes.size() == 2 && notes[0] == std::make_pair (0, 30)
                   && notes[1] == std::make_pair ((int) std::lround (src.swungTick (16) * scale), 51),
                   "beat file has the swung notes of the pads that have notes");
        }

        auto sub = dir.getChildFile ("Funk");
        sub.createDirectory();
        Loop other;
        other.pattern().hits = { { 12, 1, 100 } };
        CHECK (LoopBeats::save (other, "Alpha", sub, padNotes, 120.0, error), "save beat in a subfolder");
        dir.getChildFile (".hidden.mid").replaceWithText ("x");
        dir.getChildFile ("notes.txt").replaceWithText ("x");
        dir.getChildFile ("Broken.mid").replaceWithText ("not MIDI");

        // A beat saved by the first version (XML)
        auto legacy = dir.getChildFile ("Old.kaiabeat");
        legacy.replaceWithText ("<KaiaBeat version=\"1\"><Loop numerator=\"3\" denominator=\"4\" grid=\"1\" swing=\"55\" swingUnit=\"1\">"
                                "<Pattern index=\"0\" bars=\"1\" hits=\"0:4:100 24:7:80\"/></Loop></KaiaBeat>");

        auto beats = LoopBeats::list (dir);
        CHECK (beats.size() == 4 && beats[0].group.isEmpty() && beats[3].group == "Funk" && beats[3].name == "Alpha",
               "beats listed, subfolders as groups last (" << (int) beats.size() << ")");

        Loop beat;
        CHECK (! LoopBeats::read (dir.getChildFile ("Broken.mid"), beat, error, pads) && error.isNotEmpty(), "broken beat refused");
        CHECK (LoopBeats::read (legacy, beat, error, pads) && beat.numerator == 3 && beat.swing == 55
               && (beat.patterns[0].hits == std::vector<LoopHit> { { 0, 4, 100 }, { 24, 7, 80 } }), "old .kaiabeat beat read: " << error);
        CHECK (LoopBeats::read (saved, beat, error, pads), "read beat: " << error);
        Loop target;
        target.current = 5;
        target.syncToHost = false;
        target.bpm = 140.0;
        target.patterns[1].hits = { { 0, 9, 100 } };
        LoopBeats::apply (target, beat);
        CHECK (target.current == 5 && target.numerator == 7 && target.denominator == 8 && target.grid == LoopGrid::EighthTriplet
               && target.swing == 60 && target.swingUnit == LoopGrid::Eighth && target.pattern().bars == 2,
               "beat brings its time signature, grid, swing and length");
        CHECK (target.pattern().hits.size() == 3 && (target.pattern().hits[2] == LoopHit { 40, 100, 90 }),
               "beat brings its hits on the same pads (Kaia's data, even for pads without a note)");
        CHECK (std::abs (target.bpm - 140.0) < 1e-9 && ! target.syncToHost && target.patterns[1].hits.size() == 1, "tempo, sync and other patterns kept");

        // A MIDI file from elsewhere (or one edited since): imported from its notes
        {
            auto writeMidi = [] (const juce::File& f, int ppq, const std::vector<std::tuple<int, int, int>>& notes, int endTick, bool withTimeSig)
            {
                juce::MidiMessageSequence seq;
                if (withTimeSig)
                    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (3, 4), 0.0);
                for (auto& [tick, note, velocity] : notes)
                {
                    seq.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) velocity), tick);
                    seq.addEvent (juce::MidiMessage::noteOff (1, note), tick + 10);
                }
                seq.addEvent (juce::MidiMessage::endOfTrack(), endTick);
                seq.updateMatchedPairs();
                juce::MidiFile mf;
                mf.setTicksPerQuarterNote (ppq);
                mf.addTrack (seq);
                f.deleteFile();
                juce::FileOutputStream out (f);
                return out.openedOk() && mf.writeTo (out, 0);
            };
            auto groove = dir.getChildFile ("Groove.mid");
            // 96 ppq: 8th triplets (32 ticks) over 3/4, a track two bars long; note 20 plays no pad, 31 is pad 1
            CHECK (writeMidi (groove, 96, { { 0, 30, 127 }, { 32, 31, 64 }, { 64, 20, 100 }, { 96, 31, 90 } }, 576, true), "write groove");
            CHECK (LoopBeats::read (groove, beat, error, pads), "import a MIDI file: " << error);
            CHECK (beat.numerator == 3 && beat.denominator == 4 && beat.patterns[0].bars == 2 && beat.swing == 50
                   && beat.grid == LoopGrid::SixteenthTriplet
                   && (beat.patterns[0].hits == std::vector<LoopHit> { { 0, 0, 127 }, { 16, 1, 64 }, { 48, 1, 90 } }),
                   "imported notes: pads, ticks, bars and grid");

            CHECK (writeMidi (groove, 96, { { 0, 20, 100 } }, 96, false) && ! LoopBeats::read (groove, beat, error, pads)
                   && error.contains ("pad"), "a MIDI file with no note of this kit is refused");
            std::array<std::vector<int>, 128> input;
            input[20] = { 7, 8 };
            CHECK (LoopBeats::read (groove, beat, error, LoopBeats::notePads (padNotes, input))
                   && (beat.patterns[0].hits == std::vector<LoopHit> { { 0, 7, 100 } }) && beat.patterns[0].bars == 1,
                   "notes go to the pads the trigger map plays");

            // Kaia's own file with its notes edited: the notes win, Kaia's data is ignored
            juce::MidiFile midi;
            {
                juce::FileInputStream in (saved);
                midi.readFrom (in, false);
            }
            juce::MidiMessageSequence edited;
            for (auto* e : *midi.getTrack (0))
                edited.addEvent (e->message.isNoteOn() && e->message.getNoteNumber() == 51
                                     ? juce::MidiMessage::noteOn (kLoopMidiChannel, 52, (juce::uint8) 70).withTimeStamp (e->message.getTimeStamp())
                                     : e->message);
            edited.updateMatchedPairs();
            juce::MidiFile mf;
            mf.setTicksPerQuarterNote (midi.getTimeFormat());
            mf.addTrack (edited);
            auto editedFile = dir.getChildFile ("Edited.mid");
            {
                juce::FileOutputStream out (editedFile);
                mf.writeTo (out, 0);
            }
            CHECK (LoopBeats::read (editedFile, beat, error, pads) && beat.swing == 50 && beat.patterns[0].hits.size() == 2
                   && beat.patterns[0].hits[1].pad == 22 && beat.patterns[0].hits[1].velocity == 70,
                   "an edited beat is read from its notes");
        }

        CHECK (! LoopBeats::remove (dir.getChildFile ("notes.txt"), dir), "only beat files are deleted");
        CHECK (! LoopBeats::remove (saved, sub) && saved.existsAsFile(), "only beats inside the folder are deleted");
        CHECK (LoopBeats::remove (legacy, dir) && ! legacy.existsAsFile(), "delete an old beat");
        CHECK (LoopBeats::remove (saved, dir) && ! saved.existsAsFile(), "delete beat");
    }

    // Finding the kick, snare and hi-hat
    {
        auto kit = Kit::makeEmpty();
        auto named = [&kit] (int pad, const juce::String& name)
        {
            kit.pads[(size_t) pad].name = name;
            Layer l;
            l.sample.file = "/x/" + name + ".wav";
            kit.pads[(size_t) pad].layers.push_back (l);
        };
        TriggerMap programMap;
        auto roles = findDrumPads (kit, programMap, 1);
        CHECK (roles.kick == 16 && roles.snare == 17 && roles.hat == 18, "empty kit: A01-A03 of the shown bank");
        named (5, "Open Hat");
        named (6, "Snare Rim");
        named (7, "SD Tight");
        named (9, "HH Closed");
        named (21, "Kick_01");
        roles = findDrumPads (kit, programMap, 0);
        CHECK (roles.kick == 21 && roles.snare == 7 && roles.hat == 9, "found by name (" << roles.kick << " " << roles.snare << " " << roles.hat << ")");

        auto gm = Kit::makeEmpty();
        for (int i = 0; i < 16; ++i)
        {
            Layer l;
            l.sample.file = "/x/sample" + juce::String (i) + ".wav";
            gm.pads[(size_t) i].layers.push_back (l);
        }
        roles = findDrumPads (gm, programMap, 0);
        auto padFor = [&gm] (int note) { for (int i = 0; i < 16; ++i) if (gm.pads[(size_t) i].note == note) return i; return -1; };
        CHECK (roles.kick == padFor (36) && roles.snare == padFor (38) && roles.hat == padFor (42),
               "unnamed samples: the pads that play GM 36 / 38 / 42");
    }

    // The notes the loop sends: the trigger map's notes
    {
        auto kit = Kit::makeEmpty();
        TriggerMap td10;
        td10.selectModule ("roland-td10");
        auto notes = padOutputNotes (kit, &td10);
        CHECK (notes[0] == 36 && notes[1] == 38 && notes[2] == 42 && notes[3] == 44 && notes[7] == 46 && notes[8] == 41,
               "TD-10: kick 36, snare 38, closed hi-hat 42, pedal 44, open 46, floor tom 41");
        auto own = padOutputNotes (kit, nullptr);
        CHECK (own[0] == kit.pads[0].note && own[1] == kit.pads[1].note, "without a map: the program's notes");
    }

    auto kit = Kit::makeEmpty();
    SampleMap samples;
    addTonePad (kit, samples, 0, 200.0, 0.2);
    addTonePad (kit, samples, 1, 400.0, 0.2);

    // Swing moves the hit; pattern switches wait for the end of the playing pattern
    {
        SamplerEngine engine;
        engine.prepare (44100.0);
        engine.setRuntime (buildRuntime (kit, &samples));
        Loop loop;
        loop.syncToHost = false;
        loop.setCell (0, 1, 100);                 // tick 12
        loop.swing = 75;                          // -> tick 18 = 8268.75 samples at 120 BPM
        engine.setLoop (LoopRuntime::build (loop));
        engine.setLoopTempo (120.0, false);
        engine.setLoopPlaying (true);
        auto out = render (engine, {}, 0.5, 44100.0, 256, true);
        auto onset = firstSound (out);
        CHECK (std::abs (onset - 8268) <= 1, "swing delays the off 16th (" << onset << ")");
        CHECK (trackedAllocations.load() == 0, "the swung sequencer doesn't allocate");
        engine.setLoopPlaying (false);
        render (engine, {}, 0.1, 44100.0);

        Loop two;
        two.syncToHost = false;
        two.setCell (0, 0, 100);                  // pattern 1: pad A01 on the one
        two.current = 1;
        two.setCell (1, 0, 100);                  // pattern 2: pad A02 on the one
        two.current = 0;
        engine.setLoop (LoopRuntime::build (two));
        engine.setLoopPlaying (true);
        auto hitsBefore = engine.getPadHitCount (0);
        render (engine, {}, 1.0, 44100.0);        // half of pattern 1 (2 s per bar)
        CHECK (engine.getPlayingPattern() == 0 && engine.getPadHitCount (0) == hitsBefore + 1, "pattern 1 plays");
        two.current = 1;
        engine.setLoop (LoopRuntime::build (two));
        out = render (engine, {}, 0.9, 44100.0);
        CHECK (engine.getPlayingPattern() == 0 && firstSound (out) < 0, "a picked pattern waits for the end of the playing one");
        out = render (engine, {}, 0.5, 44100.0, 128, true);
        onset = firstSound (out);
        CHECK (std::abs (onset - (88200 - 1.9 * 44100)) <= 1 && engine.getPadHitCount (1) == 1 && engine.getPlayingPattern() == 1,
               "then it takes over on the bar line (" << onset << ")");
        CHECK (trackedAllocations.load() == 0, "switching patterns doesn't allocate");
        engine.setLoopPlaying (false);
        render (engine, {}, 0.1, 44100.0);
        CHECK (engine.getPlayingPattern() == -1, "stopped: no pattern plays");
        engine.collectGarbage();
    }

    // Synced: a switch lines the new pattern up with the switch point, a jump with the host's bars
    {
        SamplerEngine engine;
        engine.prepare (44100.0);
        engine.setRuntime (buildRuntime (kit, &samples));
        Loop loop;
        loop.patterns[0].bars = 1;
        loop.setCell (0, 0, 100);
        loop.current = 1;
        loop.pattern().bars = 2;
        loop.setCell (1, 16, 100);                // pattern 2: A02 at the start of its second bar
        loop.current = 0;
        engine.setLoop (LoopRuntime::build (loop));
        engine.setLoopTempo (120.0, true);
        engine.setLoopPlaying (true);
        double ppq = 4.0;                         // bar 2 of the song
        auto run = [&] (double seconds)
        {
            Render r;
            r.numSamples = (int) (seconds * 44100.0);
            r.ch.assign (SamplerEngine::kNumOutputs * 2, std::vector<float> ((size_t) r.numSamples + 256, 0.0f));
            juce::MidiBuffer midi;
            OutputBus outs[SamplerEngine::kNumOutputs];
            for (int pos = 0; pos < r.numSamples; pos += 256)
            {
                auto n = juce::jmin (256, r.numSamples - pos);
                for (int o = 0; o < SamplerEngine::kNumOutputs; ++o)
                    outs[o] = { r.get (o, 0) + pos, r.get (o, 1) + pos };
                HostTransport t { true, true, ppq, 120.0 };
                engine.setHostTransport (t);
                engine.process (outs, n, midi);
                ppq += n / 22050.0;
            }
            return r;
        };
        run (1.0);
        loop.current = 1;
        engine.setLoop (LoopRuntime::build (loop));
        run (1.0);                                // to bar 3 (ppq 8): pattern 2 starts there
        auto out = run (2.5);                     // its second bar starts at ppq 12 = 2 s later
        auto onset = firstSound (out);
        CHECK (engine.getPlayingPattern() == 1 && std::abs (onset - 88200) <= 2,
               "a 2-bar pattern picked in bar 2 starts on bar 3 (" << onset << ")");
        engine.setLoopPlaying (false);
        engine.collectGarbage();
    }

    // MIDI out: note-ons on the pad's note, note-offs a step later, all off when the loop stops
    {
        SamplerEngine engine;
        engine.prepare (44100.0);
        engine.setRuntime (buildRuntime (kit, &samples));
        Loop loop;
        loop.syncToHost = false;
        loop.output = LoopOutput::Midi;
        loop.setCell (0, 0, 111);
        loop.setCell (1, 2, 90);                  // tick 24 = 11025 samples
        engine.setLoop (LoopRuntime::build (loop));
        engine.setLoopTempo (120.0, false);
        engine.setLoopPlaying (true);

        struct Out { int sample; int note; int velocity; };
        std::vector<Out> events;
        Render r;
        r.numSamples = 44100;
        r.ch.assign (SamplerEngine::kNumOutputs * 2, std::vector<float> ((size_t) r.numSamples + 256, 0.0f));
        juce::MidiBuffer in, midiOut;
        midiOut.ensureSize (4096);
        OutputBus outs[SamplerEngine::kNumOutputs];
        auto block = [&] (int pos, int n)
        {
            for (int o = 0; o < SamplerEngine::kNumOutputs; ++o)
                outs[o] = { r.get (o, 0) + pos, r.get (o, 1) + pos };
            trackAllocations = true;
            engine.process (outs, n, in);
            midiOut.clear();
            engine.writeLoopMidi (midiOut);
            trackAllocations = false;
            for (const auto m : midiOut)
            {
                auto msg = m.getMessage();
                CHECK (msg.getChannel() == kLoopMidiChannel, "MIDI out on channel 10");
                events.push_back ({ pos + m.samplePosition, msg.getNoteNumber(), msg.isNoteOn() ? msg.getVelocity() : 0 });
            }
        };
        for (int pos = 0; pos < r.numSamples; pos += 256)
            block (pos, juce::jmin (256, r.numSamples - pos));
        CHECK (trackedAllocations.load() == 0, "MIDI out doesn't allocate");
        CHECK (firstSound (r) < 0, "MIDI out only: the pads stay silent");
        auto a01 = kit.pads[0].note, a02 = kit.pads[1].note;
        CHECK (events.size() >= 4 && events[0].sample == 0 && events[0].note == a01 && events[0].velocity == 111
               && events[1].note == a01 && events[1].velocity == 0 && std::abs (events[1].sample - 5512) <= 1
               && events[2].note == a02 && std::abs (events[2].sample - 11025) <= 1 && events[2].velocity == 90,
               "note-on, note-off one 16th later, the next hit (" << (int) events.size() << " events)");
        events.clear();
        engine.setLoopPlaying (false);
        for (int pos = 0; pos < 2048; pos += 256)
            block (pos, 256);
        CHECK (events.empty(), "nothing held, nothing sent after stopping");

        // Stopping in the middle of a note lets go of it
        loop.output = LoopOutput::PadsAndMidi;
        engine.setLoop (LoopRuntime::build (loop));
        engine.setLoopPlaying (true);
        block (0, 256);
        engine.setLoopPlaying (false);
        block (256, 256);
        CHECK (events.size() == 2 && events[0].velocity > 0 && events[1].velocity == 0 && events[1].note == a01 && events[1].sample == 256,
               "stopping sends the note-off right away");
        CHECK (firstSound (r) >= 0, "pads and MIDI: the pads play too");
        engine.collectGarbage();
    }

    // The pattern as a MIDI file
    {
        Loop loop;
        loop.numerator = 3;
        loop.setCell (2, 0, 127);
        loop.setCell (5, 1, 64);                  // tick 12, swung to 18
        loop.setCell (9, 3, 80);                  // pad without a note: left out
        loop.swing = 75;
        std::vector<int> notes ((size_t) kMaxPads, -1);
        notes[2] = 36;
        notes[5] = 42;
        auto file = makeLoopMidiFile (loop, 0, notes, 90.0);
        juce::MemoryOutputStream stream;
        CHECK (file.writeTo (stream, 0), "MIDI file written");
        juce::MidiFile read;
        juce::MemoryInputStream input (stream.getData(), stream.getDataSize(), false);
        CHECK (read.readFrom (input) && read.getNumTracks() == 1 && read.getTimeFormat() == 960, "one track, 960 ppq");
        auto* track = read.getTrack (0);
        std::vector<juce::MidiMessage> ons;
        double tempo = 0.0, end = 0.0;
        int numerator = 0, denominator = 0;
        for (auto* e : *track)
        {
            if (e->message.isNoteOn())
                ons.push_back (e->message);
            if (e->message.isTempoMetaEvent())
                tempo = 60.0 / e->message.getTempoSecondsPerQuarterNote();
            if (e->message.isTimeSignatureMetaEvent())
                e->message.getTimeSignatureInfo (numerator, denominator);
            end = juce::jmax (end, e->message.getTimeStamp());
        }
        CHECK (ons.size() == 2 && ons[0].getNoteNumber() == 36 && ons[0].getVelocity() == 127 && ons[0].getTimeStamp() == 0.0
               && ons[1].getNoteNumber() == 42 && ons[1].getTimeStamp() == 18.0 * 20.0 && ons[1].getChannel() == kLoopMidiChannel,
               "notes at their swung positions");
        CHECK (std::abs (tempo - 90.0) < 0.01 && numerator == 3 && denominator == 4 && end == 3.0 * 960.0,
               "tempo, time signature, and as long as the pattern (" << end << ")");
    }
}

static void testPreview()
{
    SECTION ("Library preview");
    auto kit = Kit::makeEmpty();
    SampleMap samples;
    addTonePad (kit, samples, 0, 200.0, 0.5);

    PreviewSound pv;
    Layer l;
    l.sample = { "/mem/preview", {} };
    pv.pad.layers = { l };
    pv.pad.trigger = TriggerMode::NoteOn;      // ignored: previews are one-shots
    pv.pad.output = 3;                         // ignored: previews play on Main
    pv.samples[l.sample.toString()] = makeTone (700.0, 1.0);
    pv.id = 7;

    SamplerEngine engine;
    engine.prepare (44100.0);
    engine.startPreview (7);                   // arrives before its snapshot: waits for it
    render (engine, {}, 0.05, 44100.0);
    auto hits = engine.getPadHitCount (0);
    engine.setRuntime (buildRuntime (kit, &samples, nullptr, &pv));
    auto out = render (engine, {}, 0.5, 44100.0, 256, true);
    CHECK (std::abs (freqAt (out, 500) - 700.0) < 4, "preview plays once its snapshot is active (" << freqAt (out, 500) << " Hz)");
    CHECK (trackedAllocations.load() == 0, "no allocations while previewing");
    CHECK (engine.getPadHitCount (0) == hits, "previews don't count as pad hits");
    CHECK (engine.getSoundingPreview() == 7, "the sounding preview is reported (library play/stop button)");

    engine.stopPreview();
    out = render (engine, {}, 0.2, 44100.0);
    CHECK (rms (out.get (0, 0), 2000, 4000) < 1.0e-6, "stopPreview silences it");
    CHECK (engine.getSoundingPreview() == 0, "no preview reported after stopPreview");

    // A stale preview id never plays
    engine.startPreview (3);
    out = render (engine, {}, 0.2, 44100.0);
    CHECK (rms (out.get (0, 0), 0, 4000) < 1.0e-6, "stale preview ignored");
}

static void testLibrary()
{
    SECTION ("Library scan (read-only)");
    auto lib = workDir.getChildFile ("Library");
    lib.deleteRecursively();

    // An expansion archive (from testXpn), a program folder and plain sample folders
    lib.getChildFile ("Expansions").createDirectory();
    workDir.getChildFile ("Test Expansion.xpn").copyFileTo (lib.getChildFile ("Expansions/Test Expansion.xpn"));
    auto folderPack = lib.getChildFile ("Expansions/My Kit Folder");
    writeWav (folderPack.getChildFile ("Samples/FKick.wav"), { 150, 0.5f, 0.2 });
    folderPack.getChildFile ("Expansion.xml").replaceWithText ("<expansion><title>Folder Expansion</title></expansion>");
    writeWav (folderPack.getChildFile ("Samples/FSnare.wav"), { 350, 0.5f, 0.2 });
    folderPack.getChildFile ("Folder Kit.xpm").replaceWithText (
        makeXpmXml ("Folder Kit", { XPad { 1, { { "FKick" } } }, XPad { 2, { { "FSnare" } } } }, { { 1, 36 }, { 2, 38 } }));
    writeWav (lib.getChildFile ("One Shots/Kicks/Kick A.wav"), { 100, 0.5f, 0.1 });
    writeWav (lib.getChildFile ("One Shots/Kicks/Kick B.wav"), { 110, 0.5f, 0.1 });
    writeWav (lib.getChildFile ("One Shots/Snares/Snare A.wav"), { 300, 0.5f, 0.1 });
    lib.getChildFile ("One Shots/Kicks/._Kick A.wav").replaceWithText ("mac junk");
    lib.getChildFile ("One Shots/readme.txt").replaceWithText ("not audio");

    // Snapshot of every file so we can prove nothing is written
    std::map<juce::String, std::pair<juce::int64, juce::int64>> before;
    auto snapshot = [&lib]
    {
        std::map<juce::String, std::pair<juce::int64, juce::int64>> m;
        for (const auto& e : juce::RangedDirectoryIterator (lib, true, "*", juce::File::findFilesAndDirectories))
            m[e.getFile().getFullPathName()] = { e.getFile().getSize(), e.getFile().getLastModificationTime().toMilliseconds() };
        return m;
    };
    before = snapshot();

    int calls = 0;
    auto index = Library::scan (lib, nullptr, [&calls] (const juce::String&) { ++calls; return true; });
    CHECK (index.packs.size() == 4, "4 packs: archive, program folder, two sample folders (got " << (int) index.packs.size() << ")");

    const LibraryPack* xpn = nullptr;
    const LibraryPack* folder = nullptr;
    const LibraryPack* kicks = nullptr;
    for (auto& p : index.packs)
    {
        if (p.isArchive) xpn = &p;
        if (p.title == "Folder Expansion") folder = &p;
        if (p.title.endsWith ("Kicks")) kicks = &p;
    }
    CHECK (xpn != nullptr && xpn->title == "Test Expansion" && xpn->programs.size() == 2 && xpn->samples.size() == 2,
           "expansion: title, programs and samples from the archive");
    CHECK (folder != nullptr && folder->programs.size() == 1 && folder->samples.size() == 2, "program folder pack with its samples ("
           << (folder != nullptr ? folder->programs.joinIntoString (",") + " / " + folder->samples.joinIntoString (",") : juce::String ("missing")) << ")");
    CHECK (kicks != nullptr && kicks->samples.size() == 2, "sample folder without junk files");
    CHECK (index.numPrograms() == 3 && index.numSamples() == 7, "counts: " << index.numPrograms() << " programs, " << index.numSamples() << " samples");
    CHECK (calls > 0, "progress callback polled");

    if (xpn != nullptr && folder != nullptr && kicks != nullptr)
    {
        // Samples from different packs load and can be mixed on one kit
        juce::String error;
        auto a = loadSample (xpn->sampleRef (0), error);
        auto b = loadSample (kicks->sampleRef (0), error);
        CHECK (a != nullptr && b != nullptr, "samples load from an archive and from a folder: " << error);

        auto loc = folder->programLocation (0);
        auto r = KitLoader::loadProgram (loc);
        CHECK (r.ok && r.kit.countSamples() == 2, "program from the library loads: " << r.error);

        auto xr = KitLoader::loadProgram (xpn->programLocation (0));
        CHECK (xr.ok && xr.kit.countSamples() == 2, "program inside the library archive loads");
    }

    // Cache round trip, and unchanged archives are reused on rescan
    auto cacheXml = index.toXml();
    auto restored = LibraryIndex::fromXml (*cacheXml);
    CHECK (restored.packs.size() == index.packs.size() && restored.numSamples() == index.numSamples()
           && restored.packs[0].title == index.packs[0].title, "library index XML round trip");
    for (auto& p : restored.packs)
        if (p.isArchive)
            p.programs.add ("marker.xpm");    // only present if the cached entry is reused
    auto again = Library::scan (lib, &restored);
    bool reused = false;
    for (auto& p : again.packs)
        if (p.isArchive)
            reused = p.programs.contains ("marker.xpm");
    CHECK (reused, "unchanged archive taken from the cache");

    // Cancelling stops early
    // Several library folders: merged; a folder inside another one isn't listed twice
    {
        auto second = workDir.getChildFile ("library2");
        second.getChildFile ("Claps").createDirectory();
        writeWav (second.getChildFile ("Claps/clap1.wav"), { 900.0, 0.5f, 0.05 });
        juce::Array<juce::File> roots { lib, second, lib.getChildFile ("Expansions"), workDir.getChildFile ("gone") };
        auto merged = Library::scan (roots, &restored);
        CHECK ((int) merged.packs.size() == (int) index.packs.size() + 1 && merged.numSamples() == index.numSamples() + 1,
               "two library folders merge into one index (got " << (int) merged.packs.size() << " packs)");
        CHECK (merged.roots == roots, "the index keeps every folder");
        auto mergedBack = LibraryIndex::fromXml (*merged.toXml());
        CHECK (mergedBack.roots == roots && mergedBack.packs.size() == merged.packs.size(), "the cache keeps every folder");
        auto oldCache = merged.toXml();
        while (auto* r = oldCache->getChildByName ("Root"))
            oldCache->removeChildElement (r, true);
        CHECK (LibraryIndex::fromXml (*oldCache).roots == juce::Array<juce::File> { lib }, "a cache from before multiple folders keeps its folder");
        second.deleteRecursively();
    }

    auto cancelled = Library::scan (lib, nullptr, [] (const juce::String&) { return false; });
    CHECK (cancelled.packs.size() < index.packs.size(), "scan can be cancelled");

    CHECK (snapshot() == before, "scanning and loading never modify the library");
}

static void testUserFiles()
{
    SECTION ("Recent files");
    {
        juce::PropertiesFile::Options o;
        juce::PropertiesFile props (workDir.getChildFile ("recent-test.xml"), o);
        CHECK (Recents::list (props).isEmpty(), "no recents at first");
        for (int i = 0; i < 14; ++i)
            Recents::add (props, workDir.getChildFile ("kit" + juce::String (i) + ".xpm"));
        auto list = Recents::list (props);
        CHECK (list.size() == 12, "at most 12 recents (" << list.size() << ")");
        CHECK (list[0].endsWith ("kit13.xpm") && list[11].endsWith ("kit2.xpm"), "newest first, oldest dropped");
        Recents::add (props, workDir.getChildFile ("kit5.xpm"));
        list = Recents::list (props);
        CHECK (list.size() == 12 && list[0].endsWith ("kit5.xpm") && list.indexOf (list[0], false, 1) < 0, "reopening moves it to the top, once");
    }

    SECTION ("Config folder and presets");
    auto configDir = workDir.getChildFile ("config");
    CHECK (UserFiles::configDirectory() == configDir, "KAIA_CONFIG_DIR override");
    CHECK (UserFiles::presetsDirectory().isAChildOf (configDir) && UserFiles::settingsFile().isAChildOf (configDir), "everything inside the config folder");

   #if JUCE_LINUX
    {
        // XDG locations (and legacy migration) with a fake home
        auto home = workDir.getChildFile ("home");
        auto oldHome = juce::SystemStats::getEnvironmentVariable ("HOME", {});
        auto oldXdg = juce::SystemStats::getEnvironmentVariable ("XDG_CONFIG_HOME", {});
        auto hadXdg = std::getenv ("XDG_CONFIG_HOME") != nullptr;
        setenv ("HOME", home.getFullPathName().toRawUTF8(), 1);
        unsetenv ("KAIA_CONFIG_DIR");
        unsetenv ("XDG_CONFIG_HOME");
        CHECK (UserFiles::configDirectory() == home.getChildFile (".config/kaia"), "Linux default: ~/.config/kaia ("
               << UserFiles::configDirectory().getFullPathName() << ")");
        setenv ("XDG_CONFIG_HOME", workDir.getChildFile ("xdg").getFullPathName().toRawUTF8(), 1);
        CHECK (UserFiles::configDirectory() == workDir.getChildFile ("xdg/kaia"), "honours XDG_CONFIG_HOME");
        setenv ("XDG_CONFIG_HOME", "relative/path", 1);
        CHECK (UserFiles::configDirectory() == home.getChildFile (".config/kaia"), "ignores a relative XDG_CONFIG_HOME");
        unsetenv ("XDG_CONFIG_HOME");

        // Kaia 1.0 wrote ~/Kaia/Kaia.settings: it moves to ~/.config/kaia/settings.xml
        home.getChildFile ("Kaia/Kaia.settings").create();
        home.getChildFile ("Kaia/Kaia.settings").replaceWithText ("<PROPERTIES><VALUE name=\"recent\" val=\"x\"/></PROPERTIES>");
        UserFiles::migrateLegacySettings();
        CHECK (home.getChildFile (".config/kaia/settings.xml").loadFileAsString().contains ("recent"), "legacy settings migrated");
        CHECK (! home.getChildFile ("Kaia").exists(), "empty legacy ~/Kaia folder removed");

        home.getChildFile ("Kaia").createDirectory();
        home.getChildFile ("Kaia/Kaia.settings").replaceWithText ("old");
        home.getChildFile ("Kaia/mine.txt").replaceWithText ("user file");
        UserFiles::migrateLegacySettings();
        CHECK (home.getChildFile ("Kaia/mine.txt").existsAsFile() && ! home.getChildFile ("Kaia/Kaia.settings").exists(),
               "legacy folder kept when it holds other files");
        CHECK (home.getChildFile (".config/kaia/settings.xml").loadFileAsString().contains ("recent"), "existing settings not overwritten");

        setenv ("HOME", oldHome.toRawUTF8(), 1);
        if (hadXdg)
            setenv ("XDG_CONFIG_HOME", oldXdg.toRawUTF8(), 1);
        setenv ("KAIA_CONFIG_DIR", configDir.getFullPathName().toRawUTF8(), 1);
    }
   #endif

    // Presets
    auto kit = Kit::makeEmpty();
    Layer l;
    l.sample = { workDir.getChildFile ("Library/One Shots/Kicks/Kick A.wav").getFullPathName(), {} };
    l.name = "Kick A";
    kit.pads[0].layers = { l };
    kit.pads[0].tuneSemis = -2.0f;
    Layer x;
    x.sample = { workDir.getChildFile ("Test Expansion.xpn").getFullPathName(), "[Samples]/XSnare.wav" };
    kit.pads[1].layers = { x };

    juce::String error;
    juce::File saved;
    CHECK (Presets::save (kit, "My Mix", error, &saved), "save preset: " << error);
    CHECK (saved == UserFiles::presetsDirectory().getChildFile ("My Mix.kaiapreset"), "preset file in the presets folder");
    CHECK (Presets::save (kit, "../../escape/attempt", error, &saved) && saved.isAChildOf (UserFiles::presetsDirectory()),
           "preset names can't leave the presets folder (" << saved.getFullPathName() << ")");
    auto list = Presets::list();
    CHECK (list.size() == 2, "presets listed (" << (int) list.size() << ")");

    Kit loaded;
    CHECK (Presets::load (UserFiles::presetsDirectory().getChildFile ("My Mix.kaiapreset"), loaded, error), "load preset: " << error);
    CHECK (loaded.name == "My Mix" && loaded.pads[0].tuneSemis == -2.0f && loaded.pads[1].layers[0].sample == x.sample,
           "preset keeps pads and references into the archive");
    auto r = KitLoader::reloadKit (loaded);
    CHECK (r.ok && r.kit.countSamples() == 2 && r.kit.countMissing() == 0, "preset samples load from file and archive");

    auto outside = workDir.getChildFile ("outside.kaiapreset");
    outside.replaceWithText ("x");
    CHECK (! Presets::remove (outside) && outside.existsAsFile(), "remove() refuses files outside the presets folder");
    CHECK (Presets::remove (UserFiles::presetsDirectory().getChildFile ("My Mix.kaiapreset")), "remove preset");
    CHECK (! Presets::load (outside, loaded, error), "non-preset rejected: " << error);
}

//==============================================================================
//==============================================================================
// Seed inputs for the fuzz targets (Tests/Fuzz): one valid file of every kind the fixtures make.
static void writeFuzzCorpus (const juce::File& root)
{
    auto put = [&] (const juce::String& target, const juce::String& name, const juce::MemoryBlock& mb)
    {
        auto dir = root.getChildFile (target);
        dir.createDirectory();
        dir.getChildFile (name).replaceWithData (mb.getData(), mb.getSize());
    };
    auto text = [] (const juce::String& s) { return juce::MemoryBlock (s.toRawUTF8(), s.getNumBytesAsUTF8()); };

    std::vector<XPad> pads { XPad { 1, { { "Kick" }, { "Kick Hard", 100, 127 } } },
                             XPad { 2, { { "Snare" } }, 2, 1, 1, true, 0.9, 0.2, 3, false, 0.5, 2, 0.4 } };
    put ("xpm", "drum.xpm", text (makeXpmXml ("Drum", pads, { { 1, 36 }, { 2, 38 } }, false, false)));
    put ("xpm", "keygroup.xpm", text (makeXpmXml ("Keys", { XPad { 1, { { "Piano C3" } } } }, {}, true)));
    put ("xpm", "mpc3.xpm", makeXpmJson ("Json Kit"));

    put ("pgm", "mpc1000.pgm", makePgm1000 ({ { 0, 0, "BD_SOFT", 0, 70, 0 }, { 0, 1, "BD_HARD", 71, 127, 0 },
                                              { 1, 0, "SNARE", 0, 127, 0 } }, { { 0, 36 }, { 1, 38 } }, 1));
    put ("pgm", "mpc2000xl.pgm", makePgm2000 ({ "KICK1", "SNARE1", "SNARE2" }, { { 36, 0 }, { 38, 1 }, { 40, 2 } },
                                              { { 0, 36 }, { 1, 38 } }, 38, 40));
    put ("pgm", "mpc3000.pgm", makePgm3000 ({ "BD3000" }, { { 37, 0 } }));

    put ("snd", "mpc2000xl.snd", makeSnd2000 ("KICK1", { 110, 0.5f, 0.05 }, 120));
    put ("snd", "mpc2000xl-stereo.snd", makeSnd2000 ("ST", { 110, 0.5f, 0.05, 2 }));
    put ("snd", "mpc3000.snd", makeSnd3000 ("BD3000", { 130, 0.5f, 0.05 }));

    put ("audio", "mono16.wav", makeWav ({ 220, 0.5f, 0.02 }));
    put ("audio", "stereo24.wav", makeWav ({ 220, 0.5f, 0.02, 2, 48000.0, 24 }));
    {
        // WAV with a smpl chunk (root note + loop), which Kaia reads
        juce::StringPairArray meta;
        meta.set ("MidiUnityNote", "60");
        meta.set ("NumSampleLoops", "1");
        meta.set ("Loop0Type", "0");
        meta.set ("Loop0Start", "100");
        meta.set ("Loop0End", "800");
        juce::MemoryBlock mb;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (new juce::MemoryOutputStream (mb, false), 44100.0, 1, 16, meta, 0));
        juce::AudioBuffer<float> buf (1, 1000);
        for (int i = 0; i < 1000; ++i)
            buf.setSample (0, i, 0.3f * (float) std::sin (0.05 * i));
        writer->writeFromAudioSampleBuffer (buf, 0, 1000);
        writer.reset();
        put ("audio", "loop.wav", mb);
    }

    juce::ZipFile::Builder builder;
    auto add = [&] (const juce::String& path, const juce::MemoryBlock& mb, int compression = 9)
    {
        builder.addEntry (new juce::MemoryInputStream (mb, true), compression, path, juce::Time());
    };
    add ("Expansion.xml", text ("<?xml version=\"1.0\"?><expansion version=\"2.0.0.0\"><title>Fuzz</title>"
                                "<manufacturer>Kaia</manufacturer><img>Cover.png</img></expansion>"));
    add ("[Samples]/Kick.wav", makeWav ({ 120, 0.5f, 0.01 }));
    add ("[Samples]/Snare.wav", makeWav ({ 330, 0.5f, 0.01 }), 0);
    add ("Kits/Kit.xpm", text (makeXpmXml ("Kit", { XPad { 1, { { "Kick" } } }, XPad { 2, { { "Snare" } } } }, {}, false, false)));
    add ("Cover.png", juce::MemoryBlock ("cover", 5));
    juce::MemoryOutputStream zip;
    builder.writeToStream (zip, nullptr);
    put ("xpn", "pack.xpn", zip.getMemoryBlock());

    std::cout << "fuzz corpus written to " << root.getFullPathName() << "\n";
}

//==============================================================================
// Renders one block-sized chunk with a single MIDI message on a given channel
static Render renderWithMessage (SamplerEngine& engine, const juce::MidiMessage& m, double seconds)
{
    Render r;
    const int block = 256;
    r.numSamples = (int) (seconds * 44100.0);
    r.ch.assign (SamplerEngine::kNumOutputs * 2, std::vector<float> ((size_t) r.numSamples + (size_t) block, 0.0f));
    juce::MidiBuffer midi;
    OutputBus outs[SamplerEngine::kNumOutputs];
    for (int pos = 0; pos < r.numSamples; pos += block)
    {
        auto n = juce::jmin (block, r.numSamples - pos);
        midi.clear();
        if (pos == 0)
            midi.addEvent (m, 0);
        for (int o = 0; o < SamplerEngine::kNumOutputs; ++o)
            outs[o] = { r.get (o, 0) + pos, r.get (o, 1) + pos };
        engine.process (outs, n, midi);
    }
    return r;
}

static void testKeys()
{
    SECTION ("Keys mode");
    Keys keys;
    CHECK (juce::String (scales()[(size_t) keys.scale].name) == "Minor" && keys.root == 0 && keys.octave == 3, "default: C minor, pad 1 = C3");
    CHECK (keys.noteForSlot (0) == 60 && keys.noteForSlot (1) == 62 && keys.noteForSlot (2) == 63 && keys.noteForSlot (6) == 70
            && keys.noteForSlot (7) == 72 && keys.noteForSlot (15) == 86, "minor scale climbs the pads row by row");
    keys.scale = findScale ("Chromatic");
    keys.root = 9;
    keys.octave = 1;
    CHECK (keys.noteForSlot (0) == 45 && keys.noteForSlot (15) == 60, "chromatic from A1: 16 semitones");
    keys.scale = findScale ("minor pentatonic");
    keys.root = 0;
    keys.octave = 3;
    CHECK (keys.noteForSlot (5) == 72 && keys.noteForSlot (1) == 63, "pentatonic: 5 notes per octave");
    CHECK (keys.degreeOf (67) == 4 && keys.degreeOf (61) == 0 && keys.isRoot (48) && ! keys.isRoot (50), "scale degrees and roots");
    keys.octave = Keys::kMaxOctave;
    CHECK (keys.noteForSlot (15) == -1 && keys.noteForSlot (0) == 120, "notes past 127 are left out");
    CHECK (keyName (1) == "C#" && keyName (11) == "B", "key names");

    keys = {};
    keys.root = 2; keys.scale = findScale ("Dorian"); keys.octave = 1; keys.midiChannel = 5; keys.output = 3; keys.volumeDb = -4.5f; keys.ringOut = true;
    CHECK (Keys::fromXml (*keys.toXml()) == keys, "Keys settings survive the state XML");
    auto bad = keys.toXml();
    bad->setAttribute ("scale", "Nonsense");
    bad->setAttribute ("octave", 99);
    auto fixed = Keys::fromXml (*bad);
    CHECK (fixed.scale == Keys::kDefaultScale && fixed.octave == Keys::kMaxOctave, "unknown scales and wild octaves fall back");

    // A drum kit (A01 200 Hz) plus an instrument made from a 220 Hz pad
    auto kit = Kit::makeEmpty();
    SampleMap samples;
    addTonePad (kit, samples, 0, 200.0, 1.0);
    addTonePad (kit, samples, 1, 220.0, 2.0);
    auto instrument = instrumentFromPad (kit.pads[1], "tone");
    CHECK (instrument.isKeygroupProgram && instrument.pads.size() == 1 && instrument.pads[0].noteLow == 0
            && instrument.pads[0].noteHigh == 127 && instrument.pads[0].keyTrack, "a pad becomes one zone over every key");

    Keys k;
    InstrumentSound sound { &instrument, &samples, k };
    auto rt = buildRuntime (kit, &samples, nullptr, nullptr, false, {}, &sound);
    CHECK (rt->instrument.size() == 1 && rt->instrument[0].trigger == TriggerMode::NoteOn, "held notes: note-on zones");
    CHECK (rt->padsForNote[(size_t) kit.pads[1].note].size() == 1, "the drum kit is untouched");

    SamplerEngine engine;
    engine.prepare (44100.0);
    engine.setRuntime (buildRuntime (kit, &samples, nullptr, nullptr, false, {}, &sound));
    engine.keyNoteOn (72, 110);
    auto out = render (engine, {}, 0.3, 44100.0);
    CHECK (std::abs (freqAt (out, 1000) - 440.0) < 4, "key C4 plays the pad an octave up (root C3)");
    CHECK (engine.getKeyHitCount (72) == 1 && engine.getKeyVoiceCount (72) == 1, "per-key feedback");
    engine.keyNoteOff (72);
    out = render (engine, {}, 0.3, 44100.0);
    CHECK (rms (out.get (0, 0), 6000, 4000) < 1.0e-5, "letting go of the key stops the note");
    reset (engine);

    engine.keyNoteOn (67, 110);
    out = render (engine, {}, 0.2, 44100.0);
    CHECK (std::abs (freqAt (out, 1000) - 220.0 * std::pow (2.0, 7.0 / 12.0)) < 4, "G3 plays a fifth up");
    reset (engine);

    // Drums and keys together: a drum hit doesn't choke the instrument, a drum note-off doesn't release it
    kit.pads[0].muteTargets = { 64, -1, -1, -1 };
    kit.pads[0].muteGroup = 1;
    engine.setRuntime (buildRuntime (kit, &samples, nullptr, nullptr, false, {}, &sound));
    engine.keyNoteOn (64, 110);
    out = render (engine, { { 2000, kit.pads[0].note, 120 }, { 4000, 64, 0 } }, 0.4, 44100.0);
    CHECK (engine.getKeyVoiceCount (64) == 1, "drum mute targets and note-offs leave the instrument alone");
    CHECK (rms (out.get (0, 0), 8000, 4000) > 0.05, "drums and keys sound together");
    engine.keyNoteOff (64);
    reset (engine);

    // Ring out: notes play to their end
    k.ringOut = true;
    sound.keys = k;
    engine.setRuntime (buildRuntime (kit, &samples, nullptr, nullptr, false, {}, &sound));
    engine.keyNoteOn (60, 110);
    render (engine, {}, 0.05, 44100.0);
    engine.keyNoteOff (60);
    out = render (engine, {}, 0.3, 44100.0);
    CHECK (rms (out.get (0, 0), 6000, 4000) > 0.05, "ring out: a released note keeps playing");
    reset (engine);

    // The MIDI channel plays the instrument chromatically; other channels play the drums
    k.ringOut = false;
    k.midiChannel = 2;
    sound.keys = k;
    engine.setRuntime (buildRuntime (kit, &samples, nullptr, nullptr, false, {}, &sound));
    auto drumHits = engine.getPadHitCount (0);
    out = renderWithMessage (engine, juce::MidiMessage::noteOn (2, kit.pads[0].note, (juce::uint8) 100), 0.2);
    CHECK (std::abs (freqAt (out, 1000) - 220.0 * std::pow (2.0, (kit.pads[0].note - 60) / 12.0)) < 4, "notes on the Keys channel play the instrument");
    CHECK (engine.getPadHitCount (0) == drumHits, "...and not the drum pad");
    renderWithMessage (engine, juce::MidiMessage::noteOff (2, kit.pads[0].note), 0.2);
    reset (engine);
    out = renderWithMessage (engine, juce::MidiMessage::noteOn (1, kit.pads[0].note, (juce::uint8) 100), 0.2);
    CHECK (std::abs (freqAt (out, 1000) - 200.0) < 3 && engine.getPadHitCount (0) == drumHits + 1, "other channels still play the drums");
    reset (engine);

    // Output and volume
    k.midiChannel = 0;
    k.output = 2;
    k.volumeDb = -6.0f;
    sound.keys = k;
    engine.setRuntime (buildRuntime (kit, &samples, nullptr, nullptr, false, {}, &sound));
    engine.keyNoteOn (60, 127);
    out = render (engine, {}, 0.2, 44100.0);
    CHECK (rms (out.get (0, 0), 2000, 4000) < 1.0e-6 && std::abs (rms (out.get (2, 0), 2000, 4000) - 0.5 / std::sqrt (2.0) * 0.501) < 0.01,
           "the instrument plays on its output at its volume");
    engine.keyNoteOff (60);
    reset (engine);

    // A keygroup program: each key plays its own zone
    Kit kg;
    kg.isKeygroupProgram = true;
    kg.pads.resize (2);
    addTonePad (kg, samples, 0, 100.0, 1.0);
    addTonePad (kg, samples, 1, 300.0, 1.0);
    kg.pads[0].noteLow = 0;  kg.pads[0].noteHigh = 59;  kg.pads[0].keyTrack = true; kg.pads[0].rootNote = 48;
    kg.pads[1].noteLow = 60; kg.pads[1].noteHigh = 127; kg.pads[1].keyTrack = true; kg.pads[1].rootNote = 72;
    k = {};
    InstrumentSound kgSound { &kg, &samples, k };
    engine.setRuntime (buildRuntime (kit, &samples, nullptr, nullptr, false, {}, &kgSound));
    engine.keyNoteOn (72, 100);
    out = render (engine, {}, 0.2, 44100.0);
    CHECK (std::abs (freqAt (out, 1000) - 300.0) < 4, "keygroup instrument: the upper zone at its root");
    engine.keyNoteOff (72);
    reset (engine);
    engine.keyNoteOn (36, 100);
    out = render (engine, {}, 0.2, 44100.0);
    CHECK (std::abs (freqAt (out, 1000) - 50.0) < 3, "keygroup instrument: the lower zone an octave below its root");
    engine.keyNoteOff (36);
    reset (engine);

    // Playing keys never allocates on the audio thread
    trackedAllocations = 0;
    for (int n = 0; n < 16; ++n)
        engine.keyNoteOn (48 + n, 100);
    render (engine, { { 100, kit.pads[0].note, 100 } }, 0.3, 44100.0, 128, true);
    for (int n = 0; n < 16; ++n)
        engine.keyNoteOff (48 + n);
    render (engine, {}, 0.1, 44100.0, 128, true);
    CHECK (trackedAllocations.load() == 0, "keys don't allocate on the audio thread");
}

//==============================================================================
// Regression checks for defects found in the December 2026 audit
static juce::MemoryBlock wavWithChannelCount (int channels)
{
    auto mb = makeWav ({ 200, 0.3f, 0.2 });
    auto* d = static_cast<char*> (mb.getData());
    for (size_t i = 12; i + 12 < mb.getSize(); ++i)
        if (std::memcmp (d + i, "fmt ", 4) == 0)
        {
            d[i + 10] = (char) (channels & 0xff);
            d[i + 11] = (char) ((channels >> 8) & 0xff);
            break;
        }
    return mb;
}

static void testDamagedValues()
{
    SECTION ("Damaged values and files");
    auto kit = Kit::makeEmpty();
    SampleMap samples;
    addTonePad (kit, samples, 0, 200.0, 0.3);
    addTonePad (kit, samples, 1, 300.0, 0.3);
    kit.pads[1].layers[0].loop = true;
    kit.pads[1].trigger = TriggerMode::NoteOn;
    kit.pads[1].filter = FilterType::LP24;

    // Numbers that aren't numbers, or far out of range, in every setting of a saved kit
    for (auto* value : { "nan", "inf", "-inf", "1e30", "-1e30" })
    {
        auto xml = kit.toXml();
        for (auto* name : { "volumeDb", "tune", "bendRange" })
            xml->setAttribute (name, value);
        for (auto* pad : xml->getChildWithTagNameIterator ("Pad"))
        {
            for (auto* name : { "volumeDb", "pan", "tune", "velToLevel", "attack", "hold", "decay", "sustain", "release", "cutoff", "resonance", "velToCutoff" })
                pad->setAttribute (name, value);
            for (auto* layer : pad->getChildWithTagNameIterator ("Layer"))
                for (auto* name : { "gainDb", "pan", "tune" })
                    layer->setAttribute (name, value);
        }
        auto back = Kit::fromXml (*xml);
        bool finite = std::isfinite (back.volumeDb) && std::isfinite (back.tuneSemis) && std::isfinite (back.pitchBendRange);
        for (auto& p : back.pads)
        {
            for (auto v : { p.volumeDb, p.pan, p.tuneSemis, p.velToLevel, p.env.attackMs, p.env.holdMs, p.env.decayMs, p.env.sustain,
                            p.env.releaseMs, p.cutoffHz, p.resonance, p.velToCutoff })
                finite = finite && std::isfinite (v) && std::abs (v) < 1.0e7f;
            for (auto& l : p.layers)
                finite = finite && std::isfinite (l.gainDb) && std::isfinite (l.pan) && std::isfinite (l.tuneSemis) && std::abs (l.tuneSemis) < 1000.0f;
        }
        CHECK (finite, "a kit with \"" << value << "\" for its settings gets usable ones");
        if (! finite)
            continue;   // (rendering it could read outside the sample)

        SamplerEngine engine;
        engine.prepare (44100.0);
        engine.setRuntime (buildRuntime (back, &samples));
        auto out = render (engine, { { 0, kit.pads[0].note, 100 }, { 0, kit.pads[1].note, 100 }, { 4000, kit.pads[1].note, 0 } }, 0.5, 44100.0);
        bool sane = true;
        for (int i = 0; i < out.numSamples; ++i)
            sane = sane && std::isfinite (out.get (0, 0)[i]) && std::isfinite (out.get (0, 1)[i]);
        CHECK (sane, "and plays without breaking the output (" << value << ")");
    }

    // The same from a program file
    {
        auto dir = workDir.getChildFile ("Damaged");
        writeWav (dir.getChildFile ("Tone.wav"), { 200, 0.3f, 0.3 });
        auto text = makeXpmXml ("Damaged", { XPad { 1, { { "Tone" } } } }, { { 1, 36 } });
        for (auto* tag : { "Volume", "Pan", "Pitch", "VolumeRelease", "VolumeDecay", "Cutoff", "Resonance", "TuneFine", "TuneCoarse" })
        {
            auto open = "<" + juce::String (tag) + ">", close = "</" + juce::String (tag) + ">";
            juce::String result;
            auto rest = text;
            while (rest.contains (open))
            {
                result << rest.upToFirstOccurrenceOf (open, true, false) << "nan" << close;
                rest = rest.fromFirstOccurrenceOf (open, false, false).fromFirstOccurrenceOf (close, false, false);
            }
            text = result + rest;
        }
        auto file = dir.getChildFile ("Damaged.xpm");
        file.replaceWithText (text);
        auto r = loadFile (file);
        CHECK (r.ok && r.kit.countSamples() == 1, "a program with \"nan\" values loads: " << r.error);
        bool finite = std::isfinite (r.kit.volumeDb) && std::isfinite (r.kit.tuneSemis);
        for (auto& p : r.kit.pads)
        {
            for (auto v : { p.volumeDb, p.pan, p.tuneSemis, p.velToLevel, p.env.attackMs, p.env.holdMs, p.env.decayMs, p.env.sustain,
                            p.env.releaseMs, p.cutoffHz, p.resonance, p.velToCutoff })
                finite = finite && std::isfinite (v);
            for (auto& l : p.layers)
                finite = finite && std::isfinite (l.gainDb) && std::isfinite (l.pan) && std::isfinite (l.tuneSemis);
        }
        CHECK (finite, "and its settings are usable");
    }

    // A WAV whose header claims an absurd number of channels
    for (auto channels : { 0, 200, 0x7fff, 0xffff })
    {
        auto file = workDir.getChildFile ("Damaged/Channels.wav");
        auto mb = wavWithChannelCount (channels);
        file.replaceWithData (mb.getData(), mb.getSize());
        juce::String error;
        CHECK (loadSample ({ file.getFullPathName(), {} }, error) == nullptr && error.isNotEmpty(), "a WAV with " << channels << " channels is refused");
    }

    // SysEx on the MIDI input is skipped (JUCE would allocate for it, with malloc, which isn't counted here)
    {
        SamplerEngine engine;
        engine.prepare (44100.0);
        engine.setRuntime (buildRuntime (kit, &samples));
        render (engine, {}, 0.05, 44100.0);
        juce::uint8 dump[600] = {};
        juce::MidiBuffer midi;
        midi.ensureSize (4096);
        midi.addEvent (juce::MidiMessage::createSysExMessage (dump, (int) sizeof (dump)), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, kit.pads[0].note, (juce::uint8) 100), 10);
        std::vector<float> l (512), r (512);
        OutputBus outs[SamplerEngine::kNumOutputs];
        for (auto& o : outs)
            o = { l.data(), r.data() };
        engine.process (outs, 512, midi);
        CHECK (engine.getActiveVoiceCount() == 1, "notes in the same block as a SysEx dump play");
    }
}

static void testVoiceLimits()
{
    SECTION ("Polyphony and voice stealing");
    auto kit = Kit::makeEmpty();
    SampleMap samples;
    addTonePad (kit, samples, 0, 200.0, 2.0);
    kit.pads[0].layers.push_back (kit.pads[0].layers[0]);     // two layers that play together
    kit.pads[0].polyphony = 2;
    auto note = kit.pads[0].note;

    SamplerEngine engine;
    engine.prepare (44100.0);
    engine.setRuntime (buildRuntime (kit, &samples));
    render (engine, { { 0, note, 100 }, { 4410, note, 100 } }, 0.3, 44100.0);
    CHECK (engine.getPadVoiceCount (0) == 4, "polyphony 2 keeps two hits of a pad with two layers (" << engine.getPadVoiceCount (0) << " voices)");
    render (engine, { { 0, note, 100 } }, 0.1, 44100.0);
    CHECK (engine.getPadVoiceCount (0) == 4, "a third hit cuts the oldest one, both layers (" << engine.getPadVoiceCount (0) << " voices)");

    // More notes than voices: the oldest fades out instead of stopping dead
    auto full = Kit::makeEmpty();
    SampleMap fullSamples;
    addTonePad (full, fullSamples, 0, 50.0, 3.0);
    full.pads[0].volumeDb = -30.0f;
    full.pads[1] = full.pads[0];
    full.pads[1].note = defaultPadNote (1);
    full.pads[1].mute = false;
    full.pads[1].volumeDb = -90.0f;
    SamplerEngine busy;
    busy.prepare (44100.0);
    busy.setRuntime (buildRuntime (full, &fullSamples));
    // One audible note (the oldest), then enough nearly silent ones to use every voice
    std::vector<Ev> events { { 0, full.pads[0].note, 127 } };
    for (int i = 0; i < SamplerEngine::kMaxVoices + 8; ++i)
        events.push_back ({ 3000 + i * 10, full.pads[1].note, 127 });
    auto out = render (busy, events, 0.3, 44100.0);
    auto* d = out.get (0, 0);
    float normal = 0.0f, worst = 0.0f;
    for (int i = 100; i < 3000; ++i)
        normal = juce::jmax (normal, std::abs (d[i] - d[i - 1]));
    for (int i = 3000; i < out.numSamples; ++i)
        worst = juce::jmax (worst, std::abs (d[i] - d[i - 1]));
    CHECK (worst < normal * 5.0f, "a stolen voice fades out: no click (step " << worst << ", normally " << normal << ")");
    CHECK (std::abs (d[out.numSamples - 1]) < 0.002f && busy.getActiveVoiceCount() <= SamplerEngine::kMaxVoices, "and it is gone afterwards ("
             << busy.getActiveVoiceCount() << " voices)");
}

static void testLoopTiming()
{
    SECTION ("Loop tab: hits on block boundaries");
    auto kit = Kit::makeEmpty();
    SampleMap samples;
    Loop loop;
    loop.output = LoopOutput::Midi;
    for (int s = 0; s < loop.numSteps(); ++s)
        loop.setCell (0, s, 100);

    // Far into a long project, with block sizes that end right on the steps and others
    for (auto rate : { 44100.0, 48000.0, 96000.0 })
        for (auto bpm : { 120.0, 125.0, 97.3 })
            for (auto block : { 64, 250, 480, 500, 512 })
                for (auto startPpq : { 0.0, 4000.0, 40000.0 })
                {
                    SamplerEngine engine;
                    engine.prepare (rate);
                    engine.setRuntime (buildRuntime (kit, &samples));
                    engine.setLoop (LoopRuntime::build (loop));
                    engine.setLoopTempo (120.0, true);
                    engine.setLoopPlaying (true);
                    std::vector<float> l ((size_t) block), r ((size_t) block);
                    OutputBus outs[SamplerEngine::kNumOutputs];
                    for (auto& o : outs)
                        o = { l.data(), r.data() };
                    const auto total = (juce::int64) (rate * 10.0);
                    int hits = 0;
                    double lastHit = -1.0, minGap = 1.0e9, maxGap = 0.0;
                    const auto stepSamples = rate * 60.0 / bpm / 4.0;
                    for (juce::int64 pos = 0; pos < total; pos += block)
                    {
                        HostTransport t;
                        t.hasPosition = true;
                        t.playing = true;
                        t.bpm = bpm;
                        t.ppq = startPpq + (double) pos * bpm / 60.0 / rate;
                        engine.setHostTransport (t);
                        juce::MidiBuffer in, midiOut;
                        engine.process (outs, block, in);
                        engine.writeLoopMidi (midiOut);
                        for (const auto m : midiOut)
                            if (m.getMessage().isNoteOn())
                            {
                                auto at = (double) (pos + m.samplePosition);
                                if (lastHit >= 0.0)
                                {
                                    minGap = juce::jmin (minGap, at - lastHit);
                                    maxGap = juce::jmax (maxGap, at - lastHit);
                                }
                                lastHit = at;
                                ++hits;
                            }
                    }
                    auto blocks = (total + block - 1) / block;
                    auto expected = (int) std::ceil ((double) (blocks * block) / stepSamples - 1.0e-6);
                    CHECK (std::abs (hits - expected) <= 1 && minGap > stepSamples - 2.0 && maxGap < stepSamples + 2.0,
                           "every step once: " << rate << " Hz, " << bpm << " BPM, blocks of " << block << " from beat " << startPpq << " ("
                                               << hits << " hits, " << expected << " expected, gaps " << minGap << ".." << maxGap << " of " << stepSamples << ")");
                }

    // The host's tempo rises while the loop plays: still every step once, and in time with the host
    {
        SamplerEngine engine;
        engine.prepare (48000.0);
        engine.setRuntime (buildRuntime (kit, &samples));
        engine.setLoop (LoopRuntime::build (loop));
        engine.setLoopTempo (120.0, true);
        engine.setLoopPlaying (true);
        std::vector<float> l (512), r (512);
        OutputBus outs[SamplerEngine::kNumOutputs];
        for (auto& o : outs)
            o = { l.data(), r.data() };
        double ppq = 16.0, worst = 0.0;
        int hits = 0;
        for (int b = 0; b < 3000; ++b)
        {
            HostTransport t;
            t.hasPosition = true;
            t.playing = true;
            t.bpm = 90.0 + 60.0 * b / 3000.0;
            t.ppq = ppq;
            engine.setHostTransport (t);
            juce::MidiBuffer in, midiOut;
            engine.process (outs, 512, in);
            engine.writeLoopMidi (midiOut);
            const auto end = ppq + 512.0 / 48000.0 * (t.bpm + 0.01) / 60.0;    // the tempo rises within the block too
            for (const auto m : midiOut)
                if (m.getMessage().isNoteOn())
                {
                    auto at = ppq + (end - ppq) * m.samplePosition / 512.0;
                    worst = juce::jmax (worst, std::abs (at - (16.0 + 0.25 * hits)));
                    ++hits;
                }
            ppq = end;
        }
        CHECK (hits == (int) std::ceil ((ppq - 16.0) * 4.0), "a tempo ramp loses and doubles no hits (" << hits << ")");
        CHECK (worst < 0.002, "and the loop stays with the host (" << worst << " beats off at most)");
    }

    // An empty block (some hosts send them to pass parameters) leaves the loop alone
    {
        SamplerEngine engine;
        engine.prepare (48000.0);
        engine.setRuntime (buildRuntime (kit, &samples));
        engine.setLoop (LoopRuntime::build (loop));
        engine.setLoopTempo (120.0, false);
        engine.setLoopPlaying (true);
        std::vector<float> l (512), r (512);
        OutputBus outs[SamplerEngine::kNumOutputs];
        for (auto& o : outs)
            o = { l.data(), r.data() };
        juce::MidiBuffer in, midiOut;
        engine.process (outs, 512, in);
        engine.process (outs, 0, in);
        engine.writeLoopMidi (midiOut);
        CHECK (midiOut.isEmpty(), "an empty block doesn't cut the loop's notes");
        CHECK (engine.isLoopPlaying() && engine.getPlayingPattern() == 0 && engine.getLoopPosition() >= 0.0f, "or stop it");
    }

    // Swing moves a hit closer to the next one: its note still ends before that one starts
    {
        Loop swung;
        swung.swing = 75;
        for (int s = 0; s < swung.numSteps(); ++s)
        {
            swung.setCell (0, s, 100);
            swung.setCell (1, s, 60);       // a pad with the same note
        }
        std::vector<int> notes ((size_t) kMaxPads, -1);
        notes[0] = notes[1] = 36;
        auto midi = makeLoopMidiFile (swung, 0, notes, 120.0);
        bool held = false, ok = true;
        int count = 0;
        for (auto* e : *midi.getTrack (0))
        {
            if (e->message.isNoteOn())
            {
                ok = ok && ! held;
                held = true;
                ++count;
            }
            else if (e->message.isNoteOff())
                held = false;
        }
        CHECK (ok && ! held && count == swung.numSteps(), "exported notes don't overlap (" << count << " notes)");
    }
}

static void testReferences()
{
    SECTION ("Sample references, missing samples and archives");

    // '|' separates archive and entry, but is also allowed in file names
    auto plain = SampleRef::fromString ("/samples/Kick | Snare.wav");
    CHECK (plain.file == "/samples/Kick | Snare.wav" && ! plain.isInArchive(), "a '|' in a file name isn't an archive");
    SampleRef inside { "/packs/Kit.XPN", "Samples/A | B.wav" };
    CHECK (SampleRef::fromString (inside.toString()) == inside, "an entry of an expansion, with a '|' in its name");
    auto program = ProgramLocation::fromString ("/packs/Kit.xpn|Kits/One.xpm");
    CHECK (program.file.getFileName() == "Kit.xpn" && program.entry == "Kits/One.xpm", "a program in an expansion");

    // Layers whose sample was never found stay missing when the kit is loaded again
    {
        auto dir = workDir.getChildFile ("Missing Again");
        writeWav (dir.getChildFile ("Here.wav"), { 200, 0.3f, 0.2 });
        auto file = dir.getChildFile ("Missing.xpm");
        file.replaceWithText (makeXpmXml ("Missing", { XPad { 1, { { "Here" } } }, XPad { 2, { { "Nowhere" } } } }, { { 1, 36 }, { 2, 38 } }));
        auto r = loadFile (file);
        CHECK (r.ok && r.kit.countMissing() == 1 && r.kit.countSamples() == 1, "one sample is missing");
        auto again = KitLoader::reloadKit (Kit::fromXml (*r.kit.toXml()));
        CHECK (again.kit.countMissing() == 1 && again.kit.countSamples() == 1, "still counted after a project or preset is loaded ("
                 << again.kit.countMissing() << ")");
        auto found = workDir.getChildFile ("Missing Found");
        writeWav (found.getChildFile ("Nowhere.wav"), { 300, 0.3f, 0.2 });
        CHECK (KitLoader::relinkMissing (again.kit, found) == 1 && again.kit.countMissing() == 0, "and can be relinked then");
    }

    // Copying between drum pads and keygroups: the target keeps what it is
    {
        Pad drum, zone;
        drum.note = 38;
        zone.noteLow = 40;
        zone.noteHigh = 50;
        auto target = drum;
        copyPadKeepingNotes (target, zone);
        CHECK (target.note == 38 && ! target.isKeygroup(), "a keygroup copied onto a drum pad leaves its note");
        target = zone;
        copyPadKeepingNotes (target, drum);
        CHECK (target.noteLow == 40 && target.noteHigh == 50, "a drum pad copied onto a keygroup leaves its key range");
        zone.name = "Zone";
        zone.layers.resize (2);
        clearPad (zone);
        CHECK (zone.noteLow == 40 && zone.noteHigh == 50 && zone.layers.empty() && zone.name.isEmpty(), "clearing a keygroup keeps its key range");
        clearPad (drum);
        CHECK (drum.note == 38, "clearing a drum pad keeps its note");
    }

    // An archive replaced within the file system's time resolution is read again
    {
        auto file = workDir.getChildFile ("Replaced.xpn");
        auto write = [&] (const juce::StringArray& names)
        {
            juce::ZipFile::Builder builder;
            for (auto& n : names)
                builder.addEntry (new juce::MemoryInputStream (juce::MemoryBlock (32, true), true), 0, n, juce::Time (2020, 1, 1, 0, 0));
            file.deleteFile();
            juce::FileOutputStream out (file);
            builder.writeToStream (out, nullptr);
        };
        juce::Time stamp (2024, 5, 5, 12, 0);
        write ({ "a.xpm" });
        file.setLastModificationTime (stamp);
        auto first = ZipReader::open (file);
        write ({ "a.xpm", "b.xpm" });
        file.setLastModificationTime (stamp);
        auto second = ZipReader::open (file);
        CHECK (first->getEntries().size() == 1 && second->getEntries().size() == 2, "a changed archive with the same time is read again");
        first.reset();
        second.reset();

       #if ! JUCE_WINDOWS
        // Deleting from an expansion reached through a link changes the file, not the link
        auto link = workDir.getChildFile ("Link.xpn");
        link.deleteFile();
        CHECK (file.createSymbolicLink (link, true), "link made");
        juce::String error;
        CHECK (XpnEditor::removeEntries (link, { "b.xpm" }, error), "remove through a link: " << error);
        CHECK (link.isSymbolicLink(), "the link is still a link");
        CHECK (ZipReader (file).getEntries().size() == 1, "and the expansion it points to was changed");
       #endif
    }
}

int main (int argc, char** argv)
{
    juce::File realData;
    juce::StringArray only;
    bool keep = false;
    for (int i = 1; i < argc; ++i)
    {
        juce::String a (argv[i]);
        if (a == "--real-data" && i + 1 < argc) realData = juce::File (juce::String (argv[++i]));
        if (a == "--keep") keep = true;
        if (a == "--only" && i + 1 < argc) only.addTokens (juce::String (argv[++i]), ",", "");
        if (a == "--workdir" && i + 1 < argc) workDir = juce::File (juce::String (argv[++i]));
        if (a == "--write-fuzz-corpus" && i + 1 < argc)
        {
            writeFuzzCorpus (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[++i])));
            return 0;
        }
    }

    // These two read files other tests write
    if (only.contains ("userfiles"))
        only.addIfNotAlreadyThere ("library");
    if (only.contains ("library"))
        only.addIfNotAlreadyThere ("xpn");

    if (workDir == juce::File())
        workDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("kaia-tests");
    workDir.deleteRecursively();
    workDir.createDirectory();

    // Never touch the real config folder
   #if JUCE_WINDOWS
    _putenv_s ("KAIA_CONFIG_DIR", workDir.getChildFile ("config").getFullPathName().toRawUTF8());
   #else
    setenv ("KAIA_CONFIG_DIR", workDir.getChildFile ("config").getFullPathName().toRawUTF8(), 1);
   #endif

    const std::vector<std::pair<juce::String, std::function<void()>>> tests
    {
        { "xpmxml",       testXpmXml },
        { "xpmjson",      testXpmJson },
        { "xpn",          testXpn },
        { "xpndelete",    testXpnDelete },
        { "xpnrename",    testXpnRename },
        { "pgm1000",      testPgm1000 },
        { "pgm2000",      testPgm2000 },
        { "pgm3000",      testPgm3000 },
        { "keygroup",     testKeygroup },
        { "folder",       testFolderAndEdgeCases },
        { "triggermap",   testTriggerMap },
        { "preview",      testPreview },
        { "disabledpads", testDisabledPads },
        { "clonepad",     testClonePad },
        { "keys",         testKeys },
        { "loop",         testLoop },
        { "loopfeatures", testLoopFeatures },
        { "looptiming",   testLoopTiming },
        { "library",      testLibrary },
        { "userfiles",    testUserFiles },
        { "updatecheck",  testUpdateCheck },
        { "damaged",      testDamagedValues },
        { "voices",       testVoiceLimits },
        { "references",   testReferences },
        { "realfiles",    [&] { testRealFiles (realData); } },
        { "performance",  testPerformance },
    };
    for (auto& name : only)
        if (std::none_of (tests.begin(), tests.end(), [&] (auto& t) { return t.first == name; }))
        {
            std::cout << "There is no test called \"" << name << "\"\n";
            return 1;
        }
    for (auto& [name, run] : tests)
        if (only.isEmpty() || only.contains (name))
            run();

    std::cout << "\n" << (checks - failures) << "/" << checks << " checks passed\n";
    if (! keep)
        workDir.deleteRecursively();
    return failures == 0 ? 0 : 1;
}
