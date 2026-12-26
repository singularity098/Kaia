#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "KitRuntime.h"
#include "../Model/Loop.h"
#include <atomic>

namespace kaia
{

struct OutputBus
{
    float* left  = nullptr;
    float* right = nullptr;
};

// The Loop tab's patterns, ready for the audio thread (built on the message thread)
struct LoopRuntime
{
    struct Hit { double tick; int pad; int velocity; };     // tick with swing applied
    struct Pattern
    {
        int lengthTicks = 4 * kLoopPpq;
        std::vector<Hit> hits;           // sorted by tick, all inside the pattern
    };

    std::array<Pattern, kLoopPatterns> patterns;
    int current = 0;                     // the pattern to play (switches at the end of the playing one)
    int gateTicks = kLoopPpq / 4;        // how long note-on pads and MIDI notes are held
    bool playPads = true, sendMidi = false;

    static std::unique_ptr<LoopRuntime> build (const Loop&);
};

// The host's transport for the current block (audio thread)
struct HostTransport
{
    bool hasPosition = false;            // the host reports a song position (DAWs; not the standalone app)
    bool playing = false;
    double ppq = 0.0;                    // position in quarter notes
    double bpm = 0.0;                    // 0 = unknown
};

// Real-time sampler voice engine.
// Audio thread: process(). Message thread: setRuntime(), collectGarbage(), audition*().
// The audio thread never allocates, frees or locks.
class SamplerEngine
{
public:
    static constexpr int kMaxVoices = 128;
    static constexpr int kFadingVoices = 32;    // extra slots where voices over the limit fade out
    static constexpr int kNumOutputs = kNumAuxOutputs + 1;

    SamplerEngine();
    ~SamplerEngine();

    void prepare (double sampleRate);
    double getSampleRate() const noexcept { return sampleRate; }

    // Hands a new kit snapshot to the audio thread. Voices that are still ringing keep
    // using the previous snapshot until they finish.
    void setRuntime (std::unique_ptr<KitRuntime> runtime);

    // Frees snapshots the audio thread no longer uses. Call regularly from the message thread.
    void collectGarbage();

    // outputs: kNumOutputs stereo buses (aux buses may point at the main bus). Outputs are added to, not cleared.
    void process (const OutputBus* outputs, int numSamples, const juce::MidiBuffer& midi);

    // Pad audition from the UI (message thread, lock-free). Notes are program notes: they bypass the trigger map.
    void auditionNoteOn (int note, int velocity);
    void auditionNoteOff (int note);
    // Keys mode: plays the runtime's instrument at this MIDI note (message thread, lock-free)
    void keyNoteOn (int note, int velocity);
    void keyNoteOff (int note);

    // Plays KitRuntime::preview once the snapshot with this id is active (message thread, lock-free).
    void startPreview (juce::uint32 previewId);
    void stopPreview();
    void allSoundOff() noexcept { panicRequested.store (true); }

    // Loop tab (message thread, lock-free). The pattern plays while `playing` is on: with sync, in
    // time with the host's transport while it runs (free-running when the host has no transport);
    // otherwise from its start at the loop's own tempo.
    void setLoop (std::unique_ptr<LoopRuntime> loop);
    void setLoopPlaying (bool shouldPlay);
    bool isLoopPlaying() const noexcept                { return loopPlaying.load (std::memory_order_relaxed); }
    void setLoopTempo (double bpm, bool syncToHost) noexcept;
    // Audio thread, before process(): where the host's transport is
    void setHostTransport (const HostTransport& t) noexcept   { host = t; }
    // Playback position in ticks inside the playing pattern, -1 while it isn't running; which
    // pattern plays; the tempo it plays at
    float getLoopPosition() const noexcept             { return loopPosition.load (std::memory_order_relaxed); }
    int getPlayingPattern() const noexcept             { return loopPatternPlaying.load (std::memory_order_relaxed); }
    float getLoopTempo() const noexcept                { return loopTempo.load (std::memory_order_relaxed); }
    bool isFollowingHost() const noexcept              { return followingHost.load (std::memory_order_relaxed); }   // host position
    bool isTempoFromHost() const noexcept              { return tempoFromHost.load (std::memory_order_relaxed); }
    // Audio thread, after process(): the loop's MIDI out of this block (note-ons and note-offs on
    // kLoopMidiChannel), added to the buffer
    void writeLoopMidi (juce::MidiBuffer& out) const;

    // Feedback for the UI
    int getActiveVoiceCount() const noexcept           { return activeVoiceCount.load (std::memory_order_relaxed); }
    juce::uint32 getPadHitCount (int pad) const noexcept { return pad >= 0 && pad < kMaxPads ? padHits[(size_t) pad].load (std::memory_order_relaxed) : 0; }
    int getPadVoiceCount (int pad) const noexcept      { return pad >= 0 && pad < kMaxPads ? padVoices[(size_t) pad].load (std::memory_order_relaxed) : 0; }
    juce::uint32 getLastHitPad() const noexcept        { return lastHitPad.load (std::memory_order_relaxed); }
    juce::uint32 getSoundingPreview() const noexcept   { return soundingPreview.load (std::memory_order_relaxed); }   // preview id, 0 if silent
    // Keys mode: notes the instrument started (by pad or MIDI) and its voices sounding per note
    juce::uint32 getKeyHitCount (int note) const noexcept { return note >= 0 && note < 128 ? keyHits[(size_t) note].load (std::memory_order_relaxed) : 0; }
    int getKeyVoiceCount (int note) const noexcept     { return note >= 0 && note < 128 ? keyVoices[(size_t) note].load (std::memory_order_relaxed) : 0; }

    // Last MIDI note-on received from the host: (sequence << 8) | note, 0 if none yet. For MIDI Learn.
    juce::uint32 getLastInputNote() const noexcept     { return lastInputNote.load (std::memory_order_relaxed); }
    int getLastInputVelocity() const noexcept          { return lastInputVelocity.load (std::memory_order_relaxed); }

    static constexpr int kPreviewPad = -2;   // Voice::padIndex of library previews
    static constexpr int kInstrumentPad = -3; // Voice::padIndex of Keys mode's instrument

private:
    struct Voice
    {
        enum Stage { Attack, Hold, Decay, Sustain, Release, Done };

        bool active = false;
        const KitRuntime* owner = nullptr;
        const SampleData* sample = nullptr;
        const float* srcL = nullptr;
        const float* srcR = nullptr;
        bool stereoSource = false;

        int padIndex = -1, note = -1, muteGroup = 0, output = 0;
        int inputNote = -1;     // the MIDI note that started the voice (its note-off releases it)
        TriggerMode trigger = TriggerMode::OneShot;
        bool keygroup = false;
        bool instrument = false; // Keys mode's instrument: drum chokes and drum note-offs leave it alone
        bool noteHeld = true;
        juce::uint64 serial = 0;
        juce::uint64 hit = 0;   // drum pads: the hit that started it (its layers share the number)
        int gateLeft = -1;      // loop hits on note-on pads: samples until the "note" is released

        double pos = 0.0, baseInc = 1.0, inc = 1.0;
        double startPos = 0.0, endPos = 0.0, loopStart = 0.0, loopEnd = 0.0;
        bool reverse = false, loop = false;
        float gainL = 1.0f, gainR = 1.0f;

        // Envelope
        Stage stage = Attack;
        bool adMode = true;
        float level = 0.0f, attackInc = 1.0f, decayInc = 1.0f, releaseInc = 1.0f;
        float sustain = 1.0f, relStart = 0.0f, t = 0.0f;
        int holdLeft = 0;
        Stage afterHold = Sustain;

        // Fade over the tail of the sample ("decay from end")
        bool fadeAtEnd = false;
        double fadeLen = 1.0;

        // Choke / steal fade
        bool killing = false;
        float killGain = 1.0f, killStep = 0.0f;

        // State variable filter, up to two cascaded stages
        int filterMode = 0;     // 0 off, 1 LP, 2 HP, 3 BP, 4 notch
        int filterStages = 0;
        float fa1[2] {}, fa2[2] {}, fa3[2] {}, fk[2] {};
        float ic1[2][2] {}, ic2[2][2] {};

        float nextEnvelope() noexcept;
        void release (double sampleRate) noexcept;
        void kill (float seconds, double sampleRate) noexcept;
        float filterSample (float x, int ch) noexcept;
    };

    enum UiEventType : juce::uint8 { uiNoteOff, uiNoteOn, uiPreviewStart, uiPreviewStop, uiKeyOff, uiKeyOn };
    struct UiEvent { juce::uint8 type, note, velocity; juce::uint32 id; };

    void swapRuntimeIfPending();
    void retire (KitRuntime* rt);
    void sweepRetired();
    void handleMidi (const juce::MidiMessage& m);
    void noteOn (int note, int velocity, bool fromInput);
    void noteOff (int note, bool fromInput);
    void triggerPad (int padIndex, int note, int inputNote, int velocity, int depth);
    void instrumentNoteOn (int note, int velocity);
    void instrumentNoteOff (int note);
    int pickLayers (const PadRT& pad, juce::uint32& roundRobinCounter, int& lastRandom, int velocity, int* candidates) noexcept;
    void playPreview();
    int scheduleLoop (int numSamples) noexcept;
    void triggerLoopHit (int padIndex, int velocity, int gateSamples, bool newEvent);
    void sendLoopNote (int offset, int padIndex, int velocity, int gateSamples) noexcept;
    void finishLoopMidi (int numSamples, bool flushAll) noexcept;
    void pushUiEvent (const UiEvent& e);
    Voice* allocateVoice();
    void startVoice (Voice& v, const PadRT& pad, const LayerRT& layer, int padIndex, int note, int inputNote, int velocity,
                     bool instrument = false);
    void renderVoice (Voice& v, const OutputBus* outputs, int start, int numSamples) noexcept;
    void applyPitchBend() noexcept;
    juce::uint32 nextRandom() noexcept;

    double sampleRate = 48000.0;
    std::array<Voice, kMaxVoices + kFadingVoices> voices;
    juce::uint64 voiceSerial = 0;
    juce::uint64 hitSerial = 0;

    std::atomic<KitRuntime*> pending { nullptr };
    KitRuntime* current = nullptr;
    std::array<KitRuntime*, 16> retired {};

    static constexpr int kGarbageSize = 64;
    juce::AbstractFifo garbageFifo { kGarbageSize };
    std::array<KitRuntime*, kGarbageSize> garbage {};

    static constexpr int kUiEventSize = 256;
    juce::AbstractFifo uiFifo { kUiEventSize };
    std::array<UiEvent, kUiEventSize> uiEvents {};

    // Loop: the pattern, its garbage, the transport and this block's hits
    std::atomic<LoopRuntime*> pendingLoop { nullptr };
    LoopRuntime* currentLoop = nullptr;
    static constexpr int kLoopGarbageSize = 32;
    juce::AbstractFifo loopGarbageFifo { kLoopGarbageSize };
    std::array<LoopRuntime*, kLoopGarbageSize> loopGarbage {};
    std::atomic<bool> loopPlaying { false }, loopSync { true };
    std::atomic<double> loopBpm { 120.0 };
    std::atomic<juce::uint32> loopStarts { 0 };     // bumped by every start: restarts the own clock
    HostTransport host;
    juce::uint32 seenLoopStarts = 0;
    double ownTicks = 0.0;                    // position in the playing pattern where the last block ended
    double expectedTick = 0.0;                // the same on the clock followed (the host's, or our own)
    double patternLength = 0.0;               // of the playing pattern in the last block
    bool wasFollowing = false;
    double patternOrigin = 0.0;               // host tick where the playing pattern started (synced)
    int playingPattern = 0;
    bool haveExpectedTick = false;
    int loopGateSamples = 0;
    struct LoopEvent { int offset; int pad; int velocity; };
    static constexpr int kMaxLoopEvents = 512;
    std::array<LoopEvent, kMaxLoopEvents> loopEvents {};
    // MIDI out: this block's events (velocity 0 = note-off) and the notes still held (samples left, -1 = off)
    struct MidiOutEvent { int offset; juce::uint8 note, velocity; };
    static constexpr int kMaxMidiOut = 1024;
    std::array<MidiOutEvent, kMaxMidiOut> midiOut {};
    int numMidiOut = 0;
    std::array<int, 128> midiNoteLeft {}, midiNoteStart {};   // start: offset of a note-on sent in this block, else -1
    std::atomic<float> loopPosition { -1.0f }, loopTempo { 120.0f };
    std::atomic<int> loopPatternPlaying { -1 };
    std::atomic<bool> followingHost { false }, tempoFromHost { false };

    std::array<juce::uint32, kMaxPads> roundRobin {};
    std::array<int, kMaxPads> lastRandomLayer {};
    std::array<juce::uint32, kMaxPads> instrumentRoundRobin {};
    std::array<int, kMaxPads> instrumentLastRandom {};
    std::array<juce::uint8, 128> lastVelocity {};
    juce::uint32 rngState = 0x9e3779b9u;
    float pitchBendSemis = 0.0f;
    std::atomic<bool> panicRequested { false };
    juce::uint32 pendingPreview = 0;          // audio thread: preview waiting for its snapshot
    juce::uint32 playingPreview = 0;          // audio thread: id of the last preview started
    juce::uint32 inputNoteSequence = 0;
    juce::uint64 eventFirstSerial = 0;        // voices started by the current note event have serials above this

    std::array<std::atomic<juce::uint32>, kMaxPads> padHits {};
    std::array<std::atomic<int>, kMaxPads> padVoices {};
    std::array<std::atomic<juce::uint32>, 128> keyHits {};
    std::array<std::atomic<int>, 128> keyVoices {};
    std::atomic<int> activeVoiceCount { 0 };
    std::atomic<juce::uint32> soundingPreview { 0 };
    std::atomic<juce::uint32> lastHitPad { 0 };
    std::atomic<juce::uint32> lastInputNote { 0 };
    std::atomic<int> lastInputVelocity { 0 };

    JUCE_DECLARE_NON_COPYABLE (SamplerEngine)
};

}
