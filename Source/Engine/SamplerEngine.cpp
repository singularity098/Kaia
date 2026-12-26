#include "SamplerEngine.h"
#include "SincTable.h"
#include <limits>

namespace kaia
{

namespace
{
    constexpr float kChokeFadeSec = 0.005f;
    constexpr float kMonoFadeSec  = 0.003f;
    constexpr float kStealFadeSec = 0.002f;
    constexpr float kPanicFadeSec = 0.005f;
    constexpr float kMinReleaseSec = 0.002f;
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kHostJumpTicks = 1.0;      // the host's position moved: more than rounding or a tempo change
}

//==============================================================================
float SamplerEngine::Voice::nextEnvelope() noexcept
{
    switch (stage)
    {
        case Attack:
            level += attackInc;
            if (level >= 1.0f)
            {
                level = 1.0f;
                if (holdLeft > 0)
                    stage = Hold;
                else
                {
                    stage = afterHold;
                    t = 0.0f;
                }
            }
            return level;

        case Hold:
            if (--holdLeft <= 0)
            {
                stage = afterHold;
                t = 0.0f;
            }
            return 1.0f;

        case Decay:
        {
            t += decayInc;
            if (t >= 1.0f)
            {
                level = sustain;
                stage = (adMode || sustain <= 0.0f) ? Done : Sustain;
                return level;
            }
            auto u = 1.0f - t;
            level = sustain + (1.0f - sustain) * u * u;
            return level;
        }

        case Sustain:
            return level;

        case Release:
        {
            t += releaseInc;
            if (t >= 1.0f)
            {
                level = 0.0f;
                stage = Done;
                return 0.0f;
            }
            auto u = 1.0f - t;
            level = relStart * u * u;
            return level;
        }

        case Done:
        default:
            return 0.0f;
    }
}

void SamplerEngine::Voice::release (double) noexcept
{
    if (stage == Done || stage == Release)
        return;
    relStart = level;
    t = 0.0f;
    stage = Release;
}

void SamplerEngine::Voice::kill (float seconds, double sr) noexcept
{
    auto step = 1.0f / juce::jmax (1.0f, seconds * (float) sr);
    if (killing)
    {
        killStep = juce::jmax (killStep, step);
        return;
    }
    killing = true;
    killGain = 1.0f;
    killStep = step;
}

float SamplerEngine::Voice::filterSample (float x, int ch) noexcept
{
    for (int s = 0; s < filterStages; ++s)
    {
        auto& c1 = ic1[s][ch];
        auto& c2 = ic2[s][ch];
        auto v3 = x - c2;
        auto v1 = fa1[s] * c1 + fa2[s] * v3;
        auto v2 = c2 + fa2[s] * c1 + fa3[s] * v3;
        c1 = 2.0f * v1 - c1;
        c2 = 2.0f * v2 - c2;

        switch (filterMode)
        {
            case 1:  x = v2; break;                              // low-pass
            case 2:  x = x - fk[s] * v1 - v2; break;             // high-pass
            case 3:  x = fk[s] * v1; break;                      // band-pass (unity peak)
            default: x = x - fk[s] * v1; break;                  // notch
        }
    }
    return x;
}

//==============================================================================
SamplerEngine::SamplerEngine()
{
    lastRandomLayer.fill (-1);
    instrumentLastRandom.fill (-1);
    lastVelocity.fill (100);
    midiNoteLeft.fill (-1);
    midiNoteStart.fill (-1);
    SincTable::get();   // build the tables now, not on the audio thread
}

SamplerEngine::~SamplerEngine()
{
    delete pending.exchange (nullptr);
    delete current;
    delete pendingLoop.exchange (nullptr);
    delete currentLoop;
    for (auto*& r : retired)
    {
        delete r;
        r = nullptr;
    }
    collectGarbage();
}

void SamplerEngine::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 0 ? newSampleRate : 48000.0;
    for (auto& v : voices)
        v.active = false;
}

void SamplerEngine::setRuntime (std::unique_ptr<KitRuntime> runtime)
{
    // The audio thread only ever takes from `pending`, so whatever we replace here was never used.
    delete pending.exchange (runtime.release());
}

void SamplerEngine::collectGarbage()
{
    int s1, n1, s2, n2;
    garbageFifo.prepareToRead (garbageFifo.getNumReady(), s1, n1, s2, n2);
    for (int i = 0; i < n1; ++i) { delete garbage[(size_t) (s1 + i)]; garbage[(size_t) (s1 + i)] = nullptr; }
    for (int i = 0; i < n2; ++i) { delete garbage[(size_t) (s2 + i)]; garbage[(size_t) (s2 + i)] = nullptr; }
    garbageFifo.finishedRead (n1 + n2);

    loopGarbageFifo.prepareToRead (loopGarbageFifo.getNumReady(), s1, n1, s2, n2);
    for (int i = 0; i < n1; ++i) { delete loopGarbage[(size_t) (s1 + i)]; loopGarbage[(size_t) (s1 + i)] = nullptr; }
    for (int i = 0; i < n2; ++i) { delete loopGarbage[(size_t) (s2 + i)]; loopGarbage[(size_t) (s2 + i)] = nullptr; }
    loopGarbageFifo.finishedRead (n1 + n2);
}

//==============================================================================
std::unique_ptr<LoopRuntime> LoopRuntime::build (const Loop& loop)
{
    auto rt = std::make_unique<LoopRuntime>();
    rt->current = juce::jlimit (0, kLoopPatterns - 1, loop.current);
    rt->gateTicks = juce::jmax (1, loop.stepTicks());
    rt->playPads = loop.output != LoopOutput::Midi;
    rt->sendMidi = loop.output != LoopOutput::Pads;
    for (int i = 0; i < kLoopPatterns; ++i)
    {
        auto& src = loop.patterns[(size_t) i];
        auto& dst = rt->patterns[(size_t) i];
        dst.lengthTicks = juce::jmax (1, loop.lengthTicks (i));
        dst.hits.reserve (src.hits.size());
        for (auto& h : src.hits)
            if (h.tick >= 0 && h.tick < dst.lengthTicks && h.pad >= 0 && h.pad < kMaxPads)
                dst.hits.push_back ({ juce::jmin ((double) dst.lengthTicks - 0.001, loop.swungTick (h.tick)), h.pad, h.velocity });
        // swing keeps the order inside a pattern; sort anyway in case of rounding at bar ends
        std::stable_sort (dst.hits.begin(), dst.hits.end(), [] (const Hit& a, const Hit& b) { return a.tick < b.tick; });
    }
    return rt;
}

void SamplerEngine::setLoop (std::unique_ptr<LoopRuntime> loop)
{
    // Like setRuntime: whatever is replaced here was never taken by the audio thread
    delete pendingLoop.exchange (loop.release());
}

void SamplerEngine::setLoopPlaying (bool shouldPlay)
{
    if (shouldPlay && ! loopPlaying.load())
        loopStarts.fetch_add (1);
    loopPlaying.store (shouldPlay);
}

void SamplerEngine::setLoopTempo (double bpm, bool syncToHost) noexcept
{
    loopBpm.store (juce::jlimit (20.0, 300.0, bpm));
    loopSync.store (syncToHost);
}

void SamplerEngine::pushUiEvent (const UiEvent& e)
{
    int s1, n1, s2, n2;
    uiFifo.prepareToWrite (1, s1, n1, s2, n2);
    if (n1 > 0)
        uiEvents[(size_t) s1] = e;
    uiFifo.finishedWrite (n1);
}

void SamplerEngine::auditionNoteOn (int note, int velocity)
{
    pushUiEvent ({ uiNoteOn, (juce::uint8) juce::jlimit (0, 127, note), (juce::uint8) juce::jlimit (1, 127, velocity), 0 });
}

void SamplerEngine::auditionNoteOff (int note)
{
    pushUiEvent ({ uiNoteOff, (juce::uint8) juce::jlimit (0, 127, note), 0, 0 });
}

void SamplerEngine::keyNoteOn (int note, int velocity)
{
    pushUiEvent ({ uiKeyOn, (juce::uint8) juce::jlimit (0, 127, note), (juce::uint8) juce::jlimit (1, 127, velocity), 0 });
}

void SamplerEngine::keyNoteOff (int note)
{
    pushUiEvent ({ uiKeyOff, (juce::uint8) juce::jlimit (0, 127, note), 0, 0 });
}

void SamplerEngine::startPreview (juce::uint32 previewId)
{
    pushUiEvent ({ uiPreviewStart, 0, 0, previewId });
}

void SamplerEngine::stopPreview()
{
    pushUiEvent ({ uiPreviewStop, 0, 0, 0 });
}

//==============================================================================
void SamplerEngine::swapRuntimeIfPending()
{
    if (auto* next = pending.exchange (nullptr))
    {
        if (current != nullptr)
            retire (current);
        current = next;
    }
}

void SamplerEngine::retire (KitRuntime* rt)
{
    for (auto*& slot : retired)
    {
        if (slot == nullptr)
        {
            slot = rt;
            return;
        }
    }

    // All retirement slots busy (many edits while long sounds ring): stop the voices of the
    // oldest snapshot so it can be handed back, then reuse its slot.
    auto* oldest = retired[0];
    for (auto& v : voices)
        if (v.active && v.owner == oldest)
            v.active = false;

    int s1, n1, s2, n2;
    garbageFifo.prepareToWrite (1, s1, n1, s2, n2);
    if (n1 > 0)
    {
        garbage[(size_t) s1] = oldest;
        garbageFifo.finishedWrite (1);
    }
    // else: leak rather than free on the audio thread (practically unreachable)

    for (size_t i = 0; i + 1 < retired.size(); ++i)
        retired[i] = retired[i + 1];
    retired.back() = rt;
}

void SamplerEngine::sweepRetired()
{
    for (auto*& r : retired)
    {
        if (r == nullptr)
            continue;

        bool inUse = false;
        for (auto& v : voices)
            if (v.active && v.owner == r)
            {
                inUse = true;
                break;
            }

        if (inUse)
            continue;

        int s1, n1, s2, n2;
        garbageFifo.prepareToWrite (1, s1, n1, s2, n2);
        if (n1 > 0)
        {
            garbage[(size_t) s1] = r;
            garbageFifo.finishedWrite (1);
            r = nullptr;
        }
    }
}

juce::uint32 SamplerEngine::nextRandom() noexcept
{
    rngState ^= rngState << 13;
    rngState ^= rngState >> 17;
    rngState ^= rngState << 5;
    return rngState;
}

void SamplerEngine::applyPitchBend() noexcept
{
    auto factor = std::pow (2.0, pitchBendSemis / 12.0);
    for (auto& v : voices)
        if (v.active && v.keygroup)
            v.inc = v.baseInc * factor;
}

//==============================================================================
void SamplerEngine::handleMidi (const juce::MidiMessage& m)
{
    // Keys mode's MIDI channel plays the instrument, chromatically (and isn't learned by drum pads)
    if (current != nullptr && current->instrumentChannel > 0 && m.getChannel() == current->instrumentChannel
         && (m.isNoteOn() || m.isNoteOff()))
    {
        if (m.isNoteOn())
            instrumentNoteOn (m.getNoteNumber(), m.getVelocity());
        else
            instrumentNoteOff (m.getNoteNumber());
        return;
    }

    if (m.isNoteOn())
    {
        auto note = m.getNoteNumber();
        lastInputVelocity.store (m.getVelocity(), std::memory_order_relaxed);
        lastInputNote.store ((++inputNoteSequence << 8) | (juce::uint32) (note & 0x7f), std::memory_order_relaxed);
        noteOn (note, m.getVelocity(), true);
    }
    else if (m.isNoteOff())
        noteOff (m.getNoteNumber(), true);
    else if (m.isPitchWheel())
    {
        auto range = current != nullptr ? current->pitchBendRange : 2.0f;
        pitchBendSemis = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * range;
        applyPitchBend();
    }
    else if (m.isAllSoundOff())
    {
        for (auto& v : voices)
            if (v.active)
                v.kill (kPanicFadeSec, sampleRate);
    }
    else if (m.isAllNotesOff() || m.isResetAllControllers())
    {
        if (m.isResetAllControllers())
        {
            pitchBendSemis = 0.0f;
            applyPitchBend();
        }
        if (m.isAllNotesOff())
            for (auto& v : voices)
                if (v.active && v.trigger != TriggerMode::OneShot)
                    v.release (sampleRate);
    }
}

void SamplerEngine::noteOn (int note, int velocity, bool fromInput)
{
    if (note < 0 || note > 127)
        return;
    lastVelocity[(size_t) note] = (juce::uint8) velocity;

    if (current == nullptr)
        return;

    // MIDI input goes through the trigger map; the voice carries the pad's program note so mute
    // targets keep working, and remembers the input note for its note-off. Pads played by the
    // same note layer: they don't choke each other.
    eventFirstSerial = voiceSerial;
    const auto& pads = fromInput ? current->padsForInput[(size_t) note] : current->padsForNote[(size_t) note];
    for (auto padIndex : pads)
    {
        auto& pad = current->pads[(size_t) padIndex];
        if (pad.trigger == TriggerMode::NoteOff)
            continue;
        auto programNote = padIndex < kMaxPads && current->padNote[(size_t) padIndex] >= 0 ? current->padNote[(size_t) padIndex] : note;
        triggerPad (padIndex, programNote, note, velocity, 0);
    }
}

void SamplerEngine::noteOff (int note, bool fromInput)
{
    if (note < 0 || note > 127)
        return;

    for (auto& v : voices)
    {
        if (v.active && v.inputNote == note && v.noteHeld && ! v.instrument)
        {
            v.noteHeld = false;
            if (v.trigger == TriggerMode::NoteOn)
                v.release (sampleRate);
        }
    }

    if (current == nullptr)
        return;

    eventFirstSerial = voiceSerial;
    const auto& pads = fromInput ? current->padsForInput[(size_t) note] : current->padsForNote[(size_t) note];
    for (auto padIndex : pads)
        if (current->pads[(size_t) padIndex].trigger == TriggerMode::NoteOff)
        {
            auto programNote = padIndex < kMaxPads && current->padNote[(size_t) padIndex] >= 0 ? current->padNote[(size_t) padIndex] : note;
            triggerPad (padIndex, programNote, note, lastVelocity[(size_t) note], 0);
        }
}

SamplerEngine::Voice* SamplerEngine::allocateVoice()
{
    Voice* unused = nullptr;
    Voice* leastNeeded = nullptr;
    int sounding = 0;
    for (auto& v : voices)
    {
        if (! v.active)
        {
            if (unused == nullptr)
                unused = &v;
            continue;
        }
        if (v.killing)
            continue;
        ++sounding;
        auto released = v.stage == Voice::Release;
        auto othersReleased = leastNeeded != nullptr && leastNeeded->stage == Voice::Release;
        if (leastNeeded == nullptr || (released && ! othersReleased) || (released == othersReleased && v.serial < leastNeeded->serial))
            leastNeeded = &v;
    }

    // At the limit a released voice (else the oldest) makes room: it fades out in the slot it has
    // instead of stopping dead, which would click
    if (sounding >= kMaxVoices)
        leastNeeded->kill (kStealFadeSec, sampleRate);
    if (unused != nullptr)
        return unused;

    // Even the spare slots are taken: prefer voices already fading out, then released ones, then the oldest
    Voice* best = nullptr;
    int bestRank = -1;
    for (auto& v : voices)
    {
        int rank = v.killing ? 3 : (v.stage == Voice::Release ? 2 : 1);
        if (best == nullptr || rank > bestRank || (rank == bestRank && v.serial < best->serial))
        {
            best = &v;
            bestRank = rank;
        }
    }
    return best;
}

void SamplerEngine::triggerPad (int padIndex, int note, int inputNote, int velocity, int depth)
{
    if (current == nullptr || padIndex < 0 || padIndex >= (int) current->pads.size())
        return;

    auto& pad = current->pads[(size_t) padIndex];
    if (padIndex < kMaxPads)
    {
        padHits[(size_t) padIndex].fetch_add (1, std::memory_order_relaxed);
        lastHitPad.store ((juce::uint32) padIndex, std::memory_order_relaxed);
    }

    if (! pad.audible || pad.numLayers == 0)
        return;

    // Mute groups and mute targets cut off other pads (hi-hat choke)
    for (auto& v : voices)
    {
        if (! v.active || v.killing || v.instrument || v.serial > eventFirstSerial)
            continue;
        bool sameVoicePad = v.padIndex == padIndex && v.owner == current;
        if (! sameVoicePad && pad.muteGroup > 0 && v.muteGroup == pad.muteGroup)
            v.kill (kChokeFadeSec, sampleRate);
        else if (! sameVoicePad)
            for (auto t : pad.muteTargets)
                if (t >= 0 && v.note == t)
                    v.kill (kChokeFadeSec, sampleRate);
    }

    // Mono pads cut their previous hit; polyphony limit cuts the oldest hits
    if (pad.mono)
    {
        for (auto& v : voices)
            if (v.active && ! v.killing && v.padIndex == padIndex)
                v.kill (kMonoFadeSec, sampleRate);
    }
    else if (pad.polyphony > 0)
    {
        // The limit counts hits, not voices (a hit starts one voice per layer): keep the newest
        // polyphony - 1 and cut what's older
        auto oldestKept = std::numeric_limits<juce::uint64>::max();
        for (int kept = 1; kept < pad.polyphony && oldestKept > 0; ++kept)
        {
            juce::uint64 newest = 0;
            for (auto& v : voices)
                if (v.active && ! v.killing && v.padIndex == padIndex && v.hit < oldestKept)
                    newest = juce::jmax (newest, v.hit);
            oldestKept = newest;
        }
        for (auto& v : voices)
            if (v.active && ! v.killing && v.padIndex == padIndex && v.hit < oldestKept)
                v.kill (kMonoFadeSec, sampleRate);
    }

    // Pick layers
    int candidates[kMaxLayers];
    auto slot = (size_t) juce::jlimit (0, kMaxPads - 1, padIndex);
    auto numCandidates = pickLayers (pad, roundRobin[slot], lastRandomLayer[slot], velocity, candidates);
    if (numCandidates == 0)
        return;

    const auto hit = ++hitSerial;
    for (int c = 0; c < numCandidates; ++c)
    {
        auto* v = allocateVoice();
        if (v == nullptr)
            break;
        startVoice (*v, pad, pad.layers[(size_t) candidates[c]], padIndex, note, inputNote, velocity);
        v->hit = hit;
    }

    // "Simult" pads play along
    if (depth == 0)
        for (auto t : pad.simultTargets)
            if (t >= 0 && t < 128 && t != note)
                for (auto other : current->padsForNote[(size_t) t])
                    if (other != padIndex)
                        triggerPad (other, t, inputNote, velocity, 1);   // released by the same note-off
}

int SamplerEngine::pickLayers (const PadRT& pad, juce::uint32& roundRobinCounter, int& lastRandom, int velocity, int* candidates) noexcept
{
    int numCandidates = 0;
    for (int i = 0; i < pad.numLayers; ++i)
    {
        auto& l = pad.layers[(size_t) i];
        if (velocity >= l.velLow && velocity <= l.velHigh)
            candidates[numCandidates++] = i;
    }

    if (pad.layerMode != LayerMode::Velocity && numCandidates == 0)
        for (int i = 0; i < pad.numLayers; ++i)
            candidates[numCandidates++] = i;

    if (pad.layerMode == LayerMode::Cycle && numCandidates > 1)
    {
        auto choice = candidates[roundRobinCounter++ % (juce::uint32) numCandidates];
        candidates[0] = choice;
        numCandidates = 1;
    }
    else if (pad.layerMode == LayerMode::Random && numCandidates > 1)
    {
        int choice;
        int attempts = 0;
        do
        {
            choice = candidates[nextRandom() % (juce::uint32) numCandidates];
        } while (numCandidates > 2 && choice == lastRandom && ++attempts < 8);
        lastRandom = choice;
        candidates[0] = choice;
        numCandidates = 1;
    }
    return numCandidates;
}

void SamplerEngine::instrumentNoteOn (int note, int velocity)
{
    if (current == nullptr || note < 0 || note > 127)
        return;
    keyHits[(size_t) note].fetch_add (1, std::memory_order_relaxed);

    for (size_t z = 0; z < current->instrument.size(); ++z)
    {
        auto& zone = current->instrument[z];
        if (note < zone.noteLow || note > zone.noteHigh || ! zone.audible || zone.numLayers == 0)
            continue;

        // A mono instrument plays one note at a time
        if (zone.mono)
            for (auto& v : voices)
                if (v.active && ! v.killing && v.instrument)
                    v.kill (kMonoFadeSec, sampleRate);

        int candidates[kMaxLayers];
        auto slot = juce::jmin (z, (size_t) kMaxPads - 1);
        auto n = pickLayers (zone, instrumentRoundRobin[slot], instrumentLastRandom[slot], velocity, candidates);
        for (int c = 0; c < n; ++c)
        {
            auto* v = allocateVoice();
            if (v == nullptr)
                break;
            startVoice (*v, zone, zone.layers[(size_t) candidates[c]], kInstrumentPad, note, note, velocity, true);
        }
    }
}

void SamplerEngine::instrumentNoteOff (int note)
{
    for (auto& v : voices)
        if (v.active && v.instrument && v.inputNote == note && v.noteHeld)
        {
            v.noteHeld = false;
            if (v.trigger == TriggerMode::NoteOn)
                v.release (sampleRate);
        }
}

void SamplerEngine::playPreview()
{
    // Previews are mono: a new one cuts the previous one
    for (auto& v : voices)
        if (v.active && v.padIndex == kPreviewPad)
            v.kill (kMonoFadeSec, sampleRate);

    auto& pad = current->preview;
    if (pad.numLayers == 0)
        return;

    constexpr int velocity = 110;
    int layer = 0;
    for (int i = 0; i < pad.numLayers; ++i)
        if (velocity >= pad.layers[(size_t) i].velLow && velocity <= pad.layers[(size_t) i].velHigh)
        {
            layer = i;
            break;
        }

    if (auto* v = allocateVoice())
        startVoice (*v, pad, pad.layers[(size_t) layer], kPreviewPad, -1, -1, velocity);
    playingPreview = current->previewId;
}

void SamplerEngine::startVoice (Voice& v, const PadRT& pad, const LayerRT& layer, int padIndex, int note, int inputNote, int velocity,
                                bool instrument)
{
    auto* sd = layer.sample;
    auto sr = sampleRate;

    v = Voice();
    v.active = true;
    v.owner = current;
    v.sample = sd;
    v.srcL = sd->channel (0);
    v.srcR = sd->numChannels > 1 ? sd->channel (1) : v.srcL;
    v.stereoSource = sd->numChannels > 1;
    v.padIndex = padIndex;
    v.note = note;
    v.inputNote = inputNote;
    v.instrument = instrument;
    v.muteGroup = instrument ? 0 : pad.muteGroup;
    v.output = pad.output;
    v.trigger = pad.trigger;
    v.keygroup = pad.keygroup;
    v.noteHeld = pad.trigger != TriggerMode::NoteOff;
    v.serial = ++voiceSerial;

    // Pitch
    double semis = (instrument ? current->instrumentTune : current->tuneSemis) + pad.tuneSemis + layer.tuneSemis;
    if (pad.keygroup && pad.keyTrack)
        semis += note - layer.rootNote;
    v.baseInc = (sd->sampleRate / sr) * std::pow (2.0, semis / 12.0);
    v.inc = v.baseInc * (pad.keygroup ? std::pow (2.0, pitchBendSemis / 12.0) : 1.0);

    // Region
    v.startPos = (double) layer.start;
    v.endPos = (double) layer.end;
    v.reverse = layer.reverse;
    v.loop = layer.loop && ! layer.reverse;
    v.loopStart = (double) layer.loopStart;
    v.loopEnd = (double) layer.loopEnd;
    v.pos = v.reverse ? v.endPos - 1.0 : v.startPos;

    // Level and pan
    auto velGain = 1.0f - pad.velToLevel * (1.0f - (float) velocity / 127.0f);
    auto gain = (instrument ? current->instrumentGain : current->gain) * pad.gain * layer.gain * velGain;
    auto pan = juce::jlimit (-1.0f, 1.0f, pad.pan + layer.pan);
    v.gainL = gain * (pan <= 0.0f ? 1.0f : (float) std::cos (pan * kPi * 0.5));
    v.gainR = gain * (pan >= 0.0f ? 1.0f : (float) std::cos (-pan * kPi * 0.5));

    // Amp envelope
    v.adMode = pad.envAD;
    v.stage = Voice::Attack;
    v.level = 0.0f;
    auto attackSamples = pad.attackSec * (float) sr;
    v.attackInc = attackSamples >= 1.0f ? 1.0f / attackSamples : 1.0f;
    v.holdLeft = (int) (pad.holdSec * sr);
    if (pad.envAD)
    {
        v.afterHold = pad.decayFromEnd ? Voice::Sustain : Voice::Decay;
        v.sustain = pad.decayFromEnd ? 1.0f : 0.0f;
    }
    else
    {
        v.afterHold = Voice::Decay;
        v.sustain = pad.sustain;
    }
    v.decayInc = 1.0f / juce::jmax (1.0f, pad.decaySec * (float) sr);
    v.releaseInc = 1.0f / juce::jmax (1.0f, juce::jmax (kMinReleaseSec, pad.releaseSec) * (float) sr);

    v.fadeAtEnd = pad.envAD && pad.decayFromEnd && ! v.loop;
    v.fadeLen = juce::jmax (1.0, (double) pad.decaySec * sr * v.inc);

    // Filter
    v.filterMode = 0;
    v.filterStages = 0;
    if (pad.filter != FilterType::Off)
    {
        double fc = pad.cutoffHz;
        if (pad.velToCutoff > 0.0f)
            fc *= std::pow (2.0, -pad.velToCutoff * 5.0 * (1.0 - velocity / 127.0));
        auto nyquistLimit = 0.45 * sr;
        fc = juce::jlimit (20.0, nyquistLimit, fc);

        int mode = 0, stages = 1;
        switch (pad.filter)
        {
            case FilterType::LP12:  mode = 1; break;
            case FilterType::LP24:  mode = 1; stages = 2; break;
            case FilterType::HP12:  mode = 2; break;
            case FilterType::HP24:  mode = 2; stages = 2; break;
            case FilterType::BP12:  mode = 3; break;
            case FilterType::BP24:  mode = 3; stages = 2; break;
            case FilterType::Notch: mode = 4; break;
            case FilterType::Off:   break;
        }

        bool transparent = (mode == 1 && fc >= nyquistLimit * 0.98 && pad.resonance < 0.02f)
                        || (mode == 2 && fc <= 20.5 && pad.resonance < 0.02f);
        if (mode != 0 && ! transparent)
        {
            v.filterMode = mode;
            v.filterStages = stages;
            auto g = std::tan (kPi * fc / sr);
            auto r = (double) juce::jlimit (0.0f, 1.0f, pad.resonance);
            for (int s = 0; s < stages; ++s)
            {
                double q = stages == 1 ? 0.7071 : (s == 0 ? 0.5412 : 1.3066);
                if (s == stages - 1)
                    q += r * r * 11.0;
                auto k = 1.0 / q;
                auto a1 = 1.0 / (1.0 + g * (g + k));
                v.fk[s]  = (float) k;
                v.fa1[s] = (float) a1;
                v.fa2[s] = (float) (g * a1);
                v.fa3[s] = (float) (g * g * a1);
            }
        }
    }
}

//==============================================================================
void SamplerEngine::renderVoice (Voice& v, const OutputBus* outputs, int start, int numSamples) noexcept
{
    auto& bus = outputs[juce::jlimit (0, kNumOutputs - 1, v.output)];
    float* outL = bus.left + start;
    float* outR = bus.right + start;

    const auto& table = SincTable::get();
    const int band = table.bandFor (v.inc);
    const bool directRead = juce::exactlyEqual (v.inc, 1.0) && juce::exactlyEqual (v.pos, std::floor (v.pos));
    const bool stereo = v.stereoSource;
    const float* srcL = v.srcL;
    const float* srcR = v.srcR;
    const double step = v.reverse ? -v.inc : v.inc;

    for (int s = 0; s < numSamples; ++s)
    {
        // Bounds and looping
        if (v.reverse)
        {
            if (v.pos < v.startPos)
            {
                v.active = false;
                return;
            }
        }
        else
        {
            if (v.loop && v.pos >= v.loopEnd)
                v.pos = v.loopStart + std::fmod (v.pos - v.loopEnd, v.loopEnd - v.loopStart);
            if (v.pos >= v.endPos)
            {
                v.active = false;
                return;
            }
        }

        // Read
        float l, r;
        if (directRead)
        {
            auto i = (juce::int64) v.pos;
            l = srcL[i];
            r = stereo ? srcR[i] : l;
        }
        else
        {
            auto i = (juce::int64) std::floor (v.pos);
            auto frac = (float) (v.pos - (double) i);
            auto phase = frac * (float) SincTable::kPhases;
            auto p = juce::jmin ((int) phase, SincTable::kPhases - 1);
            auto pf = phase - (float) p;
            const float* c0 = table.coeffs[band][p];
            const float* c1 = table.coeffs[band][p + 1];
            const float* xl = srcL + (i - (SincTable::kHalf - 1));

            float coef[SincTable::kTaps];
            for (int t = 0; t < SincTable::kTaps; ++t)
                coef[t] = c0[t] + pf * (c1[t] - c0[t]);

            float accL = 0.0f;
            for (int t = 0; t < SincTable::kTaps; ++t)
                accL += xl[t] * coef[t];
            l = accL;

            if (stereo)
            {
                const float* xr = srcR + (i - (SincTable::kHalf - 1));
                float accR = 0.0f;
                for (int t = 0; t < SincTable::kTaps; ++t)
                    accR += xr[t] * coef[t];
                r = accR;
            }
            else
            {
                r = l;
            }
        }

        if (v.filterMode != 0)
        {
            l = v.filterSample (l, 0);
            r = stereo ? v.filterSample (r, 1) : l;
        }

        // Envelope, tail fade and choke fade
        auto g = v.nextEnvelope();
        if (v.stage == Voice::Done)
        {
            v.active = false;
            return;
        }

        if (v.fadeAtEnd)
        {
            auto dist = v.reverse ? (v.pos - v.startPos) : (v.endPos - v.pos);
            if (dist < v.fadeLen)
                g *= (float) juce::jmax (0.0, dist / v.fadeLen);
        }

        if (v.killing)
        {
            v.killGain -= v.killStep;
            if (v.killGain <= 0.0f)
            {
                v.active = false;
                return;
            }
            g *= v.killGain;
        }

        outL[s] += l * g * v.gainL;
        outR[s] += r * g * v.gainR;
        v.pos += step;
    }
}

//==============================================================================
int SamplerEngine::scheduleLoop (int numSamples) noexcept
{
    auto starts = loopStarts.load (std::memory_order_relaxed);
    if (starts != seenLoopStarts)
    {
        seenLoopStarts = starts;
        ownTicks = 0.0;
        haveExpectedTick = false;
    }

    auto* loop = currentLoop;
    auto sync = loopSync.load (std::memory_order_relaxed);
    auto follow = sync && host.hasPosition;
    followingHost.store (follow, std::memory_order_relaxed);
    tempoFromHost.store (sync && host.bpm > 0.0, std::memory_order_relaxed);
    auto bpm = sync && host.bpm > 0.0 ? host.bpm : loopBpm.load (std::memory_order_relaxed);
    bpm = juce::jlimit (1.0, 999.0, bpm);
    loopTempo.store ((float) bpm, std::memory_order_relaxed);

    if (loop == nullptr || ! loopPlaying.load (std::memory_order_relaxed) || (follow && ! host.playing))
    {
        loopPosition.store (-1.0f, std::memory_order_relaxed);
        loopPatternPlaying.store (-1, std::memory_order_relaxed);
        haveExpectedTick = false;
        return -1;
    }
    if (numSamples <= 0)
        return 0;       // an empty block (hosts send them to pass parameters): nothing moves

    const auto ticksPerSample = bpm / 60.0 * kLoopPpq / sampleRate;
    const auto blockTicks = numSamples * ticksPerSample;
    loopGateSamples = juce::jmax (1, (int) (loop->gateTicks / ticksPerSample));

    auto startTick = follow ? host.ppq * kLoopPpq : ownTicks;
    const auto carryOn = haveExpectedTick && follow == wasFollowing && std::abs (startTick - expectedTick) < kHostJumpTicks;
    wasFollowing = follow;
    if (! haveExpectedTick)
    {
        // Starting: the selected pattern, lined up with the host's bars (or from its top)
        playingPattern = loop->current;
        patternOrigin = 0.0;
    }
    else if (follow && ! carryOn)
    {
        patternOrigin = 0.0;    // the host jumped: line the pattern up with its bars again
    }

    // Hosts report positions with rounding errors, and a tempo change inside a block shifts them a
    // little. Playing on from exactly where the last block ended means no hit on the boundary plays
    // twice or gets lost; ending where the host's block ends means the loop never drifts from it.
    const auto ahead = carryOn ? expectedTick - startTick : 0.0;
    const auto toPlay = juce::jmax (0.0, blockTicks - ahead);
    startTick += ahead;

    auto* pattern = &loop->patterns[(size_t) juce::jlimit (0, kLoopPatterns - 1, playingPattern)];
    auto length = (double) pattern->lengthTicks;
    auto pos = ownTicks;
    if (! carryOn || ! juce::exactlyEqual (length, patternLength))
    {
        pos = std::fmod (follow ? startTick - patternOrigin : ownTicks, length);
        if (pos < 0.0)
            pos += length;
        if (pos >= length)
            pos = 0.0;
    }
    loopPosition.store ((float) pos, std::memory_order_relaxed);
    loopPatternPlaying.store (playingPattern, std::memory_order_relaxed);

    int count = 0;
    double done = 0.0;
    for (int wraps = 0; wraps < 64; ++wraps)
    {
        const auto reachesEnd = pos + (toPlay - done) >= length;
        const auto segmentEnd = reachesEnd ? length : pos + (toPlay - done);
        auto it = std::lower_bound (pattern->hits.begin(), pattern->hits.end(), pos,
                                    [] (const LoopRuntime::Hit& h, double t) { return h.tick < t; });
        for (; it != pattern->hits.end() && it->tick < segmentEnd; ++it)
        {
            if (count >= kMaxLoopEvents)
                break;
            auto offset = (int) ((ahead + done + (it->tick - pos)) / ticksPerSample);
            loopEvents[(size_t) count++] = { juce::jlimit (0, numSamples - 1, offset), it->pad, it->velocity };
        }
        if (! reachesEnd)
        {
            pos = segmentEnd;
            break;
        }
        // The end of the pattern: another pattern picked meanwhile starts here
        done += segmentEnd - pos;
        pos = 0.0;
        if (loop->current != playingPattern)
        {
            playingPattern = loop->current;
            pattern = &loop->patterns[(size_t) playingPattern];
            length = (double) pattern->lengthTicks;
            patternOrigin = startTick + done;
        }
    }

    ownTicks = pos;
    patternLength = length;
    expectedTick = follow ? startTick + toPlay : pos;
    haveExpectedTick = true;
    return count;
}

void SamplerEngine::triggerLoopHit (int padIndex, int velocity, int gateSamples, bool newEvent)
{
    if (current == nullptr || padIndex < 0 || padIndex >= (int) current->pads.size())
        return;

    // Hits on the same step are one event: they don't choke each other (like one note playing two pads)
    if (newEvent)
        eventFirstSerial = voiceSerial;
    auto& pad = current->pads[(size_t) padIndex];
    auto note = padIndex < kMaxPads && current->padNote[(size_t) padIndex] >= 0 ? current->padNote[(size_t) padIndex] : pad.rootNote;
    auto firstSerial = voiceSerial;
    triggerPad (padIndex, note, -1, velocity, 0);    // input note -1: no MIDI note-off releases it

    for (auto& v : voices)
        if (v.active && v.serial > firstSerial && v.trigger == TriggerMode::NoteOn)
            v.gateLeft = gateSamples;
}

void SamplerEngine::sendLoopNote (int offset, int padIndex, int velocity, int gateSamples) noexcept
{
    if (current == nullptr || padIndex < 0 || padIndex >= kMaxPads || numMidiOut >= kMaxMidiOut - 1)
        return;
    auto note = current->outNote[(size_t) padIndex];
    if (note < 0 || note > 127)
        return;
    // A note still held is let go of first (at its own time if that's already past)
    auto& left = midiNoteLeft[(size_t) note];
    if (left >= 0)
        midiOut[(size_t) numMidiOut++] = { juce::jmin (left, offset), (juce::uint8) note, 0 };
    midiOut[(size_t) numMidiOut++] = { offset, (juce::uint8) note, (juce::uint8) juce::jlimit (1, 127, velocity) };
    left = offset + juce::jmax (1, gateSamples);
    midiNoteStart[(size_t) note] = offset;
}

void SamplerEngine::finishLoopMidi (int numSamples, bool flushAll) noexcept
{
    for (int n = 0; n < 128; ++n)
    {
        auto& left = midiNoteLeft[(size_t) n];
        if (left < 0)
            continue;
        auto& start = midiNoteStart[(size_t) n];
        if (flushAll || left < numSamples)
        {
            // Flushing: right away, or right after the note-on if it was sent in this block
            auto at = left < numSamples ? left : juce::jmax (0, start);
            if (numMidiOut < kMaxMidiOut)
                midiOut[(size_t) numMidiOut++] = { juce::jlimit (0, juce::jmax (0, numSamples - 1), at), (juce::uint8) n, 0 };
            left = -1;
        }
        else
        {
            left -= numSamples;
        }
        start = -1;
    }
}

void SamplerEngine::writeLoopMidi (juce::MidiBuffer& out) const
{
    for (int i = 0; i < numMidiOut; ++i)
    {
        auto& e = midiOut[(size_t) i];
        out.addEvent (e.velocity > 0 ? juce::MidiMessage::noteOn (kLoopMidiChannel, e.note, e.velocity)
                                     : juce::MidiMessage::noteOff (kLoopMidiChannel, e.note),
                      e.offset);
    }
}

void SamplerEngine::process (const OutputBus* outputs, int numSamples, const juce::MidiBuffer& midi)
{
    swapRuntimeIfPending();
    sweepRetired();

    // A new loop pattern: the old one goes back to the message thread (only once there's room for it)
    if (loopGarbageFifo.getFreeSpace() > 0)
    {
        if (auto* next = pendingLoop.exchange (nullptr))
        {
            if (currentLoop != nullptr)
            {
                int s1, n1, s2, n2;
                loopGarbageFifo.prepareToWrite (1, s1, n1, s2, n2);
                loopGarbage[(size_t) s1] = currentLoop;
                loopGarbageFifo.finishedWrite (1);
            }
            currentLoop = next;
        }
    }

    const auto panicked = panicRequested.exchange (false);
    if (panicked)
        for (auto& v : voices)
            if (v.active)
                v.kill (kPanicFadeSec, sampleRate);

    // Pad clicks from the UI
    {
        int s1, n1, s2, n2;
        uiFifo.prepareToRead (uiFifo.getNumReady(), s1, n1, s2, n2);
        auto handle = [this] (const UiEvent& e)
        {
            switch (e.type)
            {
                case uiNoteOn:       noteOn (e.note, e.velocity, false); break;
                case uiNoteOff:      noteOff (e.note, false); break;
                case uiKeyOn:        instrumentNoteOn (e.note, e.velocity); break;
                case uiKeyOff:       instrumentNoteOff (e.note); break;
                case uiPreviewStart: pendingPreview = e.id; break;
                case uiPreviewStop:
                    pendingPreview = 0;
                    for (auto& v : voices)
                        if (v.active && v.padIndex == kPreviewPad)
                            v.kill (kMonoFadeSec, sampleRate);
                    break;
                default: break;
            }
        };
        for (int i = 0; i < n1; ++i) handle (uiEvents[(size_t) (s1 + i)]);
        for (int i = 0; i < n2; ++i) handle (uiEvents[(size_t) (s2 + i)]);
        uiFifo.finishedRead (n1 + n2);
    }

    // A preview starts once the snapshot that holds its sound is active (ids only increase)
    if (pendingPreview != 0 && current != nullptr && current->previewId >= pendingPreview)
    {
        if (current->previewId == pendingPreview)
            playPreview();
        pendingPreview = 0;
    }

    auto renderAll = [&] (int start, int length)
    {
        if (length <= 0)
            return;
        for (auto& v : voices)
        {
            if (! v.active)
                continue;
            renderVoice (v, outputs, start, length);
            // Loop hits on note-on pads: let go of the "key" after a step
            if (v.gateLeft >= 0 && (v.gateLeft -= length) <= 0)
            {
                v.gateLeft = -1;
                if (v.active && v.noteHeld)
                {
                    v.noteHeld = false;
                    if (v.trigger == TriggerMode::NoteOn)
                        v.release (sampleRate);
                }
            }
        }
    };

    // Loop hits of this block, merged with the MIDI input in time order
    numMidiOut = 0;
    const auto scheduled = scheduleLoop (numSamples);
    const auto numLoopEvents = juce::jmax (0, scheduled);
    const auto playPads = currentLoop == nullptr || currentLoop->playPads;
    const auto sendMidi = currentLoop != nullptr && currentLoop->sendMidi;
    int nextLoopEvent = 0;
    int position = 0;
    auto playLoopUntil = [&] (int when)
    {
        for (; nextLoopEvent < numLoopEvents && loopEvents[(size_t) nextLoopEvent].offset <= when; ++nextLoopEvent)
        {
            auto& e = loopEvents[(size_t) nextLoopEvent];
            renderAll (position, e.offset - position);
            position = juce::jmax (position, e.offset);
            auto newEvent = nextLoopEvent == 0 || loopEvents[(size_t) nextLoopEvent - 1].offset != e.offset;
            if (playPads)
                triggerLoopHit (e.pad, e.velocity, loopGateSamples, newEvent);
            if (sendMidi)
                sendLoopNote (e.offset, e.pad, e.velocity, loopGateSamples);
        }
    };

    for (const auto metadata : midi)
    {
        auto when = juce::jlimit (0, numSamples, metadata.samplePosition);
        playLoopUntil (when);
        renderAll (position, when - position);
        position = juce::jmax (position, when);
        // Notes and controllers only: getMessage() allocates for SysEx, which nothing here uses
        if (metadata.numBytes <= 3)
            handleMidi (metadata.getMessage());
    }
    playLoopUntil (numSamples);
    renderAll (position, numSamples - position);
    // MIDI out: notes end after a step; all of them when the loop stops or stops sending
    finishLoopMidi (numSamples, scheduled < 0 || ! sendMidi || panicked);

    // Feedback for the UI
    int perPad[kMaxPads] = {};
    int perKey[128] = {};
    int active = 0;
    bool previewSounding = false;
    for (auto& v : voices)
    {
        if (! v.active)
            continue;
        ++active;
        if (v.padIndex >= 0 && v.padIndex < kMaxPads && ! v.killing)
            ++perPad[v.padIndex];
        if (v.instrument && ! v.killing && v.note >= 0 && v.note < 128 && v.stage != Voice::Release)
            ++perKey[v.note];
        previewSounding = previewSounding || (v.padIndex == kPreviewPad && ! v.killing);
    }
    for (int i = 0; i < kMaxPads; ++i)
        if (padVoices[(size_t) i].load (std::memory_order_relaxed) != perPad[i])
            padVoices[(size_t) i].store (perPad[i], std::memory_order_relaxed);
    for (int i = 0; i < 128; ++i)
        if (keyVoices[(size_t) i].load (std::memory_order_relaxed) != perKey[i])
            keyVoices[(size_t) i].store (perKey[i], std::memory_order_relaxed);
    activeVoiceCount.store (active, std::memory_order_relaxed);
    soundingPreview.store (previewSounding ? playingPreview : 0, std::memory_order_relaxed);
}

}
