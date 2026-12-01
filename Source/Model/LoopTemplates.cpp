#include "LoopTemplates.h"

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

}
