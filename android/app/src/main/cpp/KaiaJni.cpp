// JNI entry points of libkaia.so, called by io.github.singularity098.kaia.engine.Native (Kotlin).
// Everything runs on Android's main thread, which is also JUCE's message thread, except where noted
// (midiIn: MIDI threads; packArtwork / programPads / librarySearch: background threads, they only
// read the immutable library index or files; xpnDeletePlan / xpnDeletePrograms / xpnRenameProgram: a background thread).
#include "AudioHost.h"
#include "JsonBridge.h"
#include "MidiOut.h"
#include "Formats/Library.h"
#include "Formats/XpnEditor.h"
#include "Formats/SampleSource.h"
#include <jni.h>
#include <atomic>
#if ! KAIA_HOST_TEST
 #include "MicRecorder.h"
 #include "TapAnalysis.h"
#endif

using namespace kaia;

namespace
{
    JavaVM* javaVM = nullptr;
    jclass nativeClass = nullptr;
    jmethodID onEventMethod = nullptr;

    enum Event { kitChanged = 1, libraryChanged = 2 };

    void sendEvent (int what)
    {
        if (javaVM == nullptr || nativeClass == nullptr)
            return;
        JNIEnv* env = nullptr;
        if (javaVM->GetEnv ((void**) &env, JNI_VERSION_1_6) != JNI_OK || env == nullptr)
            return;
        env->CallStaticVoidMethod (nativeClass, onEventMethod, (jint) what);
        if (env->ExceptionCheck())
            env->ExceptionClear();
    }

    struct Session : private juce::ChangeListener
    {
        Session()
        {
            heldNotes.fill (-1);
            processor = std::make_unique<KaiaProcessor>();
            audio = std::make_unique<AudioHost> (*processor, midiOut);
            processor->addChangeListener (this);
            library->addChangeListener (this);
        }

        ~Session() override
        {
            library->removeChangeListener (this);
            processor->removeChangeListener (this);
            audio.reset();
            midiOut.close();
            processor.reset();
        }

        void changeListenerCallback (juce::ChangeBroadcaster* source) override
        {
            sendEvent (source == processor.get() ? kitChanged : libraryChanged);
        }

        MidiOut midiOut;
        std::unique_ptr<KaiaProcessor> processor;
        std::unique_ptr<AudioHost> audio;
        juce::SharedResourcePointer<LibraryService> library;
        juce::SharedResourcePointer<SharedSettings> settings;
        std::array<int, kMaxPads> heldNotes;      // the note padDown() played on each pad, -1 = not held
        std::map<juce::String, std::shared_ptr<const Kit>> parsedPrograms;   // library program pads
        juce::CriticalSection parsedLock;
       #if ! KAIA_HOST_TEST
        std::unique_ptr<MicRecorder> mic;                                     // latency test only
       #endif
    };

    std::unique_ptr<Session> session;
    std::unique_ptr<juce::ScopedJuceInitialiser_GUI> juceInit;

    juce::String str (JNIEnv* env, jstring s)
    {
        if (s == nullptr)
            return {};
        auto* chars = env->GetStringUTFChars (s, nullptr);
        auto result = juce::String (juce::CharPointer_UTF8 (chars));
        env->ReleaseStringUTFChars (s, chars);
        return result;
    }

    jstring jstr (JNIEnv* env, const juce::String& s)
    {
        return env->NewStringUTF (s.toRawUTF8());
    }

    jstring jjson (JNIEnv* env, const juce::var& v)
    {
        return jstr (env, json::toString (v));
    }

    jbyteArray bytes (JNIEnv* env, const void* data, size_t size)
    {
        auto a = env->NewByteArray ((jsize) size);
        if (a != nullptr && size > 0)
            env->SetByteArrayRegion (a, 0, (jsize) size, (const jbyte*) data);
        return a;
    }

    juce::var parse (JNIEnv* env, jstring s)    { return juce::JSON::parse (str (env, s)); }

    KaiaProcessor& proc()                        { return *session->processor; }

    std::shared_ptr<const Kit> programKit (const juce::String& location)
    {
        {
            const juce::ScopedLock sl (session->parsedLock);
            auto it = session->parsedPrograms.find (location);
            if (it != session->parsedPrograms.end())
                return it->second;
        }
        auto kit = std::make_shared<Kit>();
        juce::StringArray warnings;
        juce::String error;
        if (! KitLoader::parseProgram (ProgramLocation::fromString (location), *kit, warnings, error))
            kit = nullptr;
        const juce::ScopedLock sl (session->parsedLock);
        if (session->parsedPrograms.size() > 64)
            session->parsedPrograms.clear();
        session->parsedPrograms[location] = kit;
        return kit;
    }

    int auditionNoteFor (const Pad& pad)
    {
        return pad.isKeygroup() ? juce::jlimit (pad.noteLow, pad.noteHigh, 60) : pad.note;
    }

    juce::String favouriteKey (const char* kind, const LibraryPack& pack, const juce::String& path)
    {
        return juce::String (kind) + "\t" + pack.file.getFullPathName() + "\t" + path;
    }
}

#define KAIA_JNI(ret, name) extern "C" JNIEXPORT ret JNICALL Java_io_github_singularity098_kaia_engine_Native_##name

//==============================================================================
KAIA_JNI (void, nativeInit) (JNIEnv* env, jclass cls, jstring configDir)
{
    if (session != nullptr)
        return;
    env->GetJavaVM (&javaVM);
    nativeClass = (jclass) env->NewGlobalRef (cls);
    onEventMethod = env->GetStaticMethodID (cls, "onEvent", "(I)V");

    setenv ("KAIA_CONFIG_DIR", str (env, configDir).toRawUTF8(), 1);
    juceInit = std::make_unique<juce::ScopedJuceInitialiser_GUI>();   // this thread becomes the message thread
    session = std::make_unique<Session>();
}

KAIA_JNI (jboolean, startAudio) (JNIEnv*, jclass)         { return session->audio->start(); }
KAIA_JNI (void, stopAudio) (JNIEnv*, jclass)              { session->audio->stop(); }
KAIA_JNI (jboolean, isAudioRunning) (JNIEnv*, jclass)     { return session->audio->isRunning(); }
KAIA_JNI (void, setBufferBursts) (JNIEnv*, jclass, jint b){ session->audio->setBufferBursts (b); }
KAIA_JNI (void, setAskForMMap) (JNIEnv*, jclass, jboolean a) { session->audio->setAskForMMap (a); }
KAIA_JNI (void, panic) (JNIEnv*, jclass)                  { proc().getEngine().allSoundOff(); proc().stopPreview(); }

KAIA_JNI (jstring, audioInfo) (JNIEnv* env, jclass)
{
    auto i = session->audio->getInfo();
    auto o = new juce::DynamicObject();
    o->setProperty ("running", session->audio->isRunning());
    o->setProperty ("sampleRate", i.sampleRate);
    o->setProperty ("burst", i.framesPerBurst);
    o->setProperty ("buffer", i.bufferFrames);
    o->setProperty ("xruns", i.xruns);
    o->setProperty ("latencyMs", i.latencyMs);
    o->setProperty ("lowLatency", i.lowLatency);
    o->setProperty ("aaudio", i.aaudio);
    o->setProperty ("exclusive", i.exclusive);
    o->setProperty ("mmap", i.mmap);
    o->setProperty ("mmapPolicy", i.mmapPolicy);
    o->setProperty ("mmapExclusivePolicy", i.mmapExclusivePolicy);
    o->setProperty ("askForMMap", i.askForMMap);
    return jjson (env, juce::var (o));
}

// Latency test (Settings): each tap asks for a beep. latencyResult then gives the time from the touch
// event to the beep at the speaker (Oboe timestamps) and, with the microphone on, the time from the
// sound of the tap to the beep (the whole chain, touchscreen included).
KAIA_JNI (jboolean, latencyStartMic) (JNIEnv*, jclass)
{
   #if KAIA_HOST_TEST
    return false;
   #else
    if (session->mic == nullptr)
        session->mic = std::make_unique<MicRecorder>();
    return session->mic->isRunning() || session->mic->start (session->audio->getInfo().sampleRate);
   #endif
}

KAIA_JNI (void, latencyStopMic) (JNIEnv*, jclass)
{
   #if ! KAIA_HOST_TEST
    session->mic.reset();
   #endif
}

KAIA_JNI (jfloat, latencyMicLevel) (JNIEnv*, jclass)
{
   #if ! KAIA_HOST_TEST
    if (session->mic != nullptr)
        return session->mic->takePeak();
   #endif
    return 0.0f;
}

KAIA_JNI (jint, latencyTap) (JNIEnv*, jclass)
{
    return (jint) session->audio->requestTestTone();
}

KAIA_JNI (jstring, latencyResult) (JNIEnv* env, jclass, jint seq, jlong eventNanos)
{
    auto o = new juce::DynamicObject();
    int64_t presentNs = 0;
    if (session->audio->testToneTime ((uint32_t) seq, presentNs))
        o->setProperty ("softwareMs", (double) (presentNs - (int64_t) eventNanos) / 1.0e6);
   #if ! KAIA_HOST_TEST
    if (session->mic != nullptr && session->mic->isRunning())
    {
        const int rate = session->mic->getSampleRate();
        std::vector<float> recording ((size_t) (rate * 1.4));
        const int n = session->mic->copyLast (recording.data(), (int) recording.size());
        auto r = analyseTap (recording.data(), n, rate, AudioHost::kTestToneHz);
        if (r.latencyMs > 0.0)
            o->setProperty ("totalMs", r.latencyMs);
        else
            o->setProperty ("error", juce::String (r.error));
    }
   #endif
    return jjson (env, juce::var (o));
}

KAIA_JNI (jbyteArray, saveState) (JNIEnv* env, jclass)
{
    juce::MemoryBlock block;
    proc().getStateInformation (block);
    return bytes (env, block.getData(), block.getSize());
}

KAIA_JNI (void, restoreState) (JNIEnv* env, jclass, jbyteArray data)
{
    auto size = env->GetArrayLength (data);
    std::vector<jbyte> buffer ((size_t) size);
    env->GetByteArrayRegion (data, 0, size, buffer.data());
    proc().setStateInformation (buffer.data(), (int) size);
}

//==============================================================================
KAIA_JNI (jstring, kitJson) (JNIEnv* env, jclass)                 { return jjson (env, json::kit (proc())); }
KAIA_JNI (jstring, padJson) (JNIEnv* env, jclass, jint pad)       { return jjson (env, json::pad (proc(), pad)); }
KAIA_JNI (jstring, stateJson) (JNIEnv* env, jclass)               { return jjson (env, json::state (proc())); }
KAIA_JNI (jstring, loopJson) (JNIEnv* env, jclass)                { return jjson (env, json::loop (proc().getLoop())); }
KAIA_JNI (jstring, modulesJson) (JNIEnv* env, jclass)             { return jjson (env, json::drumModules()); }
KAIA_JNI (jstring, templatesJson) (JNIEnv* env, jclass)           { return jjson (env, json::loopTemplates()); }
KAIA_JNI (jstring, keysJson) (JNIEnv* env, jclass)                { return jjson (env, json::keys (proc())); }

KAIA_JNI (jbyteArray, packImage) (JNIEnv* env, jclass)
{
    auto& image = proc().getPackInfo().image;
    return image.getSize() > 0 ? bytes (env, image.getData(), image.getSize()) : nullptr;
}

// Overview peaks (0..1) of a layer's sample
KAIA_JNI (jfloatArray, layerOverview) (JNIEnv* env, jclass, jint padIndex, jint layer)
{
    auto& kit = proc().getKit();
    if (padIndex < 0 || padIndex >= (int) kit.pads.size())
        return nullptr;
    auto& pad = kit.pads[(size_t) padIndex];
    if (layer < 0 || layer >= (int) pad.layers.size())
        return nullptr;
    auto s = proc().getSample (pad.layers[(size_t) layer].sample);
    if (s == nullptr || s->overview.empty())
        return nullptr;
    auto a = env->NewFloatArray ((jsize) s->overview.size());
    env->SetFloatArrayRegion (a, 0, (jsize) s->overview.size(), s->overview.data());
    return a;
}

// Per-frame values for the UI. ints: [0] voices, [1] last input note (sequence << 8 | note),
// [2] its velocity, [3] playing pattern (-1 stopped), [4] sounding preview id, [5] loading,
// [6] last hit pad (sequence << 8 | pad), [7] loop playing, [8..135] voices per pad, [136..263] hits per pad,
// [264..391] instrument voices per MIDI note, [392..519] instrument notes played per MIDI note (Keys mode).
// floats: [0] loop position (ticks), [1] loop tempo, [2] load progress, [3] master dB
KAIA_JNI (void, poll) (JNIEnv* env, jclass, jintArray ints, jfloatArray floats)
{
    auto& e = proc().getEngine();
    jint iv[8 + 2 * kMaxPads + 2 * 128];
    iv[0] = e.getActiveVoiceCount();
    iv[1] = (jint) e.getLastInputNote();
    iv[2] = e.getLastInputVelocity();
    iv[3] = e.getPlayingPattern();
    iv[4] = (jint) e.getSoundingPreview();
    iv[5] = proc().isLoading() ? 1 : 0;
    iv[6] = (jint) e.getLastHitPad();
    iv[7] = e.isLoopPlaying() ? 1 : 0;
    for (int p = 0; p < kMaxPads; ++p)
    {
        iv[8 + p] = e.getPadVoiceCount (p);
        iv[8 + kMaxPads + p] = (jint) e.getPadHitCount (p);
    }
    // Keys mode: per MIDI note
    for (int n = 0; n < 128; ++n)
    {
        iv[8 + 2 * kMaxPads + n] = e.getKeyVoiceCount (n);
        iv[8 + 2 * kMaxPads + 128 + n] = (jint) e.getKeyHitCount (n);
    }
    env->SetIntArrayRegion (ints, 0, juce::jmin ((jsize) (8 + 2 * kMaxPads + 256), env->GetArrayLength (ints)), iv);

    jfloat fv[4] = { e.getLoopPosition(), (float) proc().getLoopBpm(), proc().getLoadProgress(), proc().getMasterVolumeDb() };
    env->SetFloatArrayRegion (floats, 0, juce::jmin ((jsize) 4, env->GetArrayLength (floats)), fv);
}

//==============================================================================
KAIA_JNI (void, padDown) (JNIEnv*, jclass, jint padIndex, jint velocity)
{
    auto& kit = proc().getKit();
    if (padIndex < 0 || padIndex >= juce::jmin (kMaxPads, (int) kit.pads.size()))
        return;
    auto note = auditionNoteFor (kit.pads[(size_t) padIndex]);
    auto& held = session->heldNotes[(size_t) padIndex];
    if (held >= 0 && held != note)
        proc().getEngine().auditionNoteOff (held);
    held = note;
    if (note >= 0)
        proc().getEngine().auditionNoteOn (note, juce::jlimit (1, 127, (int) velocity));
}

// Releases the note padDown() started: the kit or the pad's note may have changed since
KAIA_JNI (void, padUp) (JNIEnv*, jclass, jint padIndex)
{
    if (padIndex < 0 || padIndex >= kMaxPads)
        return;
    if (auto note = std::exchange (session->heldNotes[(size_t) padIndex], -1); note >= 0)
        proc().getEngine().auditionNoteOff (note);
}

//==============================================================================
// Keys mode
KAIA_JNI (void, keyDown) (JNIEnv*, jclass, jint note, jint velocity)  { proc().playKey (juce::jlimit (0, 127, (int) note), juce::jlimit (1, 127, (int) velocity)); }
KAIA_JNI (void, keyUp) (JNIEnv*, jclass, jint note)                   { proc().releaseKey (juce::jlimit (0, 127, (int) note)); }
KAIA_JNI (void, setKeysMode) (JNIEnv*, jclass, jboolean on)           { proc().setKeysMode (on); }
KAIA_JNI (void, clearInstrument) (JNIEnv*, jclass)                    { proc().clearInstrument(); }

KAIA_JNI (void, editKeys) (JNIEnv* env, jclass, jstring patch)
{
    auto v = parse (env, patch);
    auto k = proc().getKeys();
    json::applyKeysPatch (k, v);
    proc().setKeys (k);
}

namespace
{
    juce::String padTitle (const Pad& pad, int index)
    {
        if (pad.name.isNotEmpty() && ! pad.isKeygroup())
            return pad.name;
        for (auto& l : pad.layers)
            if (l.hasSample())
                return l.name.isNotEmpty() ? l.name : l.sample.displayName();
        return padName (index);
    }
}

KAIA_JNI (void, instrumentFromPad) (JNIEnv*, jclass, jint padIndex)
{
    auto& kit = proc().getKit();
    if (padIndex >= 0 && padIndex < (int) kit.pads.size())
        proc().setInstrumentFromPad (kit.pads[(size_t) padIndex], padTitle (kit.pads[(size_t) padIndex], padIndex));
}

KAIA_JNI (void, instrumentFromSample) (JNIEnv* env, jclass, jstring ref)
{
    proc().setInstrumentFromSample (SampleRef::fromString (str (env, ref)));
}

KAIA_JNI (jboolean, instrumentFromProgramPad) (JNIEnv* env, jclass, jstring location, jint sourcePad)
{
    auto loc = str (env, location);
    auto kit = programKit (loc);
    if (kit == nullptr || sourcePad < 0 || sourcePad >= (int) kit->pads.size())
        return false;
    proc().setInstrumentFromPad (kit->pads[(size_t) sourcePad],
                                 ProgramLocation::fromString (loc).displayName() + " " + padTitle (kit->pads[(size_t) sourcePad], sourcePad));
    return true;
}

KAIA_JNI (void, instrumentProgram) (JNIEnv* env, jclass, jstring location)
{
    proc().loadInstrumentProgram (ProgramLocation::fromString (str (env, location)));
}

KAIA_JNI (void, select) (JNIEnv*, jclass, jint pad, jint bank)
{
    if (pad >= 0)  proc().selectedPad = juce::jlimit (0, juce::jmax (0, (int) proc().getKit().pads.size() - 1), (int) pad);
    if (bank >= 0) proc().selectedBank = juce::jlimit (0, kNumBanks - 1, (int) bank);
}

KAIA_JNI (void, editPad) (JNIEnv* env, jclass, jint padIndex, jstring patch)
{
    auto v = parse (env, patch);
    proc().editPad (padIndex, [&v] (Pad& p) { json::applyPadPatch (p, v); });
}

KAIA_JNI (void, clonePad) (JNIEnv*, jclass, jint target, jint source)
{
    proc().clonePad (target, source);
}

KAIA_JNI (void, copyPad) (JNIEnv*, jclass, jint pad)          { proc().copyPad (pad); }
KAIA_JNI (void, pastePad) (JNIEnv*, jclass, jint pad)         { proc().pastePad (pad); }
KAIA_JNI (jboolean, hasCopiedPad) (JNIEnv*, jclass)           { return proc().hasCopiedPad(); }

KAIA_JNI (void, editLayer) (JNIEnv* env, jclass, jint padIndex, jint layer, jstring patch)
{
    auto v = parse (env, patch);
    proc().editPad (padIndex, [&v, layer] (Pad& p)
    {
        if (layer >= 0 && layer < (int) p.layers.size())
            json::applyLayerPatch (p.layers[(size_t) layer], v);
    });
}

KAIA_JNI (void, editKit) (JNIEnv* env, jclass, jstring patch)
{
    auto v = parse (env, patch);
    proc().editKit ([&v] (Kit& k) { json::applyKitPatch (k, v); });
}

KAIA_JNI (void, enableAllPads) (JNIEnv*, jclass) { proc().setDisabledSlots (0); }
KAIA_JNI (void, setPlayLoops) (JNIEnv*, jclass, jboolean on)              { proc().setPlayLoops (on); }
KAIA_JNI (void, setMasterDb) (JNIEnv*, jclass, jfloat db)                 { proc().setMasterVolumeDb (db); }
KAIA_JNI (void, newEmptyKit) (JNIEnv*, jclass)                            { proc().newEmptyKit(); }

//==============================================================================
KAIA_JNI (void, openPack) (JNIEnv* env, jclass, jstring path, jstring select)
{
    auto sel = str (env, select);
    proc().openPack (juce::File (str (env, path)), sel.isNotEmpty() ? ProgramLocation::fromString (sel) : ProgramLocation {});
}

// Recently opened programs, expansions and folders (shared with the desktop's Open > Recent)
KAIA_JNI (jstring, recents) (JNIEnv* env, jclass)
{
    return env->NewStringUTF (Recents::list (session->settings->get()).joinIntoString ("\n").toRawUTF8());
}

KAIA_JNI (void, addRecent) (JNIEnv* env, jclass, jstring path)
{
    Recents::add (session->settings->get(), juce::File (str (env, path)));
}

KAIA_JNI (void, loadProgramAt) (JNIEnv*, jclass, jint index)              { proc().loadProgramAt (index); }
KAIA_JNI (void, stepProgram) (JNIEnv*, jclass, jint delta)                { proc().stepProgram (delta); }
KAIA_JNI (void, loadProgram) (JNIEnv* env, jclass, jstring location)      { proc().loadProgram (ProgramLocation::fromString (str (env, location))); }
KAIA_JNI (void, relink) (JNIEnv* env, jclass, jstring folder)             { proc().relinkMissingSamples (juce::File (str (env, folder))); }

KAIA_JNI (void, loadAudioFiles) (JNIEnv* env, jclass, jobjectArray paths)
{
    juce::Array<juce::File> files;
    for (jsize i = 0; i < env->GetArrayLength (paths); ++i)
        files.add (juce::File (str (env, (jstring) env->GetObjectArrayElement (paths, i))));
    proc().loadAudioFiles (files);
}

// mode: 0 replace, 1 append (new layer), 2 replace layer `layer`
KAIA_JNI (void, assignSamples) (JNIEnv* env, jclass, jint padIndex, jobjectArray refs, jint mode, jint layer)
{
    std::vector<SampleRef> list;
    for (jsize i = 0; i < env->GetArrayLength (refs); ++i)
        list.push_back (SampleRef::fromString (str (env, (jstring) env->GetObjectArrayElement (refs, i))));
    proc().assignSamplesToPad (padIndex, list, (KaiaProcessor::AssignMode) juce::jlimit (0, 2, (int) mode), layer);
}

KAIA_JNI (jboolean, importPad) (JNIEnv* env, jclass, jint padIndex, jstring location, jint sourcePad)
{
    auto kit = programKit (str (env, location));
    if (kit == nullptr || sourcePad < 0 || sourcePad >= (int) kit->pads.size())
        return false;
    proc().importPad (padIndex, kit->pads[(size_t) sourcePad]);
    return true;
}

KAIA_JNI (void, previewSample) (JNIEnv* env, jclass, jstring ref)     { proc().previewSample (SampleRef::fromString (str (env, ref))); }
KAIA_JNI (void, stopPreview) (JNIEnv*, jclass)                         { proc().stopPreview(); }

KAIA_JNI (void, previewProgramPad) (JNIEnv* env, jclass, jstring location, jint sourcePad)
{
    auto kit = programKit (str (env, location));
    if (kit != nullptr && sourcePad >= 0 && sourcePad < (int) kit->pads.size())
        proc().previewPad (kit->pads[(size_t) sourcePad]);
}

// The pads of a library program that have samples: [{index, label, name, layers}] (any thread)
KAIA_JNI (jstring, programPads) (JNIEnv* env, jclass, jstring location)
{
    juce::Array<juce::var> list;
    if (auto kit = programKit (str (env, location)))
    {
        for (int i = 0; i < (int) kit->pads.size(); ++i)
        {
            auto& pad = kit->pads[(size_t) i];
            if (! pad.hasAnySample())
                continue;
            auto o = new juce::DynamicObject();
            o->setProperty ("index", i);
            o->setProperty ("label", kit->isKeygroupProgram ? noteName (pad.noteLow) : padName (i));
            juce::String name = pad.name;
            if (name.isEmpty())
                for (auto& l : pad.layers)
                    if (l.hasSample()) { name = l.name.isNotEmpty() ? l.name : l.sample.displayName(); break; }
            o->setProperty ("name", name);
            o->setProperty ("layers", (int) pad.layers.size());
            list.add (juce::var (o));
        }
    }
    return jjson (env, list);
}

//==============================================================================
KAIA_JNI (jstring, listPresets) (JNIEnv* env, jclass)
{
    juce::Array<juce::var> list;
    for (auto& p : Presets::list())
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("name", p.name);
        o->setProperty ("path", p.file.getFullPathName());
        list.add (juce::var (o));
    }
    return jjson (env, list);
}

KAIA_JNI (jstring, savePreset) (JNIEnv* env, jclass, jstring name)
{
    juce::String error;
    proc().savePreset (str (env, name), error);
    return jstr (env, error);
}

KAIA_JNI (void, loadPreset) (JNIEnv* env, jclass, jstring path)           { proc().loadPreset (juce::File (str (env, path))); }
KAIA_JNI (jboolean, deletePreset) (JNIEnv* env, jclass, jstring path)     { return Presets::remove (juce::File (str (env, path))); }

//==============================================================================
KAIA_JNI (void, startLearn) (JNIEnv*, jclass, jint pad)   { proc().startMidiLearn (pad); }
KAIA_JNI (void, cancelLearn) (JNIEnv*, jclass)            { proc().cancelMidiLearn(); }

namespace
{
    void editTriggers (const std::function<void (TriggerMap&)>& fn)
    {
        auto map = proc().getTriggerMap();
        fn (map);
        proc().setTriggerMap (map);
    }
}

KAIA_JNI (jboolean, selectModule) (JNIEnv* env, jclass, jstring id)
{
    auto map = proc().getTriggerMap();
    if (! map.selectModule (str (env, id)))
        return false;
    proc().setTriggerMap (map);
    return true;
}

KAIA_JNI (void, setZoneNotes) (JNIEnv* env, jclass, jint zone, jintArray notes)
{
    std::vector<int> list ((size_t) env->GetArrayLength (notes));
    env->GetIntArrayRegion (notes, 0, (jsize) list.size(), reinterpret_cast<jint*> (list.data()));
    editTriggers ([&] (TriggerMap& m) { m.setZoneNotes (zone, list); });
}

KAIA_JNI (void, moveNoteToZone) (JNIEnv*, jclass, jint note, jint zone)  { editTriggers ([=] (TriggerMap& m) { m.moveNoteToZone (note, zone); }); }
KAIA_JNI (void, removeZoneNote) (JNIEnv*, jclass, jint note, jint zone)  { editTriggers ([=] (TriggerMap& m) { m.removeNote (note, zone); }); }
KAIA_JNI (void, resetModule) (JNIEnv*, jclass)                           { editTriggers ([] (TriggerMap& m) { m.resetToFactory(); }); }
KAIA_JNI (void, setHiHatChoke) (JNIEnv*, jclass, jboolean on)            { editTriggers ([=] (TriggerMap& m) { m.hiHatChoke = on; }); }
KAIA_JNI (void, forgetLearned) (JNIEnv*, jclass, jint pad)               { editTriggers ([=] (TriggerMap& m) { m.forgetPad (pad); }); }
KAIA_JNI (void, learnNote) (JNIEnv*, jclass, jint note, jint pad)        { editTriggers ([=] (TriggerMap& m) { m.learn (note, pad); }); }

KAIA_JNI (jstring, saveCustomMap) (JNIEnv* env, jclass, jstring name)
{
    juce::String error;
    auto n = str (env, name).trim();
    if (n.isNotEmpty() && CustomDrumMaps::save (n, proc().getTriggerMap().notes, error))
        editTriggers ([&] (TriggerMap& m) { m.moduleId = CustomDrumMaps::kIdPrefix + n; });
    return jstr (env, error);
}

KAIA_JNI (jboolean, deleteCustomMap) (JNIEnv* env, jclass, jstring name)  { return CustomDrumMaps::remove (str (env, name)); }

//==============================================================================
KAIA_JNI (void, editLoop) (JNIEnv* env, jclass, jstring patch)
{
    auto v = parse (env, patch);
    proc().editLoop ([&v] (Loop& l) { json::applyLoopPatch (l, v); });
}

KAIA_JNI (void, setLoopCell) (JNIEnv*, jclass, jint pad, jint step, jint velocity)
{
    proc().editLoop ([=] (Loop& l) { l.setCell (pad, step, velocity); });
}

KAIA_JNI (void, setLoopCellVelocity) (JNIEnv*, jclass, jint pad, jint step, jint velocity)
{
    proc().editLoop ([=] (Loop& l) { l.setCellVelocity (pad, step, velocity); });
}

KAIA_JNI (void, setLoopPlaying) (JNIEnv*, jclass, jboolean play)         { proc().setLoopPlaying (play); }

KAIA_JNI (void, applyLoopTemplate) (JNIEnv*, jclass, jint index)
{
    auto& list = loopTemplates();
    if (index < 0 || index >= (int) list.size())
        return;
    auto pads = findDrumPads (proc().getKit(), proc().getTriggerMap(), proc().selectedBank);
    proc().editLoop ([&] (Loop& l) { applyLoopTemplate (l, list[(size_t) index], pads); });
}

// My beats: in the folder of the setting beatsFolder (default: the config folder's beats/)
namespace
{
    juce::File beatsDirectory()
    {
        return LoopBeats::directoryFor (session->settings->get().getValue ("beatsFolder"));
    }
}

KAIA_JNI (jstring, beatsFolder) (JNIEnv* env, jclass)       { return jstr (env, beatsDirectory().getFullPathName()); }

KAIA_JNI (jstring, beatsJson) (JNIEnv* env, jclass)
{
    juce::Array<juce::var> list;
    for (auto& b : LoopBeats::list (beatsDirectory()))
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", b.name);
        o->setProperty ("group", b.group);
        o->setProperty ("path", b.file.getFullPathName());
        list.add (juce::var (o));
    }
    return jjson (env, list);
}

// Saves the current pattern. Returns "" when saved, "?" when the name is taken (and !overwrite), else the error
KAIA_JNI (jstring, saveLoopBeat) (JNIEnv* env, jclass, jstring name, jboolean overwrite)
{
    auto n = str (env, name).trim();
    auto dir = beatsDirectory();
    if (n.isEmpty())
        return jstr (env, "Enter a name");
    if (! overwrite && LoopBeats::fileFor (dir, n).existsAsFile())
        return jstr (env, "?");
    juce::String error;
    LoopBeats::save (proc().getLoop(), n, dir, proc().getPadOutputNotes(), proc().getLoopBpm(), error);
    return jstr (env, error);
}

// Replaces the current pattern with the beat; returns the error, or ""
KAIA_JNI (jstring, loadLoopBeat) (JNIEnv* env, jclass, jstring path)
{
    Loop beat;
    juce::String error;
    if (LoopBeats::read (juce::File (str (env, path)), beat, error, LoopBeats::notePads (proc().getKit(), proc().getTriggerMap())))
        proc().editLoop ([&] (Loop& l) { LoopBeats::apply (l, beat); });
    return jstr (env, error);
}

KAIA_JNI (jboolean, deleteLoopBeat) (JNIEnv* env, jclass, jstring path)
{
    return LoopBeats::remove (juce::File (str (env, path)), beatsDirectory());
}

// Returns the file's path, or "!error"
KAIA_JNI (jstring, writeLoopMidi) (JNIEnv* env, jclass, jint pattern)
{
    juce::String error;
    auto file = proc().writeLoopMidiFile (pattern, error);
    return jstr (env, file.existsAsFile() ? file.getFullPathName() : "!" + error);
}

//==============================================================================
KAIA_JNI (void, midiIn) (JNIEnv* env, jclass, jint stream, jbyteArray data, jint offset, jint count)
{
    if (session == nullptr || count <= 0)
        return;
    jbyte buffer[512];
    while (count > 0)
    {
        auto n = juce::jmin ((jint) sizeof (buffer), count);
        env->GetByteArrayRegion (data, offset, n, buffer);
        session->audio->pushMidi (stream, reinterpret_cast<const juce::uint8*> (buffer), n);
        offset += n;
        count -= n;
    }
}

KAIA_JNI (jboolean, openMidiOut) (JNIEnv* env, jclass, jobject device, jint port) { return session->midiOut.open (env, device, port); }
KAIA_JNI (void, closeMidiOut) (JNIEnv*, jclass)                                   { session->midiOut.close(); }

//==============================================================================
KAIA_JNI (jstring, getSetting) (JNIEnv* env, jclass, jstring key, jstring fallback)
{
    return jstr (env, session->settings->get().getValue (str (env, key), str (env, fallback)));
}

KAIA_JNI (void, setSetting) (JNIEnv* env, jclass, jstring key, jstring value)
{
    auto& props = session->settings->get();
    props.setValue (str (env, key), str (env, value));
    props.saveIfNeeded();
}

//==============================================================================
KAIA_JNI (jstring, libraryStatus) (JNIEnv* env, jclass)
{
    auto& lib = *session->library;
    auto o = new juce::DynamicObject();
    o->setProperty ("root", lib.getRoot().getFullPathName());
    juce::Array<juce::var> roots;
    for (auto& r : lib.getRoots())
        roots.add (r.getFullPathName());
    o->setProperty ("roots", roots);
    o->setProperty ("scanning", lib.isScanning());
    o->setProperty ("status", lib.getStatus());
    if (auto index = lib.getIndex())
    {
        o->setProperty ("packs", (int) index->packs.size());
        o->setProperty ("programs", index->numPrograms());
        o->setProperty ("samples", index->numSamples());
    }
    return jjson (env, juce::var (o));
}

KAIA_JNI (void, setLibraryRoot) (JNIEnv* env, jclass, jstring path)   { session->library->setRoot (juce::File (str (env, path))); }
KAIA_JNI (void, addLibraryRoot) (JNIEnv* env, jclass, jstring path)   { session->library->addRoot (juce::File (str (env, path))); }
KAIA_JNI (void, removeLibraryRoot) (JNIEnv* env, jclass, jstring path){ session->library->removeRoot (juce::File (str (env, path))); }
KAIA_JNI (void, rescanLibrary) (JNIEnv*, jclass)                      { session->library->rescan(); }
KAIA_JNI (void, ensureLibraryScanned) (JNIEnv*, jclass)               { session->library->ensureScanned(); }

// [{title, path, file, archive, protected, programs, samples}]
KAIA_JNI (jstring, libraryPacks) (JNIEnv* env, jclass)
{
    juce::Array<juce::var> list;
    if (auto index = session->library->getIndex())
    {
        for (auto& pack : index->packs)
        {
            auto o = new juce::DynamicObject();
            o->setProperty ("title", pack.title);
            o->setProperty ("path", pack.relativePath);
            o->setProperty ("file", pack.file.getFullPathName());
            o->setProperty ("archive", pack.isArchive);
            o->setProperty ("protected", pack.isProtected);
            o->setProperty ("programs", pack.programs.size());
            o->setProperty ("samples", pack.samples.size());
            list.add (juce::var (o));
        }
    }
    return jjson (env, list);
}

namespace
{
    juce::var itemVar (const LibraryPack& pack, int packIndex, int itemIndex, bool program, const std::set<juce::String>& favs)
    {
        auto& path = program ? pack.programs[itemIndex] : pack.samples[itemIndex];
        auto o = new juce::DynamicObject();
        o->setProperty ("pack", packIndex);
        o->setProperty ("item", itemIndex);
        o->setProperty ("name", LibraryPack::displayName (path));
        o->setProperty ("folder", LibraryPack::folderOf (path));
        o->setProperty ("path", path);
        o->setProperty ("ref", program ? pack.programLocation (itemIndex).toString() : pack.sampleRef (itemIndex).toString());
        auto key = favouriteKey (program ? "program" : "sample", pack, path);
        o->setProperty ("key", key);
        o->setProperty ("fav", favs.count (key) > 0);
        return juce::var (o);
    }

    // MPC expansions ship a render of each program as "[Previews]/<program>.xpm.wav"
    std::map<juce::String, int> previewSamples (const LibraryPack& pack)
    {
        std::map<juce::String, int> names;
        for (int i = 0; i < pack.samples.size(); ++i)
        {
            auto& path = pack.samples.getReference (i);
            if (! LibraryPack::folderOf (path).containsIgnoreCase ("previews"))
                continue;
            auto name = LibraryPack::displayName (path);
            if (isProgramFileName (name))
                name = name.upToLastOccurrenceOf (".", false, false);
            names.emplace (name.toLowerCase(), i);
        }
        return names;
    }
}

// One pack's programs and samples: {programs: [...], samples: [...]}; programs carry "preview" (a sample ref)
KAIA_JNI (jstring, libraryPack) (JNIEnv* env, jclass, jint packIndex)
{
    auto o = new juce::DynamicObject();
    auto index = session->library->getIndex();
    if (index != nullptr && packIndex >= 0 && packIndex < (int) index->packs.size())
    {
        auto& pack = index->packs[(size_t) packIndex];
        auto favs = Favourites::load();
        auto previews = previewSamples (pack);
        juce::Array<juce::var> programs, samples;
        for (int i = 0; i < pack.programs.size(); ++i)
        {
            auto v = itemVar (pack, packIndex, i, true, favs);
            auto it = previews.find (LibraryPack::displayName (pack.programs[i]).toLowerCase());
            if (it != previews.end())
                v.getDynamicObject()->setProperty ("preview", pack.sampleRef (it->second).toString());
            programs.add (v);
        }
        for (int i = 0; i < pack.samples.size(); ++i)
            samples.add (itemVar (pack, packIndex, i, false, favs));
        o->setProperty ("programs", programs);
        o->setProperty ("samples", samples);
    }
    return jjson (env, juce::var (o));
}

// Every word must appear in the item's name, its folder or the pack's title (any thread)
KAIA_JNI (jstring, librarySearch) (JNIEnv* env, jclass, jstring query, jboolean favouritesOnly, jint limit)
{
    auto words = juce::StringArray::fromTokens (str (env, query).toLowerCase(), " ", "\"");
    words.removeEmptyStrings();
    auto favs = Favourites::load();
    juce::Array<juce::var> programs, samples;
    auto index = session->library->getIndex();
    if (index != nullptr)
    {
        for (int p = 0; p < (int) index->packs.size(); ++p)
        {
            auto& pack = index->packs[(size_t) p];
            auto title = (pack.title + " " + pack.relativePath).toLowerCase();
            auto previews = previewSamples (pack);
            auto scan = [&] (const juce::StringArray& items, bool program, juce::Array<juce::var>& out)
            {
                for (int i = 0; i < items.size() && out.size() < limit; ++i)
                {
                    auto& path = items.getReference (i);
                    if (favouritesOnly && favs.count (favouriteKey (program ? "program" : "sample", pack, path)) == 0)
                        continue;
                    auto lower = path.toLowerCase();
                    bool all = true;
                    for (auto& w : words)
                        if (! lower.contains (w) && ! title.contains (w)) { all = false; break; }
                    if (! all)
                        continue;
                    auto v = itemVar (pack, p, i, program, favs);
                    v.getDynamicObject()->setProperty ("packTitle", pack.title);
                    if (program)
                    {
                        auto it = previews.find (LibraryPack::displayName (path).toLowerCase());
                        if (it != previews.end())
                            v.getDynamicObject()->setProperty ("preview", pack.sampleRef (it->second).toString());
                    }
                    out.add (v);
                }
            };
            scan (pack.programs, true, programs);
            scan (pack.samples, false, samples);
        }
    }
    auto o = new juce::DynamicObject();
    o->setProperty ("programs", programs);
    o->setProperty ("samples", samples);
    return jjson (env, juce::var (o));
}

// Cover art of a pack (any thread)
KAIA_JNI (jbyteArray, packArtwork) (JNIEnv* env, jclass, jstring path)
{
    juce::MemoryBlock image;
    if (! KitLoader::readPackArtwork (juce::File (str (env, path)), image) || image.getSize() == 0)
        return nullptr;
    return bytes (env, image.getData(), image.getSize());
}

KAIA_JNI (jboolean, toggleFavourite) (JNIEnv* env, jclass, jstring key)
{
    auto favs = Favourites::load();
    auto k = str (env, key);
    bool nowOn = favs.erase (k) == 0;
    if (nowOn)
        favs.insert (k);
    Favourites::save (favs);
    return nowOn;
}

//==============================================================================
// Deleting and renaming programs of an .xpn (background thread: reads, then rewrites the archive)
namespace
{
    std::atomic<float> xpnProgressValue { 0.0f };

    juce::StringArray stringList (const juce::String& json)
    {
        juce::StringArray list;
        auto parsed = juce::JSON::parse (json);     // keep the var: getArray() points into it
        if (auto* a = parsed.getArray())
            for (auto& v : *a)
                list.add (v.toString());
        return list;
    }
}

// {error, programs, previews, orphans, orphanSize, unreadable, canDeleteOrphans}
KAIA_JNI (jstring, xpnDeletePlan) (JNIEnv* env, jclass, jstring file, jstring programsJson)
{
    auto plan = XpnEditor::makePlan (juce::File (str (env, file)), stringList (str (env, programsJson)));
    auto o = new juce::DynamicObject();
    o->setProperty ("error", plan.error);
    o->setProperty ("programs", plan.programs.size());
    o->setProperty ("previews", plan.programFiles.size() - plan.programs.size());
    o->setProperty ("orphans", plan.orphanSamples.size());
    o->setProperty ("orphanSize", XpnEditor::describeSize (plan.orphanBytes));
    o->setProperty ("unreadable", plan.unreadable.size());
    o->setProperty ("canDeleteOrphans", plan.canDeleteOrphans());
    return jjson (env, juce::var (o));
}

// "" when done, else the error. The caller rescans the library (on the main thread).
KAIA_JNI (jstring, xpnDeletePrograms) (JNIEnv* env, jclass, jstring file, jstring programsJson, jboolean withOrphans)
{
    xpnProgressValue = 0.0f;
    auto plan = XpnEditor::makePlan (juce::File (str (env, file)), stringList (str (env, programsJson)));
    juce::String error;
    XpnEditor::apply (plan, withOrphans, error, [] (float f) { xpnProgressValue = f; });
    return env->NewStringUTF (error.toRawUTF8());
}

// {error, entry}: entry = the program's new path in the archive. Then programRenamed() and a rescan, on
// the main thread.
KAIA_JNI (jstring, xpnRenameProgram) (JNIEnv* env, jclass, jstring file, jstring program, jstring newName)
{
    xpnProgressValue = 0.0f;
    juce::String entry, error;
    XpnEditor::renameProgram (juce::File (str (env, file)), str (env, program), str (env, newName), entry, error,
                              [] (float f) { xpnProgressValue = f; });
    auto o = new juce::DynamicObject();
    o->setProperty ("error", error);
    o->setProperty ("entry", entry);
    return jjson (env, juce::var (o));
}

// Why a program can't have this name ("" if it can)
KAIA_JNI (jstring, programNameProblem) (JNIEnv* env, jclass, jstring name)
{
    return env->NewStringUTF (XpnEditor::nameProblem (str (env, name)).toRawUTF8());
}

// The open kit and the program list follow a renamed program (main thread)
KAIA_JNI (void, programRenamed) (JNIEnv* env, jclass, jstring file, jstring oldEntry, jstring newEntry)
{
    proc().programRenamed (juce::File (str (env, file)), str (env, oldEntry), str (env, newEntry));
}

KAIA_JNI (jfloat, xpnProgress) (JNIEnv*, jclass)   { return xpnProgressValue.load(); }

KAIA_JNI (jboolean, isAudioFile) (JNIEnv* env, jclass, jstring name)   { return isAudioFileName (str (env, name)); }
KAIA_JNI (jboolean, isProgramFile) (JNIEnv* env, jclass, jstring name) { return isProgramFileName (str (env, name)); }

//==============================================================================
#if KAIA_HOST_TEST
// Hooks for the JVM tests (Robolectric), which load a Linux build of this library
// (io.github.singularity098.kaia.engine.NativeTest in the test sources).
extern "C" JNIEXPORT void JNICALL Java_com_rmsl_juce_Java_initialiseJUCE (JNIEnv*, jclass, jobject) {}

#define KAIA_TEST_JNI(ret, name) extern "C" JNIEXPORT ret JNICALL Java_io_github_singularity098_kaia_engine_NativeTest_##name

// Delivers JUCE's pending messages (load results, change messages) on this thread
KAIA_TEST_JNI (void, pump) (JNIEnv*, jclass, jint ms)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

KAIA_TEST_JNI (jfloatArray, render) (JNIEnv* env, jclass, jint frames)
{
    std::vector<float> out ((size_t) frames * 2);
    session->audio->renderForTest (out.data(), frames);
    auto a = env->NewFloatArray ((jsize) out.size());
    env->SetFloatArrayRegion (a, 0, (jsize) out.size(), out.data());
    return a;
}
#endif
