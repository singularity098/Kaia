#include "JsonBridge.h"

namespace kaia::json
{

namespace
{
    juce::DynamicObject::Ptr obj()  { return new juce::DynamicObject(); }

    juce::var intArray (const std::vector<int>& v)
    {
        juce::Array<juce::var> a;
        for (auto x : v) a.add (x);
        return a;
    }

    template <size_t N>
    juce::var intArray (const std::array<int, N>& v)
    {
        juce::Array<juce::var> a;
        for (auto x : v) a.add (x);
        return a;
    }

    bool has (const juce::var& p, const char* name)    { return p.hasProperty (juce::Identifier (name)); }
    juce::var get (const juce::var& p, const char* name) { return p.getProperty (juce::Identifier (name), {}); }
    float getF (const juce::var& p, const char* n)       { return (float) (double) get (p, n); }
    int getI (const juce::var& p, const char* n)         { return (int) get (p, n); }
    bool getB (const juce::var& p, const char* n)        { return (bool) get (p, n); }

    template <size_t N>
    void readIntArray (const juce::var& v, std::array<int, N>& out)
    {
        if (auto* a = v.getArray())
            for (size_t i = 0; i < N && i < (size_t) a->size(); ++i)
                out[i] = (int) a->getReference ((int) i);
    }
}

juce::String toString (const juce::var& v)
{
    return juce::JSON::toString (v, juce::JSON::FormatOptions{}.withSpacing (juce::JSON::Spacing::none));
}

//==============================================================================
juce::var pad (const KaiaProcessor& p, int index)
{
    auto& k = p.getKit();
    if (index < 0 || index >= (int) k.pads.size())
        return {};
    auto& pad = k.pads[(size_t) index];

    auto o = obj();
    o->setProperty ("index", index);
    o->setProperty ("label", padName (index));
    o->setProperty ("name", pad.name);
    o->setProperty ("note", pad.note);
    o->setProperty ("noteLow", pad.noteLow);
    o->setProperty ("noteHigh", pad.noteHigh);
    o->setProperty ("keyTrack", pad.keyTrack);
    o->setProperty ("rootNote", pad.rootNote);
    o->setProperty ("layerMode", (int) pad.layerMode);
    o->setProperty ("trigger", (int) pad.trigger);
    o->setProperty ("volumeDb", pad.volumeDb);
    o->setProperty ("pan", pad.pan);
    o->setProperty ("tune", pad.tuneSemis);
    o->setProperty ("velToLevel", pad.velToLevel);
    o->setProperty ("adMode", pad.env.adMode);
    o->setProperty ("decayFromEnd", pad.env.decayFromEnd);
    o->setProperty ("attack", pad.env.attackMs);
    o->setProperty ("hold", pad.env.holdMs);
    o->setProperty ("decay", pad.env.decayMs);
    o->setProperty ("sustain", pad.env.sustain);
    o->setProperty ("release", pad.env.releaseMs);
    o->setProperty ("filter", (int) pad.filter);
    o->setProperty ("cutoff", pad.cutoffHz);
    o->setProperty ("resonance", pad.resonance);
    o->setProperty ("velToCutoff", pad.velToCutoff);
    o->setProperty ("muteGroup", pad.muteGroup);
    o->setProperty ("muteTargets", intArray (pad.muteTargets));
    o->setProperty ("simultTargets", intArray (pad.simultTargets));
    o->setProperty ("mono", pad.mono);
    o->setProperty ("polyphony", pad.polyphony);
    o->setProperty ("output", pad.output);
    o->setProperty ("mute", pad.mute);
    o->setProperty ("solo", pad.solo);
    o->setProperty ("disabled", p.isPadDisabled (index));
    o->setProperty ("inputNotes", intArray (p.getInputNotesForPad (index)));

    juce::Array<juce::var> layers;
    for (auto& l : pad.layers)
    {
        auto lo = obj();
        lo->setProperty ("name", l.name.isNotEmpty() ? l.name : l.sample.displayName());
        lo->setProperty ("ref", l.sample.toString());
        lo->setProperty ("enabled", l.enabled);
        lo->setProperty ("gainDb", l.gainDb);
        lo->setProperty ("pan", l.pan);
        lo->setProperty ("tune", l.tuneSemis);
        lo->setProperty ("velLow", l.velLow);
        lo->setProperty ("velHigh", l.velHigh);
        lo->setProperty ("start", (double) l.start);
        lo->setProperty ("end", (double) l.end);
        lo->setProperty ("reverse", l.reverse);
        lo->setProperty ("loop", l.loop);
        lo->setProperty ("loopStart", (double) l.loopStart);
        lo->setProperty ("loopEnd", (double) l.loopEnd);
        lo->setProperty ("rootNote", l.rootNote);
        lo->setProperty ("missing", l.missing);
        if (auto s = p.getSample (l.sample))
        {
            lo->setProperty ("frames", (double) s->numFrames);
            lo->setProperty ("rate", s->sampleRate);
            lo->setProperty ("channels", s->numChannels);
        }
        layers.add (lo.get());
    }
    o->setProperty ("layers", layers);
    return o.get();
}

juce::var kit (const KaiaProcessor& p)
{
    auto& k = p.getKit();
    auto o = obj();
    o->setProperty ("name", k.name);
    o->setProperty ("sourcePath", k.sourcePath);
    o->setProperty ("format", k.formatName);
    o->setProperty ("keygroup", k.isKeygroupProgram);
    o->setProperty ("volumeDb", k.volumeDb);
    o->setProperty ("tune", k.tuneSemis);
    o->setProperty ("pitchBendRange", k.pitchBendRange);
    o->setProperty ("samples", k.countSamples());
    o->setProperty ("missing", k.countMissing());

    juce::Array<juce::var> pads;
    for (int i = 0; i < (int) k.pads.size(); ++i)
        pads.add (pad (p, i));
    o->setProperty ("pads", pads);

    juce::Array<juce::var> outNotes;
    for (auto n : p.getPadOutputNotes())
        outNotes.add (n);
    o->setProperty ("outNotes", outNotes);
    return o.get();
}

juce::var triggerMap (const TriggerMap& t)
{
    auto o = obj();
    o->setProperty ("moduleId", t.moduleId);
    o->setProperty ("moduleName", t.moduleName());
    o->setProperty ("hiHatChoke", t.hiHatChoke);
    o->setProperty ("edited", t.isEdited());
    o->setProperty ("custom", t.isCustom());
    juce::Array<juce::var> zones;
    for (int z = 0; z < (int) DrumZone::NumZones; ++z)
    {
        auto zo = obj();
        zo->setProperty ("name", drumZoneName ((DrumZone) z));
        zo->setProperty ("pad", drumZonePad ((DrumZone) z));
        zo->setProperty ("notes", intArray (t.notesForZone (z)));
        zones.add (zo.get());
    }
    o->setProperty ("zones", zones);
    juce::Array<juce::var> learned;
    for (auto& [note, padIndex] : t.learned)
    {
        juce::Array<juce::var> pair { note, padIndex };
        learned.add (pair);
    }
    o->setProperty ("learned", learned);
    return o.get();
}

juce::var drumModules()
{
    juce::Array<juce::var> list;
    auto add = [&list] (const DrumModule& m, bool custom)
    {
        auto o = obj();
        o->setProperty ("id", m.id);
        o->setProperty ("name", m.name);
        o->setProperty ("brand", m.brand);
        o->setProperty ("custom", custom);
        list.add (o.get());
    };
    for (auto& m : kaia::drumModules())
        add (m, false);
    for (auto& m : CustomDrumMaps::list())
        add (m, true);
    return list;
}

juce::var loopTemplates()
{
    juce::Array<juce::var> list;
    for (auto& t : kaia::loopTemplates())
    {
        auto o = obj();
        o->setProperty ("name", juce::String (t.name));
        o->setProperty ("style", juce::String (t.style));
        o->setProperty ("signature", juce::String (t.numerator) + "/" + juce::String (t.denominator));
        list.add (o.get());
    }
    return list;
}

juce::var loop (const Loop& l)
{
    auto o = obj();
    o->setProperty ("numerator", l.numerator);
    o->setProperty ("denominator", l.denominator);
    o->setProperty ("grid", (int) l.grid);
    o->setProperty ("gridTicks", l.stepTicks());
    o->setProperty ("syncToHost", l.syncToHost);
    o->setProperty ("bpm", l.bpm);
    o->setProperty ("swing", l.swing);
    o->setProperty ("swingUnit", (int) l.swingUnit);
    o->setProperty ("output", (int) l.output);
    o->setProperty ("current", l.current);
    o->setProperty ("ticksPerBar", l.ticksPerBar());
    o->setProperty ("stepsPerBeat", l.stepsPerBeat());
    juce::Array<juce::var> patterns;
    for (auto& pat : l.patterns)
    {
        auto po = obj();
        po->setProperty ("bars", pat.bars);
        juce::Array<juce::var> hits;     // flat: tick, pad, velocity, ...
        for (auto& h : pat.hits)
        {
            hits.add (h.tick);
            hits.add (h.pad);
            hits.add (h.velocity);
        }
        po->setProperty ("hits", hits);
        patterns.add (po.get());
    }
    o->setProperty ("patterns", patterns);
    return o.get();
}

juce::var state (const KaiaProcessor& p)
{
    auto o = obj();
    o->setProperty ("status", p.getStatusMessage());
    o->setProperty ("statusError", p.lastLoadFailed());
    o->setProperty ("warnings", p.getWarnings());
    o->setProperty ("loading", p.isLoading());
    o->setProperty ("selectedPad", p.selectedPad);
    o->setProperty ("selectedBank", p.selectedBank);
    o->setProperty ("anyPadDisabled", p.getDisabledSlots() != 0);
    o->setProperty ("playLoops", p.getPlayLoops());
    o->setProperty ("masterDb", p.getMasterVolumeDb());
    o->setProperty ("learnPad", p.getMidiLearnPad());
    o->setProperty ("packFile", p.getPackFile().getFullPathName());

    auto& info = p.getPackInfo();
    auto po = obj();
    po->setProperty ("title", info.title);
    po->setProperty ("manufacturer", info.manufacturer);
    po->setProperty ("description", info.description);
    po->setProperty ("protected", info.protectedContent);
    po->setProperty ("hasImage", info.image.getSize() > 0);
    po->setProperty ("imageSize", (int) info.image.getSize());
    o->setProperty ("pack", po.get());

    juce::Array<juce::var> programs;
    for (auto& e : p.getPrograms())
    {
        auto eo = obj();
        eo->setProperty ("name", e.name);
        eo->setProperty ("folder", e.folder);
        eo->setProperty ("archive", e.isArchive);
        eo->setProperty ("location", e.location.toString());
        programs.add (eo.get());
    }
    o->setProperty ("programs", programs);
    o->setProperty ("currentProgram", p.getCurrentProgramIndex());
    o->setProperty ("triggerMap", triggerMap (p.getTriggerMap()));
    return o.get();
}

//==============================================================================
juce::var keys (const KaiaProcessor& p)
{
    auto& k = p.getKeys();
    auto o = obj();
    o->setProperty ("mode", p.isKeysMode());
    o->setProperty ("root", k.root);
    o->setProperty ("scale", k.scale);
    o->setProperty ("octave", k.octave);
    o->setProperty ("minOctave", Keys::kMinOctave);
    o->setProperty ("maxOctave", Keys::kMaxOctave);
    o->setProperty ("midiChannel", k.midiChannel);
    o->setProperty ("volumeDb", k.volumeDb);
    o->setProperty ("ringOut", k.ringOut);
    o->setProperty ("instrument", p.hasInstrument() ? p.getInstrument().name : juce::String());
    juce::Array<juce::var> names;
    for (auto& s : scales())
        names.add (juce::String (s.name));
    o->setProperty ("scales", names);
    // The 16 pads, pad 1 first: note (-1 = none), scale degree (0 = none or chromatic), root
    juce::Array<juce::var> notes, degrees, roots;
    for (int slot = 0; slot < kPadsPerBank; ++slot)
    {
        auto n = k.noteForSlot (slot);
        notes.add (n);
        degrees.add (k.scale == 0 ? 0 : k.degreeOf (n));
        roots.add (n >= 0 && k.isRoot (n));
    }
    o->setProperty ("notes", notes);
    o->setProperty ("degrees", degrees);
    o->setProperty ("roots", roots);
    return o.get();
}

void applyKeysPatch (Keys& k, const juce::var& v)
{
    if (has (v, "root"))        k.root = juce::jlimit (0, 11, getI (v, "root"));
    if (has (v, "scale"))       k.scale = juce::jlimit (0, (int) scales().size() - 1, getI (v, "scale"));
    if (has (v, "octave"))      k.octave = juce::jlimit (Keys::kMinOctave, Keys::kMaxOctave, getI (v, "octave"));
    if (has (v, "midiChannel")) k.midiChannel = juce::jlimit (0, 16, getI (v, "midiChannel"));
    if (has (v, "volumeDb"))    k.volumeDb = juce::jlimit (-30.0f, 6.0f, getF (v, "volumeDb"));
    if (has (v, "ringOut"))     k.ringOut = getB (v, "ringOut");
}

//==============================================================================
void applyPadPatch (Pad& pad, const juce::var& v)
{
    if (has (v, "name"))        pad.name = get (v, "name").toString();
    if (has (v, "note"))        pad.note = juce::jlimit (-1, 127, getI (v, "note"));
    if (has (v, "keyTrack"))    pad.keyTrack = getB (v, "keyTrack");
    if (has (v, "layerMode"))   pad.layerMode = (LayerMode) juce::jlimit (0, 2, getI (v, "layerMode"));
    if (has (v, "trigger"))     pad.trigger = (TriggerMode) juce::jlimit (0, 2, getI (v, "trigger"));
    if (has (v, "volumeDb"))    { auto d = getF (v, "volumeDb"); pad.volumeDb = d <= -59.95f ? -100.0f : juce::jlimit (-60.0f, 12.0f, d); }
    if (has (v, "pan"))         pad.pan = juce::jlimit (-1.0f, 1.0f, getF (v, "pan"));
    if (has (v, "tune"))        pad.tuneSemis = juce::jlimit (-36.0f, 36.0f, getF (v, "tune"));
    if (has (v, "velToLevel"))  pad.velToLevel = juce::jlimit (0.0f, 1.0f, getF (v, "velToLevel"));
    if (has (v, "adMode"))      pad.env.adMode = getB (v, "adMode");
    if (has (v, "decayFromEnd")) pad.env.decayFromEnd = getB (v, "decayFromEnd");
    if (has (v, "attack"))      pad.env.attackMs = juce::jlimit (0.0f, 5000.0f, getF (v, "attack"));
    if (has (v, "hold"))        pad.env.holdMs = juce::jlimit (0.0f, 5000.0f, getF (v, "hold"));
    if (has (v, "decay"))       pad.env.decayMs = juce::jlimit (0.0f, 10000.0f, getF (v, "decay"));
    if (has (v, "sustain"))     pad.env.sustain = juce::jlimit (0.0f, 1.0f, getF (v, "sustain"));
    if (has (v, "release"))     pad.env.releaseMs = juce::jlimit (0.0f, 10000.0f, getF (v, "release"));
    if (has (v, "filter"))      pad.filter = (FilterType) juce::jlimit (0, 7, getI (v, "filter"));
    if (has (v, "cutoff"))      pad.cutoffHz = juce::jlimit (20.0f, 20000.0f, getF (v, "cutoff"));
    if (has (v, "resonance"))   pad.resonance = juce::jlimit (0.0f, 1.0f, getF (v, "resonance"));
    if (has (v, "velToCutoff")) pad.velToCutoff = juce::jlimit (0.0f, 1.0f, getF (v, "velToCutoff"));
    if (has (v, "muteGroup"))   pad.muteGroup = juce::jlimit (0, 32, getI (v, "muteGroup"));
    if (has (v, "muteTargets")) readIntArray (get (v, "muteTargets"), pad.muteTargets);
    if (has (v, "simultTargets")) readIntArray (get (v, "simultTargets"), pad.simultTargets);
    if (has (v, "mono"))        pad.mono = getB (v, "mono");
    if (has (v, "polyphony"))   pad.polyphony = juce::jlimit (0, 64, getI (v, "polyphony"));
    if (has (v, "mute"))        pad.mute = getB (v, "mute");
    if (has (v, "solo"))        pad.solo = getB (v, "solo");
    if (has (v, "clear"))       clearPad (pad);
    if (has (v, "removeLayer"))
    {
        auto i = getI (v, "removeLayer");
        if (i >= 0 && i < (int) pad.layers.size())
            pad.layers.erase (pad.layers.begin() + i);
    }
}

void applyLayerPatch (Layer& l, const juce::var& v)
{
    if (has (v, "enabled"))   l.enabled = getB (v, "enabled");
    if (has (v, "gainDb"))    { auto d = getF (v, "gainDb"); l.gainDb = d <= -59.95f ? -100.0f : juce::jlimit (-60.0f, 12.0f, d); }
    if (has (v, "pan"))       l.pan = juce::jlimit (-1.0f, 1.0f, getF (v, "pan"));
    if (has (v, "tune"))      l.tuneSemis = juce::jlimit (-48.0f, 48.0f, getF (v, "tune"));
    if (has (v, "velLow"))    l.velLow = juce::jlimit (0, 127, getI (v, "velLow"));
    if (has (v, "velHigh"))   l.velHigh = juce::jlimit (0, 127, getI (v, "velHigh"));
    if (has (v, "reverse"))   l.reverse = getB (v, "reverse");
    if (has (v, "start"))     l.start = juce::jmax ((juce::int64) 0, (juce::int64) (double) get (v, "start"));
    if (has (v, "end"))       l.end = juce::jmax ((juce::int64) 0, (juce::int64) (double) get (v, "end"));
    if (has (v, "loop"))      l.loop = getB (v, "loop");
}

void applyKitPatch (Kit& k, const juce::var& v)
{
    if (has (v, "name"))           k.name = get (v, "name").toString();
    if (has (v, "volumeDb"))       k.volumeDb = juce::jlimit (-60.0f, 12.0f, getF (v, "volumeDb"));
    if (has (v, "tune"))           k.tuneSemis = juce::jlimit (-36.0f, 36.0f, getF (v, "tune"));
    if (has (v, "pitchBendRange")) k.pitchBendRange = juce::jlimit (0.0f, 24.0f, getF (v, "pitchBendRange"));
}

void applyLoopPatch (Loop& l, const juce::var& v)
{
    if (has (v, "numerator"))   l.numerator = getI (v, "numerator");
    if (has (v, "denominator")) l.denominator = getI (v, "denominator");
    if (has (v, "grid"))        l.grid = (LoopGrid) juce::jlimit (0, kNumLoopGrids - 1, getI (v, "grid"));
    if (has (v, "syncToHost"))  l.syncToHost = getB (v, "syncToHost");
    if (has (v, "bpm"))         l.bpm = (double) get (v, "bpm");
    if (has (v, "swing"))       l.swing = getI (v, "swing");
    if (has (v, "swingUnit"))   l.swingUnit = (LoopGrid) juce::jlimit (0, kNumLoopGrids - 1, getI (v, "swingUnit"));
    if (has (v, "output"))      l.output = (LoopOutput) juce::jlimit (0, 2, getI (v, "output"));
    if (has (v, "current"))     l.current = juce::jlimit (0, kLoopPatterns - 1, getI (v, "current"));
    if (has (v, "bars"))        l.pattern().bars = juce::jlimit (1, kLoopMaxBars, getI (v, "bars"));
    if (has (v, "clearPattern")) l.pattern().hits.clear();
    if (has (v, "clearPad"))    l.clearPad (getI (v, "clearPad"));
    if (has (v, "copyPatternTo"))
    {
        auto to = getI (v, "copyPatternTo");
        if (to >= 0 && to < kLoopPatterns)
            l.patterns[(size_t) to] = l.pattern();
    }
}

}
