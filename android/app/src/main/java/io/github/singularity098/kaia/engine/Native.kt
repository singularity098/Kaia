package io.github.singularity098.kaia.engine

import android.media.midi.MidiDevice

/**
 * libkaia.so: the desktop's sampler engine, MPC loaders and processor, built for Android.
 * Call from the main thread (JUCE's message thread) unless a function says otherwise.
 */
object Native {
    init {
        System.loadLibrary("kaia")
    }

    /** Loads libkaia (its JNI_OnLoad registers JUCE's com.rmsl.juce.Java.initialiseJUCE). */
    fun load() {}

    /** Events from native code (main thread): 1 = kit/state changed, 2 = library changed. */
    @Volatile var listener: ((Int) -> Unit)? = null

    @JvmStatic fun onEvent(what: Int) {
        listener?.invoke(what)
    }

    @JvmStatic external fun nativeInit(configDir: String)
    @JvmStatic external fun startAudio(): Boolean
    @JvmStatic external fun stopAudio()
    @JvmStatic external fun isAudioRunning(): Boolean
    @JvmStatic external fun setBufferBursts(bursts: Int)
    @JvmStatic external fun setAskForMMap(ask: Boolean)
    @JvmStatic external fun audioInfo(): String
    /** Latency test: microphone on/off (needs RECORD_AUDIO), its peak level since the last call */
    @JvmStatic external fun latencyStartMic(): Boolean
    @JvmStatic external fun latencyStopMic()
    @JvmStatic external fun latencyMicLevel(): Float
    /** A test beep with the next audio callback (like a pad hit); returns its number for latencyResult */
    @JvmStatic external fun latencyTap(): Int
    /** JSON: softwareMs (touch event -> speaker), totalMs (tap sound -> beep, microphone), error */
    @JvmStatic external fun latencyResult(seq: Int, eventNanos: Long): String
    @JvmStatic external fun panic()
    @JvmStatic external fun saveState(): ByteArray
    @JvmStatic external fun restoreState(data: ByteArray)

    @JvmStatic external fun kitJson(): String
    @JvmStatic external fun padJson(pad: Int): String
    @JvmStatic external fun stateJson(): String
    @JvmStatic external fun loopJson(): String
    @JvmStatic external fun modulesJson(): String
    @JvmStatic external fun templatesJson(): String
    @JvmStatic external fun keysJson(): String
    @JvmStatic external fun packImage(): ByteArray?
    @JvmStatic external fun layerOverview(pad: Int, layer: Int): FloatArray?
    @JvmStatic external fun poll(ints: IntArray, floats: FloatArray)

    @JvmStatic external fun padDown(pad: Int, velocity: Int)
    @JvmStatic external fun padUp(pad: Int)
    @JvmStatic external fun select(pad: Int, bank: Int)

    // Keys mode: the pads play the instrument (notes are MIDI notes)
    @JvmStatic external fun keyDown(note: Int, velocity: Int)
    @JvmStatic external fun keyUp(note: Int)
    @JvmStatic external fun setKeysMode(on: Boolean)
    @JvmStatic external fun editKeys(patch: String)
    @JvmStatic external fun instrumentFromPad(pad: Int)
    @JvmStatic external fun instrumentFromSample(ref: String)
    @JvmStatic external fun instrumentFromProgramPad(location: String, sourcePad: Int): Boolean
    /** A keygroup program (a drum program is refused with a status message) */
    @JvmStatic external fun instrumentProgram(location: String)
    @JvmStatic external fun clearInstrument()
    @JvmStatic external fun editPad(pad: Int, patch: String)
    /** Copies pad `source` (layers and settings) onto `target`, keeping the target's note. */
    @JvmStatic external fun clonePad(target: Int, source: Int)
    @JvmStatic external fun copyPad(pad: Int)
    @JvmStatic external fun pastePad(pad: Int)
    @JvmStatic external fun hasCopiedPad(): Boolean
    @JvmStatic external fun recents(): String
    @JvmStatic external fun addRecent(path: String)
    @JvmStatic external fun editLayer(pad: Int, layer: Int, patch: String)
    @JvmStatic external fun editKit(patch: String)
    @JvmStatic external fun enableAllPads()
    @JvmStatic external fun setPlayLoops(on: Boolean)
    @JvmStatic external fun setMasterDb(db: Float)
    @JvmStatic external fun newEmptyKit()

    @JvmStatic external fun openPack(path: String, select: String)
    @JvmStatic external fun loadProgramAt(index: Int)
    @JvmStatic external fun stepProgram(delta: Int)
    @JvmStatic external fun loadProgram(location: String)
    @JvmStatic external fun relink(folder: String)
    @JvmStatic external fun loadAudioFiles(paths: Array<String>)
    @JvmStatic external fun assignSamples(pad: Int, refs: Array<String>, mode: Int, layer: Int)
    @JvmStatic external fun importPad(pad: Int, location: String, sourcePad: Int): Boolean
    @JvmStatic external fun previewSample(ref: String)
    @JvmStatic external fun stopPreview()
    @JvmStatic external fun previewProgramPad(location: String, sourcePad: Int)
    /** Any thread. */
    @JvmStatic external fun programPads(location: String): String

    @JvmStatic external fun listPresets(): String
    @JvmStatic external fun savePreset(name: String): String
    @JvmStatic external fun loadPreset(path: String)
    @JvmStatic external fun deletePreset(path: String): Boolean

    @JvmStatic external fun startLearn(pad: Int)
    @JvmStatic external fun cancelLearn()
    @JvmStatic external fun selectModule(id: String): Boolean
    @JvmStatic external fun setZoneNotes(zone: Int, notes: IntArray)
    @JvmStatic external fun moveNoteToZone(note: Int, zone: Int)
    @JvmStatic external fun removeZoneNote(note: Int, zone: Int)
    @JvmStatic external fun resetModule()
    @JvmStatic external fun setHiHatChoke(on: Boolean)
    @JvmStatic external fun forgetLearned(pad: Int)
    @JvmStatic external fun learnNote(note: Int, pad: Int)
    @JvmStatic external fun saveCustomMap(name: String): String
    @JvmStatic external fun deleteCustomMap(name: String): Boolean

    @JvmStatic external fun editLoop(patch: String)
    @JvmStatic external fun setLoopCell(pad: Int, step: Int, velocity: Int)
    @JvmStatic external fun setLoopCellVelocity(pad: Int, step: Int, velocity: Int)
    @JvmStatic external fun setLoopPlaying(play: Boolean)
    @JvmStatic external fun applyLoopTemplate(index: Int)
    @JvmStatic external fun writeLoopMidi(pattern: Int): String
    @JvmStatic external fun beatsFolder(): String
    @JvmStatic external fun beatsJson(): String
    /** "" saved, "?" the name is taken (overwrite = false), else the error */
    @JvmStatic external fun saveLoopBeat(name: String, overwrite: Boolean): String
    @JvmStatic external fun loadLoopBeat(path: String): String
    @JvmStatic external fun deleteLoopBeat(path: String): Boolean

    /** MIDI threads. */
    @JvmStatic external fun midiIn(stream: Int, data: ByteArray, offset: Int, count: Int)
    @JvmStatic external fun openMidiOut(device: MidiDevice, port: Int): Boolean
    @JvmStatic external fun closeMidiOut()

    @JvmStatic external fun getSetting(key: String, fallback: String): String
    @JvmStatic external fun setSetting(key: String, value: String)

    @JvmStatic external fun libraryStatus(): String
    /** Replaces every library folder with this one */
    @JvmStatic external fun setLibraryRoot(path: String)
    @JvmStatic external fun addLibraryRoot(path: String)
    @JvmStatic external fun removeLibraryRoot(path: String)
    @JvmStatic external fun rescanLibrary()
    @JvmStatic external fun ensureLibraryScanned()
    @JvmStatic external fun libraryPacks(): String
    @JvmStatic external fun libraryPack(pack: Int): String
    /** Any thread. */
    @JvmStatic external fun librarySearch(query: String, favouritesOnly: Boolean, limit: Int): String
    /** Any thread. */
    @JvmStatic external fun packArtwork(path: String): ByteArray?
    @JvmStatic external fun toggleFavourite(key: String): Boolean
    /** What deleting these programs (archive entry paths, a JSON array) from an .xpn removes. Background thread. */
    @JvmStatic external fun xpnDeletePlan(file: String, programsJson: String): String
    /** Deletes them (and their orphaned samples): "" or the error. Background thread; rescan afterwards. */
    @JvmStatic external fun xpnDeletePrograms(file: String, programsJson: String, withOrphans: Boolean): String
    /** Renames a program (its archive entry path) of an .xpn: {error, entry}. Background thread; then programRenamed and a rescan. */
    @JvmStatic external fun xpnRenameProgram(file: String, program: String, newName: String): String
    /** Why a program can't have this name, or "" */
    @JvmStatic external fun programNameProblem(name: String): String
    /** The open kit and the program list follow a renamed program. */
    @JvmStatic external fun programRenamed(file: String, oldEntry: String, newEntry: String)
    /** 0..1 while xpnDeletePrograms or xpnRenameProgram rewrites the archive. Any thread. */
    @JvmStatic external fun xpnProgress(): Float
    @JvmStatic external fun isAudioFile(name: String): Boolean
    @JvmStatic external fun isProgramFile(name: String): Boolean
}
