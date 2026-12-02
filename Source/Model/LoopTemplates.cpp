#include "LoopTemplates.h"
#include "UserFiles.h"
#include "../Formats/SampleSource.h"
#include "../Engine/KitRuntime.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <cstring>
#include <tuple>

namespace kaia
{

const std::vector<LoopTemplate>& loopTemplates()
{
    using G = LoopGrid;
    static const std::vector<LoopTemplate> templates {
        // name                 style           time   grid           bars
        { "Basic rock",         "Rock & pop",   4, 4, G::Sixteenth, 1,
          "x... .... x... ....",
          ".... x... .... x...",
          "x.o. x.o. x.o. x.o." },
        { "Rock with a push",   "Rock & pop",   4, 4, G::Sixteenth, 1,
          "x... .... x.x. ....",
          ".... x... .... x...",
          "x.o. x.o. x.o. x.o." },
        { "Rock, 16th hi-hat",  "Rock & pop",   4, 4, G::Sixteenth, 1,
          "x... ...x x.x. ....",
          ".... X... .... X...",
          "Xoxo Xoxo Xoxo Xoxo" },
        { "Pop, two bars",      "Rock & pop",   4, 4, G::Sixteenth, 2,
          "x... .... x... .... x... ...x x... ....",
          ".... x... .... x... .... x... .... x...",
          "x.o. x.o. x.o. x.o. x.o. x.o. x.o. x.o." },
        { "Half-time",          "Rock & pop",   4, 4, G::Sixteenth, 1,
          "x... .... ..x. ....",
          ".... .... X... ....",
          "x.o. x.o. x.o. x.o." },
        { "Shuffle",            "Rock & pop",   4, 4, G::EighthTriplet, 1,
          "x... ..x. ....",
          "...X .... .X..",
          "x.ox .ox. ox.o" },

        { "Four on the floor",  "Dance",        4, 4, G::Sixteenth, 1,
          "x... x... x... x...",
          ".... x... .... x...",
          "..x. ..x. ..x. ..x." },
        { "Disco",              "Dance",        4, 4, G::Sixteenth, 1,
          "x... x... x... x...",
          ".... X... .... X...",
          "o.X. o.X. o.X. o.X." },
        { "Drum and bass",      "Dance",        4, 4, G::Sixteenth, 1,
          "x... .... ..x. ....",
          ".... X... .... X...",
          "x.o. x.o. x.o. x.o." },
        { "Reggaeton",          "Dance",        4, 4, G::Sixteenth, 1,
          "x... x... x... x...",
          "...x ..x. ...x ..x.",
          "x.o. x.o. x.o. x.o." },

        { "Boom bap",           "Hip-hop",      4, 4, G::Sixteenth, 1,
          "x... ...x ..x. ....",
          ".... X... .... X...",
          "x.o. x.o. x.o. x.o." },
        { "Laid-back hip-hop",  "Hip-hop",      4, 4, G::Sixteenth, 2,
          "x... .... ..x. ...x .x.. .... ..x. ....",
          ".... X... .... X... .... X... .... X..g",
          "x.o. x.o. x.o. x.o. x.o. x.o. x.o. x.o." },
        { "Trap",               "Hip-hop",      4, 4, G::ThirtySecond, 1,
          "x....... ......x. ....x... ........",
          "........ ........ X....... ........",
          "x...o... x...o... x.o.x.o. xoxoxoxo" },

        { "Funk",               "Funk & breaks", 4, 4, G::Sixteenth, 1,
          "x..x ...x ..x. ....",
          ".... X..g .g.. X..g",
          "Xoxo Xoxo Xoxo Xoxo" },
        { "Breakbeat",          "Funk & breaks", 4, 4, G::Sixteenth, 2,
          "x.x. .... ..x. .... ..x. .... x.x. ....",
          ".... X..g .g.. X... .... X..g .g.. X..g",
          "x.o. x.o. x.o. x.o. x.o. x.o. x.o. x.o." },

        { "Waltz (3/4)",        "Other meters", 3, 4, G::Eighth, 1,
          "x.....",
          "..x.x.",
          "x.o.o." },
        { "Six-eight (6/8)",    "Other meters", 6, 8, G::Eighth, 1,
          "x.....",
          "...X..",
          "xooxoo" },
        { "Seven-eight (7/8)",  "Other meters", 7, 8, G::Eighth, 1,
          "x..x...",
          "..x..x.",
          "xoxoxox" },
    };
    return templates;
}

namespace
{
    juce::String padText (const Pad& pad)
    {
        juce::String text = pad.name;
        for (auto& l : pad.layers)
        {
            if (l.name.isNotEmpty())
                text << " " << l.name;
            else if (l.hasSample())
                text << " " << l.sample.displayName();
            break;
        }
        return text.toLowerCase();
    }

    // Words of a name: letters only, so "BD_01", "Kick01" and "hh-closed" split up sensibly
    juce::StringArray words (const juce::String& text)
    {
        juce::StringArray result;
        juce::String word;
        for (auto c : text)
        {
            if (juce::CharacterFunctions::isLetter (c))
            {
                word += c;
            }
            else if (word.isNotEmpty())
            {
                result.add (word);
                word.clear();
            }
        }
        if (word.isNotEmpty())
            result.add (word);
        return result;
    }

    bool hasWord (const juce::StringArray& w, std::initializer_list<const char*> options)
    {
        for (auto* o : options)
            if (w.contains (o))
                return true;
        return false;
    }

    bool containsAny (const juce::String& text, std::initializer_list<const char*> options)
    {
        for (auto* o : options)
            if (text.contains (o))
                return true;
        return false;
    }

    enum Role { kick, snare, hat };

    bool nameMatches (const juce::String& text, Role role)
    {
        auto w = words (text);
        switch (role)
        {
            case kick:
                return (containsAny (text, { "kick", "bassdrum", "bass drum", "kik" }) || hasWord (w, { "bd", "kd", "bass" }))
                       && ! containsAny (text, { "snare", "tom", "hat" });
            case snare:
                return (text.contains ("snare") || hasWord (w, { "sd", "sn", "snr" }))
                       && ! containsAny (text, { "rim", "stick", "brush" });
            case hat:
                return (containsAny (text, { "hat", "closed" }) || hasWord (w, { "hh", "chh", "ch", "chat" }))
                       && ! containsAny (text, { "open", "pedal", "foot" }) && ! hasWord (w, { "oh", "ohh", "ph" });
        }
        return false;
    }
}

DrumRolePads findDrumPads (const Kit& kit, const TriggerMap& triggers, int bank)
{
    const auto numPads = juce::jmin ((int) kit.pads.size(), kMaxPads);
    bank = juce::jlimit (0, kNumBanks - 1, bank);

    // Pads in search order: the shown bank, then the others
    std::vector<int> order;
    for (int i = 0; i < kPadsPerBank; ++i)
        if (bank * kPadsPerBank + i < numPads)
            order.push_back (bank * kPadsPerBank + i);
    for (int i = 0; i < numPads; ++i)
        if (i / kPadsPerBank != bank)
            order.push_back (i);

    std::vector<juce::String> names ((size_t) numPads);
    for (int i = 0; i < numPads; ++i)
        names[(size_t) i] = kit.pads[(size_t) i].hasAnySample() ? padText (kit.pads[(size_t) i]) : juce::String();

    auto table = triggers.resolve (kit);
    auto find = [&] (Role role, std::initializer_list<int> gmNotes, int zonePad, std::initializer_list<int> taken)
    {
        auto free = [&] (int p) { return std::find (taken.begin(), taken.end(), p) == taken.end(); };
        for (auto p : order)
            if (free (p) && names[(size_t) p].isNotEmpty() && nameMatches (names[(size_t) p], role))
                return p;
        for (auto n : gmNotes)
            for (auto p : table[(size_t) n])
                if (p < numPads && free (p) && kit.pads[(size_t) p].hasAnySample())
                    return p;
        auto fallback = bank * kPadsPerBank + zonePad;
        return free (fallback) ? fallback : -1;
    };

    DrumRolePads pads;
    if (kit.isKeygroupProgram)
        return pads;
    pads.kick = find (kick, { 36, 35 }, drumZonePad (DrumZone::Kick), {});
    pads.snare = find (snare, { 38, 40 }, drumZonePad (DrumZone::Snare), { pads.kick });
    pads.hat = find (hat, { 42 }, drumZonePad (DrumZone::HiHatClosed), { pads.kick, pads.snare });
    return pads;
}

void applyLoopTemplate (Loop& loop, const LoopTemplate& t, const DrumRolePads& pads)
{
    loop.numerator = t.numerator;
    loop.denominator = t.denominator;
    loop.grid = t.grid;
    auto& pattern = loop.pattern();
    pattern.bars = t.bars;
    pattern.hits.clear();
    loop.clampSettings();

    const auto step = gridTicks (t.grid), length = loop.lengthTicks();
    auto add = [&] (const char* text, int pad)
    {
        if (pad < 0 || pad >= kMaxPads || text == nullptr)
            return;
        int index = 0;
        for (auto* c = text; *c != 0; ++c)
        {
            if (*c == ' ')
                continue;
            auto velocity = *c == 'X' ? 127 : *c == 'x' ? 100 : *c == 'o' ? 80 : *c == 'g' ? 50 : 0;
            auto tick = index++ * step;
            if (velocity > 0 && tick < length)
                pattern.hits.push_back ({ tick, pad, velocity });
        }
    };
    add (t.kick, pads.kick);
    add (t.snare, pads.snare);
    add (t.hat, pads.hat);
    sortHits (pattern.hits);
}

//==============================================================================
juce::File LoopBeats::defaultDirectory()
{
    return UserFiles::configDirectory().getChildFile ("beats");
}

juce::File LoopBeats::directoryFor (const juce::String& setting)
{
    auto path = setting.trim();
    return path.isNotEmpty() && juce::File::isAbsolutePath (path) ? juce::File (path) : defaultDirectory();
}

bool LoopBeats::isBeatFile (const juce::File& file)
{
    return file.hasFileExtension (kExtension) || file.hasFileExtension (".midi") || file.hasFileExtension (kLegacyExtension);
}

std::vector<LoopBeats::Info> LoopBeats::list (const juce::File& dir)
{
    constexpr int maxBeats = 2000;
    std::vector<Info> result;
    if (! dir.isDirectory())
        return result;

    for (const auto& e : juce::RangedDirectoryIterator (dir, true, "*", juce::File::findFiles | juce::File::ignoreHiddenFiles))
    {
        auto f = e.getFile();
        if (f.getFileName().startsWithChar ('.') || ! isBeatFile (f))
            continue;
        Info info;
        info.file = f;
        info.name = f.getFileNameWithoutExtension();
        auto parent = f.getParentDirectory();
        if (parent != dir)
            info.group = parent.getRelativePathFrom (dir).replaceCharacter ('\\', '/');
        result.push_back (info);
        if ((int) result.size() >= maxBeats)
            break;
    }
    std::sort (result.begin(), result.end(), [] (const Info& a, const Info& b)
    {
        if (a.group != b.group)
            return a.group.isEmpty() || (b.group.isNotEmpty() && a.group.compareNatural (b.group) < 0);
        return a.name.compareNatural (b.name) < 0;
    });
    return result;
}

juce::File LoopBeats::fileFor (const juce::File& dir, const juce::String& name)
{
    return dir.getChildFile (UserFiles::safeFileName (name) + kExtension);
}

namespace
{
    // Sequencer-specific meta event: FF 7F <length> 7D (the "non-commercial" manufacturer id) "Kaia" <XML>
    const juce::uint8 kBeatTag[] = { 0x7d, 'K', 'a', 'i', 'a' };

    // A hash of the file's notes (time in file ticks, note, velocity of every note-on), to tell
    // whether the notes were edited elsewhere since Kaia wrote them
    juce::String notesHash (const juce::MidiFile& file)
    {
        std::vector<std::tuple<juce::int64, int, int>> notes;
        for (int t = 0; t < file.getNumTracks(); ++t)
            for (auto* e : *file.getTrack (t))
                if (e->message.isNoteOn())
                    notes.emplace_back ((juce::int64) std::llround (e->message.getTimeStamp()), e->message.getNoteNumber(), e->message.getVelocity());
        std::sort (notes.begin(), notes.end());
        juce::uint64 h = 14695981039346656037ull;      // FNV-1a
        auto add = [&h] (juce::int64 v) { for (int i = 0; i < 8; ++i) { h ^= (juce::uint64) ((v >> (i * 8)) & 0xff); h *= 1099511628211ull; } };
        add ((juce::int64) notes.size());
        for (auto& [time, note, velocity] : notes)
        {
            add (time);
            add (note);
            add (velocity);
        }
        return juce::String::toHexString ((juce::int64) h);
    }

    // The <KaiaBeat> XML of the file's meta event, if it has one
    std::unique_ptr<juce::XmlElement> beatXml (const juce::MidiFile& file)
    {
        for (int t = 0; t < file.getNumTracks(); ++t)
            for (auto* e : *file.getTrack (t))
            {
                auto& m = e->message;
                if (! m.isMetaEvent() || m.getMetaEventType() != 0x7f)
                    continue;
                auto size = (size_t) m.getMetaEventLength();
                auto* data = m.getMetaEventData();
                if (size <= sizeof (kBeatTag) || std::memcmp (data, kBeatTag, sizeof (kBeatTag)) != 0)
                    continue;
                auto text = bytesToText (juce::MemoryBlock (data + sizeof (kBeatTag), size - sizeof (kBeatTag)));
                auto xml = juce::parseXML (text);
                if (xml != nullptr && xml->hasTagName ("KaiaBeat"))
                    return xml;
            }
        return {};
    }

    // A beat from the file's notes (a .mid made elsewhere, or edited since Kaia saved it)
    bool importNotes (const juce::MidiFile& file, Loop& beat, const std::array<int, 128>& notePads, juce::String& error,
                      const juce::String& fileName)
    {
        auto ppq = (int) file.getTimeFormat();
        if (ppq <= 0)
        {
            error = fileName + " uses SMPTE time, not beats.";
            return false;
        }
        auto toTicks = [ppq] (double t) { return (int) std::llround (t * kLoopPpq / ppq); };

        beat = Loop();
        bool haveTimeSig = false, haveTempo = false;
        double end = 0.0;
        bool anyNote = false;
        std::vector<LoopHit> hits;
        for (int t = 0; t < file.getNumTracks(); ++t)
        {
            auto* track = file.getTrack (t);
            end = juce::jmax (end, track->getEndTime());
            for (auto* e : *track)
            {
                auto& m = e->message;
                if (m.isTimeSignatureMetaEvent() && ! haveTimeSig)
                {
                    int num = 4, den = 4;
                    m.getTimeSignatureInfo (num, den);
                    beat.numerator = num;
                    beat.denominator = den;
                    haveTimeSig = true;
                }
                else if (m.isTempoMetaEvent() && ! haveTempo && m.getTempoSecondsPerQuarterNote() > 0.0)
                {
                    beat.bpm = 60.0 / m.getTempoSecondsPerQuarterNote();
                    haveTempo = true;
                }
                else if (m.isNoteOn())
                {
                    anyNote = true;
                    auto pad = notePads[(size_t) m.getNoteNumber()];
                    if (pad >= 0 && pad < kMaxPads)
                        hits.push_back ({ juce::jmax (0, toTicks (m.getTimeStamp())), pad, juce::jlimit (1, 127, (int) m.getVelocity()) });
                }
            }
        }
        beat.clampSettings();       // time signature and tempo in range (bars still 1)
        if (! anyNote)
        {
            error = fileName + " has no notes.";
            return false;
        }
        if (hits.empty())
        {
            error = "None of the notes in " + fileName + " plays a pad of this kit.";
            return false;
        }

        // As many whole bars as the file is long (DAWs end the track at the clip's end)
        auto bar = beat.ticksPerBar();
        auto last = 0;
        for (auto& h : hits)
            last = juce::jmax (last, h.tick + 1);
        auto length = juce::jmax (last, toTicks (end));
        auto& pattern = beat.patterns[0];
        pattern.bars = juce::jlimit (1, kLoopMaxBars, (length + bar - 1) / bar);
        auto patternLength = bar * pattern.bars;
        hits.erase (std::remove_if (hits.begin(), hits.end(), [patternLength] (const LoopHit& h) { return h.tick >= patternLength; }), hits.end());
        sortHits (hits);
        pattern.hits = std::move (hits);

        // The coarsest usual grid every hit lies on (1/16 when none)
        beat.grid = LoopGrid::Sixteenth;
        for (auto g : { LoopGrid::Sixteenth, LoopGrid::SixteenthTriplet, LoopGrid::ThirtySecond, LoopGrid::ThirtySecondTriplet })
        {
            auto step = gridTicks (g);
            if (std::all_of (pattern.hits.begin(), pattern.hits.end(), [step] (const LoopHit& h) { return h.tick % step == 0; }))
            {
                beat.grid = g;
                break;
            }
        }
        beat.clampSettings();
        return true;
    }
}

bool LoopBeats::save (const Loop& loop, const juce::String& name, const juce::File& dir, const std::vector<int>& padNotes,
                      double bpm, juce::String& error, juce::File* savedAs)
{
    if (dir == juce::File() || ! dir.createDirectory())
    {
        error = "Could not create the beats folder " + dir.getFullPathName();
        return false;
    }
    auto file = fileFor (dir, name);

    Loop beat;
    beat.numerator = loop.numerator;
    beat.denominator = loop.denominator;
    beat.grid = loop.grid;
    beat.swing = loop.swing;
    beat.swingUnit = loop.swingUnit;
    beat.bpm = bpm;
    beat.patterns[0] = loop.pattern();
    auto length = beat.lengthTicks (0);
    auto& hits = beat.patterns[0].hits;     // hits past the end (a pattern made shorter) aren't part of the beat
    hits.erase (std::remove_if (hits.begin(), hits.end(), [length] (const LoopHit& h) { return h.tick >= length; }), hits.end());

    auto midi = makeLoopMidiFile (beat, 0, padNotes, bpm);

    juce::XmlElement root ("KaiaBeat");
    root.setAttribute ("version", 2);
    root.setAttribute ("name", name.trim().isNotEmpty() ? name.trim() : file.getFileNameWithoutExtension());
    root.setAttribute ("notes", notesHash (midi));
    root.addChildElement (beat.toXml().release());
    auto text = root.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader());

    juce::MemoryBlock data (kBeatTag, sizeof (kBeatTag));
    data.append (text.toRawUTF8(), text.getNumBytesAsUTF8());
    juce::MemoryOutputStream meta;
    meta.writeByte ((char) 0xff);
    meta.writeByte (0x7f);
    {
        auto n = (juce::uint32) data.getSize();     // variable-length quantity, 7 bits per byte, high bits first
        juce::uint8 bytes[5];
        int count = 0;
        bytes[count++] = (juce::uint8) (n & 0x7f);
        while ((n >>= 7) != 0)
            bytes[count++] = (juce::uint8) ((n & 0x7f) | 0x80);
        while (count > 0)
            meta.writeByte ((char) bytes[--count]);
    }
    meta.write (data.getData(), data.getSize());

    // The meta event goes into the track at time 0, before the notes
    juce::MidiMessageSequence track (*midi.getTrack (0));
    track.addEvent (juce::MidiMessage (meta.getData(), (int) meta.getDataSize(), 0.0), 0.0);
    track.sort();
    juce::MidiFile out;
    out.setTicksPerQuarterNote (midi.getTimeFormat());
    out.addTrack (track);

    juce::TemporaryFile temp (file);
    {
        juce::FileOutputStream stream (temp.getFile());
        if (! stream.openedOk() || ! out.writeTo (stream, 0))
        {
            error = "Could not write " + file.getFullPathName();
            return false;
        }
    }
    if (! temp.overwriteTargetFileWithTemporary())
    {
        error = "Could not write " + file.getFullPathName();
        return false;
    }
    if (savedAs != nullptr)
        *savedAs = file;
    return true;
}

std::array<int, 128> LoopBeats::notePads (const std::vector<int>& padNotes, const std::array<std::vector<int>, 128>& inputTable)
{
    std::array<int, 128> pads;
    pads.fill (-1);
    for (int pad = 0; pad < (int) padNotes.size() && pad < kMaxPads; ++pad)
    {
        auto note = padNotes[(size_t) pad];
        if (note >= 0 && note < 128 && pads[(size_t) note] < 0)
            pads[(size_t) note] = pad;
    }
    for (size_t note = 0; note < 128; ++note)
        if (pads[note] < 0 && ! inputTable[note].empty())
            pads[note] = inputTable[note].front();
    return pads;
}

std::array<int, 128> LoopBeats::notePads (const Kit& kit, const TriggerMap& triggers)
{
    return notePads (padOutputNotes (kit, &triggers), triggers.resolve (kit));
}

bool LoopBeats::read (const juce::File& file, Loop& beat, juce::String& error, const std::array<int, 128>& notePads)
{
    if (! file.existsAsFile() || file.getSize() > 4 * 1024 * 1024)
    {
        error = file.getFileName() + " is missing or too large.";
        return false;
    }

    if (file.hasFileExtension (kLegacyExtension))
    {
        auto xml = parseXmlFile (file);
        auto* loopXml = xml != nullptr && xml->hasTagName ("KaiaBeat") ? xml->getChildByName ("Loop") : nullptr;
        if (loopXml == nullptr)
        {
            error = file.getFileName() + " is not a Kaia beat.";
            return false;
        }
        beat = Loop::fromXml (*loopXml);
        beat.patterns[0] = beat.patterns[(size_t) beat.current];
        beat.current = 0;
        return true;
    }

    juce::MidiFile midi;
    {
        juce::FileInputStream in (file);
        if (! in.openedOk() || ! midi.readFrom (in, false))
        {
            error = file.getFileName() + " is not a MIDI file.";
            return false;
        }
    }

    // Kaia's own beat, notes unchanged: exactly as saved
    if (auto xml = beatXml (midi))
        if (auto* loopXml = xml->getChildByName ("Loop"); loopXml != nullptr && xml->getStringAttribute ("notes") == notesHash (midi))
        {
            beat = Loop::fromXml (*loopXml);
            beat.patterns[0] = beat.patterns[(size_t) beat.current];
            beat.current = 0;
            return true;
        }

    return importNotes (midi, beat, notePads, error, file.getFileName());
}

void LoopBeats::apply (Loop& loop, const Loop& beat)
{
    loop.numerator = beat.numerator;
    loop.denominator = beat.denominator;
    loop.grid = beat.grid;
    loop.swing = beat.swing;
    loop.swingUnit = beat.swingUnit;
    loop.pattern() = beat.patterns[0];
    loop.clampSettings();
}

bool LoopBeats::remove (const juce::File& file, const juce::File& dir)
{
    if (! isBeatFile (file) || ! file.isAChildOf (dir))
        return false;
    return file.deleteFile();
}

}
