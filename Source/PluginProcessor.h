#pragma once

#include <optional>

// KAIA_HEADLESS: the Android app runs this processor without JUCE's GUI modules (its UI is native)
#if KAIA_HEADLESS
 #include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#else
 #include <juce_audio_processors/juce_audio_processors.h>
#endif
#include "Engine/SamplerEngine.h"
#include "Formats/KitLoader.h"
#include "Formats/Library.h"
#include "Model/TriggerMap.h"
#include "Model/UserFiles.h"
#include <deque>

namespace kaia
{

class KaiaProcessor : public juce::AudioProcessor,
                          public juce::ChangeBroadcaster,
                          private juce::Timer
{
public:
    KaiaProcessor();
    ~KaiaProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
   #if KAIA_HEADLESS
    bool hasEditor() const override                     { return false; }
   #else
    bool hasEditor() const override                     { return true; }
   #endif

    const juce::String getName() const override         { return "Kaia"; }
    bool acceptsMidi() const override                   { return true; }
    bool producesMidi() const override                  { return true; }    // the Loop tab's MIDI out
    bool isMidiEffect() const override                  { return false; }
    double getTailLengthSeconds() const override        { return 0.0; }

    int getNumPrograms() override                       { return 1; }
    int getCurrentProgram() override                    { return 0; }
    void setCurrentProgram (int) override               {}
    const juce::String getProgramName (int) override    { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==============================================================================
    // Message-thread API used by the editor
    const Kit& getKit() const noexcept                  { return kit; }
    SampleDataPtr getSample (const SampleRef& ref) const;
    SamplerEngine& getEngine() noexcept                 { return engine; }
   #if ! KAIA_HEADLESS
    juce::AudioProcessorValueTreeState& getParameters() { return parameters; }
   #endif
    float getMasterVolumeDb() const noexcept;
    void setMasterVolumeDb (float db);

    // .xpn, folder, program file or preset. `select`: program of the pack to load (default: the first).
    void openPack (const juce::File& fileOrFolder, const ProgramLocation& select = {});
    void loadProgram (const ProgramLocation& location);
    void loadProgramAt (int index);                           // index into getPrograms()
    void stepProgram (int delta);
    // A program of an .xpn was renamed (XpnEditor): the open kit and the program list follow
    void programRenamed (const juce::File& xpn, const juce::String& oldEntry, const juce::String& newEntry);
    void loadAudioFiles (const juce::Array<juce::File>& files);
    enum class AssignMode { Replace, Append, ReplaceLayer };
    // Replace: one file replaces layer 1, several files become round-robin layers.
    void assignSamplesToPad (int padIndex, const juce::Array<juce::File>& files,
                             AssignMode mode = AssignMode::Replace, int layerIndex = 0);
    void assignSamplesToPad (int padIndex, const std::vector<SampleRef>& refs,     // files or archive entries
                             AssignMode mode = AssignMode::Replace, int layerIndex = 0);
    // Copies a pad of another program (layers and settings) onto `padIndex`, keeping its note.
    void importPad (int padIndex, const Pad& source);
    void routeOutputs (int scheme);   // 0 all main, 1 pad number in bank -> aux, 2 loaded pads in order -> aux
    void relinkMissingSamples (const juce::File& folder);
    void newEmptyKit();

    void editPad (int padIndex, const std::function<void (Pad&)>& edit);
    void editKit (const std::function<void (Kit&)>& edit);
    // Copies pad `source` of this kit onto `target` (layers and settings), keeping the target's note
    void clonePad (int target, int source);
    // Copy/Paste pad: the copy outlives kit loads, so a pad can be pasted into another kit; its
    // samples are loaded (loader thread) when the kit doesn't have them yet. Keeps the target's note.
    void copyPad (int padIndex);
    bool hasCopiedPad() const { return padClipboard.has_value(); }
    void pastePad (int padIndex);

    // Library auditions: played on Main, never added to the kit
    void previewSample (const SampleRef& ref);
    void previewPad (const Pad& pad);
    void stopPreview();

    // Presets live in the config folder; library files are never written
    bool savePreset (const juce::String& name, juce::String& error);
    void loadPreset (const juce::File& presetFile);

    // How MIDI notes reach the pads (drum module map + learned notes). Also becomes the default
    // for new instances.
    const TriggerMap& getTriggerMap() const noexcept    { return triggers; }
    void setTriggerMap (const TriggerMap& map);
    std::vector<int> getInputNotesForPad (int padIndex) const;   // MIDI notes that play this pad

    // Sample loops (WAV loop points, MPC layer loops) on note-on pads. Off by default: drum hits
    // should never repeat. Shared setting.
    bool getPlayLoops() const noexcept                  { return playLoops; }
    void setPlayLoops (bool shouldPlayLoops);

    // Pads switched off (the pad grid's on/off mode), by position: bit i = pad i+1 of every bank.
    // Saved with the project, not with presets, and kept when other programs are loaded: Kaia can
    // play only some pads of every kit (kick, snare, hi-hat) on top of another drum instrument.
    int getDisabledSlots() const noexcept               { return disabledSlots.load(); }
    PadMask getDisabledPads() const noexcept            { return padMaskForSlots (disabledSlots.load()); }
    void setDisabledSlots (int slots);
    void setPadDisabled (int padIndex, bool disabled);  // that position in every bank
    void setRowDisabled (int row, bool disabled);       // the 4 pads of a row (row 0 = pads 1-4)
    bool isRowDisabled (int row) const noexcept         { return ((disabledSlots.load() >> (row * 4)) & 0xf) == 0xf; }
    bool isPadDisabled (int padIndex) const noexcept    { return ! kit.isKeygroupProgram && padIndex >= 0
                                                                 && ((disabledSlots.load() >> (padIndex % kPadsPerBank)) & 1) != 0; }

    // The Loop tab's drum loop (instance state: saved with the project, kept across kit loads)
    const Loop& getLoop() const noexcept                { return loop; }
    void editLoop (const std::function<void (Loop&)>& edit);
    void setLoopPlaying (bool shouldPlay)               { engine.setLoopPlaying (shouldPlay); }
    bool isLoopPlaying() const noexcept                 { return engine.isLoopPlaying(); }
    // The MIDI note that plays each pad (what the loop sends and exports; -1 = none)
    std::vector<int> getPadOutputNotes() const          { return padOutputNotes (kit, &triggers); }
    // Writes a pattern as a MIDI file into the config folder (midi/) for dragging into a DAW.
    // Returns the file, or a non-existent one (error set) on failure.
    juce::File writeLoopMidiFile (int pattern, juce::String& error);
    // The tempo the loop plays at: the host's while synced to it, else its own
    double getLoopBpm() const noexcept;

    // Keys mode: the pads play an instrument in a key and scale over the drum kit (and the loop).
    // The instrument is instance state like the loop: saved with the project, kept across kit loads.
    const Keys& getKeys() const noexcept                { return keys; }
    void setKeys (const Keys& newKeys);
    const Kit& getInstrument() const noexcept           { return instrument; }
    bool hasInstrument() const noexcept                 { return ! instrument.pads.empty(); }
    void setInstrumentFromPad (const Pad& pad, const juce::String& name);   // a copy: later kit edits don't change it
    void setInstrumentFromSample (const SampleRef& ref);
    void loadInstrumentProgram (const ProgramLocation& location);           // a keygroup program
    void clearInstrument();
    bool isKeysMode() const noexcept                    { return keysMode; }
    void setKeysMode (bool shouldPlayKeys);
    void playKey (int note, int velocity)               { engine.keyNoteOn (note, velocity); }
    void releaseKey (int note)                          { engine.keyNoteOff (note); }

    // MIDI Learn: the next note-on from the host is assigned to the pad
    void startMidiLearn (int padIndex);
    void cancelMidiLearn();
    int getMidiLearnPad() const noexcept                { return learnPad; }
    int getLastInputNote() const noexcept               { return (int) (engine.getLastInputNote() & 0x7f); }
    bool hasReceivedInputNote() const noexcept          { return engine.getLastInputNote() != 0; }

    const std::vector<ProgramEntry>& getPrograms() const noexcept { return programs; }
    int getCurrentProgramIndex() const noexcept         { return currentProgramIndex; }
    const PackInfo& getPackInfo() const noexcept        { return packInfo; }
    const juce::File& getPackFile() const noexcept      { return packFile; }

    bool isLoading() const noexcept                     { return loadingJobs.load() > 0; }
    float getLoadProgress() const noexcept              { return loadProgress.load(); }
    const juce::String& getStatusMessage() const noexcept { return statusMessage; }
    const juce::StringArray& getWarnings() const noexcept { return warnings; }
    bool lastLoadFailed() const noexcept                { return statusIsError; }

    int selectedPad = 0;          // UI state, saved with the project
    int selectedBank = 0;
    // Editor window size, saved with the project (atomic: getStateInformation may run on a host thread)
    std::atomic<int> editorWidth { 1120 }, editorHeight { 720 };

private:
    class LoaderThread;

    void timerCallback() override;
    void rebuildRuntime();
    void pollMidiLearn();
    static TriggerMap defaultTriggerMap();
    void saveTriggerMapAsDefault();
    void setPreview (std::unique_ptr<PreviewSound> sound);
    void applyLoop();
    void applyInstrument (Kit newInstrument, SampleMap newSamples);
    void updateKeysCache();
    InstrumentSound instrumentSound() const             { return { &instrument, &instrumentSamples, keys }; }
    void applyLoadResult (LoadResult result, bool keepPrograms);
    void setStatus (const juce::String& message, bool isError);
    void enqueueJob (std::function<void()> job);
    void postToMessageThread (std::function<void()> fn);
    std::function<bool (float)> progressCallback (juce::uint32 generation);

    static BusesProperties makeBuses();

   #if KAIA_HEADLESS
    juce::AudioParameterFloat* masterParameter = nullptr;   // owned by the processor
   #else
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameters();
    juce::AudioProcessorValueTreeState parameters;
    std::atomic<float>* masterParam = nullptr;
   #endif
    juce::SmoothedValue<float> masterGain;

    SamplerEngine engine;

    Kit kit;

    std::optional<Pad> padClipboard;   // Copy pad / Paste pad (message thread)
    SampleMap samples;
    TriggerMap triggers;
    Loop loop;
    Keys keys;
    Kit instrument;                         // no pads = no instrument
    SampleMap instrumentSamples;
    bool keysMode = false;
    std::atomic<juce::uint32> instrumentGeneration { 0 };
    bool playLoops = false;
    std::atomic<int> disabledSlots { 0 };   // atomic: getStateInformation may run on a host thread
    std::array<std::vector<int>, 128> inputTable;   // triggers resolved against the kit (for the UI)

    std::unique_ptr<PreviewSound> preview;
    juce::uint32 previewCounter = 0;
    std::atomic<juce::uint32> previewGeneration { 0 };

    int learnPad = -1;
    juce::uint32 learnSequence = 0;

    juce::File packFile;
    PackInfo packInfo;
    std::vector<ProgramEntry> programs;
    int currentProgramIndex = -1;

    juce::String statusMessage;
    juce::StringArray warnings;
    bool statusIsError = false;

    std::unique_ptr<LoaderThread> loader;
    std::atomic<int> loadingJobs { 0 };
    std::atomic<float> loadProgress { 0.0f };
    std::atomic<juce::uint32> loadGeneration { 0 };
    std::shared_ptr<std::atomic<bool>> alive;
    juce::SharedResourcePointer<SharedSettings> settings;
    juce::ThreadPool previewPool { juce::ThreadPoolOptions().withNumberOfThreads (1).withThreadName ("Kaia preview") };

    juce::CriticalSection stateLock;
    juce::String cachedKitXml;     // for hosts that save state off the message thread
    juce::String cachedTriggerXml;
    juce::String cachedLoopXml;
    juce::String cachedKeysXml;
    bool stateDirty = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KaiaProcessor)
};

}
