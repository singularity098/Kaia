package io.github.singularity098.kaia.engine

import android.content.Context
import android.graphics.BitmapFactory
import android.os.Environment
import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import com.rmsl.juce.Java
import java.io.File

/**
 * The app's view of the native processor: Compose state refreshed from libkaia after every change
 * (the processor's change messages and our own edits), plus the per-frame values (pad activity,
 * MIDI note, loop playhead) polled once per frame while the UI is visible.
 * Main thread only.
 */
@Stable
object KaiaStore {
    lateinit var configDir: File
        private set
    private lateinit var appContext: Context
    private val main = Handler(Looper.getMainLooper())
    private var refreshPosted = false

    var kit by mutableStateOf(KitInfo())
        private set
    var state by mutableStateOf(AppState())
        private set
    var loop by mutableStateOf(LoopInfo())
        private set
    var keys by mutableStateOf(KeysInfo())
        private set
    var packImage by mutableStateOf<ImageBitmap?>(null)
        private set
    private var packImageKey = ""

    // Settings (stored in the shared settings file, like the desktop's)
    var themeIndex by mutableIntStateOf(0)
    var tintPads by mutableStateOf(false)

    /** Bumped when the library index changes (scan finished, root changed). */
    var libraryVersion by mutableIntStateOf(0)
        private set
    /** Bumped when presets or custom maps change. */
    var filesVersion by mutableIntStateOf(0)
        private set

    val live = LiveState()

    /** The frame clock for short animations (pad flashes): advances only while something moves. */
    val frameNanos = androidx.compose.runtime.mutableLongStateOf(0L)

    /** Called once per frame while the UI is visible. */
    fun onFrame(nanos: Long) {
        if (live.poll(nanos)) frameNanos.longValue = nanos
    }

    fun init(context: Context) {
        appContext = context.applicationContext
        configDir = File(appContext.filesDir, "kaia").apply { mkdirs() }
        Native.load()
        Java.initialiseJUCE(appContext)
        Native.nativeInit(configDir.absolutePath)
        Native.listener = { what ->
            if (what == 2) libraryVersion++ else scheduleRefresh()
        }
        themeIndex = themeIndexFromSettings()
        tintPads = Native.getSetting("tintPads", "0").let { it == "1" || it == "true" }
        Native.setBufferBursts(setting("bufferBursts", "2").toIntOrNull() ?: 2)
        Native.setAskForMMap(setting("askForMMap", "0") == "1")
        restoreSession()
        refreshAll()
    }

    // --- Session: the processor's state saved like a DAW project, restored at the next start ---
    private val sessionFile get() = File(configDir, "session.kaiastate")

    /** The last session is still being loaded: what the processor holds isn't worth saving yet */
    private var restoring = false

    fun saveSession() {
        if (restoring) return          // it would replace the saved session with a half-loaded one
        runCatching {
            val tmp = File(configDir, "session.kaiastate.tmp")
            tmp.writeBytes(Native.saveState())
            tmp.renameTo(sessionFile)
        }
    }

    /** On a background thread, as hosts do: it decodes the samples before returning. */
    private fun restoreSession() {
        val f = sessionFile
        if (!f.isFile) return
        val data = runCatching { f.readBytes() }.getOrNull() ?: return
        restoring = true
        Thread({
            runCatching { Native.restoreState(data) }
            main.post { restoring = false }        // after the restored kit, which JUCE posted before returning
        }, "Kaia restore").start()
    }

    // --- Refresh ---
    private fun scheduleRefresh() {
        if (refreshPosted) return
        refreshPosted = true
        main.post { refreshPosted = false; refreshAll() }
    }

    fun refreshAll() {
        // The app has no pad on/off switches (they filter an e-drum kit's MIDI on the desktop): a
        // session saved by an earlier version may still have pads off, which would leave them silent.
        if (Json.obj(Native.stateJson()).optBoolean("anyPadDisabled")) Native.enableAllPads()
        kit = KitInfo.from(Json.obj(Native.kitJson()))
        refreshState()
        refreshLoop()
        refreshKeys()
    }

    fun refreshKeys() {
        keys = KeysInfo.from(Json.obj(Native.keysJson()))
    }

    fun refreshState() {
        val s = AppState.from(Json.obj(Native.stateJson()))
        state = s
        val key = s.packFile + "|" + s.pack.imageSize
        if (key != packImageKey) {
            packImageKey = key
            packImage = Native.packImage()?.let { b -> BitmapFactory.decodeByteArray(b, 0, b.size)?.asImageBitmap() }
        }
    }

    fun refreshLoop() {
        loop = LoopInfo.from(Json.obj(Native.loopJson()))
    }

    private fun refreshPad(index: Int) {
        if (index !in kit.pads.indices) return
        val pad = PadInfo.from(Json.obj(Native.padJson(index)))
        kit = kit.copy(pads = kit.pads.toMutableList().also { it[index] = pad })
    }

    // --- Pads ---
    fun selectPad(index: Int) {
        if (index == state.selectedPad) return
        Native.select(index, -1)
        state = state.copy(selectedPad = index)
    }

    fun selectBank(bank: Int) {
        Native.select(-1, bank)
        state = state.copy(selectedBank = bank)
    }

    fun editPad(index: Int, vararg patch: Pair<String, Any?>) {
        Native.editPad(index, Json.patch(*patch))
        refreshPad(index)
    }

    fun clonePad(target: Int, source: Int) {
        Native.clonePad(target, source)
        refreshPad(target)
    }

    /** Copy pad / Paste pad: the copy outlives kit loads; a pad pasted into another kit loads its samples first. */
    fun copyPad(pad: Int) = Native.copyPad(pad)
    fun hasCopiedPad() = Native.hasCopiedPad()
    fun pastePad(target: Int) {
        Native.pastePad(target)
        refreshPad(target)
    }

    fun editLayer(pad: Int, layer: Int, vararg patch: Pair<String, Any?>) {
        Native.editLayer(pad, layer, Json.patch(*patch))
        refreshPad(pad)
    }

    fun editKit(vararg patch: Pair<String, Any?>) {
        Native.editKit(Json.patch(*patch))
        kit = KitInfo.from(Json.obj(Native.kitJson()))
    }

    fun assignSamples(pad: Int, refs: List<String>, mode: Int = 0, layer: Int = 0) {
        Native.assignSamples(pad, refs.toTypedArray(), mode, layer)
        refreshAll()
    }

    fun importPad(pad: Int, location: String, sourcePad: Int) {
        Native.importPad(pad, location, sourcePad)
        refreshAll()
    }

    // --- Programs, packs, presets ---
    fun openPack(path: String, select: String = "") = Native.openPack(path, select)

    /** Opens a program, expansion or folder picked in the Files tab, and remembers it under Recent. */
    fun openFile(path: String) {
        Native.addRecent(path)
        Native.openPack(path, "")
    }

    /** Recently opened programs, expansions and folders, newest first (shared with the desktop's Open > Recent). */
    fun recents(): List<String> = Native.recents().lines().filter { it.isNotEmpty() }
    fun loadProgramAt(index: Int) = Native.loadProgramAt(index)
    fun stepProgram(delta: Int) = Native.stepProgram(delta)
    fun loadPreset(path: String) = Native.loadPreset(path)
    fun newEmptyKit() { Native.newEmptyKit(); refreshAll() }
    fun relink(folder: String) = Native.relink(folder)

    fun savePreset(name: String): String {
        val error = Native.savePreset(name)
        filesVersion++
        refreshState()
        return error
    }

    fun deletePreset(path: String) { Native.deletePreset(path); filesVersion++ }
    fun presets(): List<PresetInfo> = Json.presets(Native.listPresets())

    // --- Settings ---
    fun setting(key: String, fallback: String): String = Native.getSetting(key, fallback)
    fun setSetting(key: String, value: String) = Native.setSetting(key, value)

    private fun themeIndexFromSettings(): Int {
        val name = Native.getSetting("theme", "Default")
        return io.github.singularity098.kaia.ui.theme.themeDefs.indexOfFirst { it.name == name }.coerceAtLeast(0)
    }

    fun setTheme(index: Int) {
        themeIndex = index
        Native.setSetting("theme", io.github.singularity098.kaia.ui.theme.themeDefs[index].name)
    }

    fun setTint(on: Boolean) {
        tintPads = on
        Native.setSetting("tintPads", if (on) "1" else "0")
    }

    fun setMasterDb(db: Float) {
        Native.setMasterDb(db)
        state = state.copy(masterDb = db)
    }

    fun setPlayLoops(on: Boolean) { Native.setPlayLoops(on); refreshAll() }

    // --- Triggers ---
    fun triggers(block: () -> Unit) { block(); refreshAll(); filesVersion++ }
    fun modules(): List<DrumModuleInfo> = Json.modules(Native.modulesJson())

    // --- Loop ---
    fun editLoop(vararg patch: Pair<String, Any?>) { Native.editLoop(Json.patch(*patch)); refreshLoop() }
    fun setLoopCell(pad: Int, step: Int, velocity: Int) { Native.setLoopCell(pad, step, velocity); refreshLoop() }
    fun setLoopCellVelocity(pad: Int, step: Int, velocity: Int) { Native.setLoopCellVelocity(pad, step, velocity); refreshLoop() }
    fun setLoopPlaying(play: Boolean) = Native.setLoopPlaying(play)
    fun applyLoopTemplate(index: Int) { Native.applyLoopTemplate(index); refreshLoop() }
    fun templates(): List<TemplateInfo> = Json.templates(Native.templatesJson())
    /** My beats: listed from the folder every time (Syncthing may have brought new ones) */
    fun beats(): List<BeatInfo> = Json.beats(Native.beatsJson())
    fun loadBeat(beat: BeatInfo): String = Native.loadLoopBeat(beat.path).also { refreshLoop() }
    fun beatsFolder(): String = Native.beatsFolder()
    /** "" = Kaia's own folder (files/kaia/beats) */
    fun setBeatsFolder(path: String) = setSetting("beatsFolder", path)

    // --- Keys mode ---
    fun setKeysMode(on: Boolean) { Native.setKeysMode(on); refreshKeys() }
    fun editKeys(vararg patch: Pair<String, Any?>) { Native.editKeys(Json.patch(*patch)); refreshKeys() }
    /** The instrument loads in the background (refreshed by the change message); Keys mode turns on */
    fun instrumentFromPad(pad: Int) { Native.instrumentFromPad(pad); setKeysMode(true) }
    fun instrumentFromSample(ref: String) { Native.instrumentFromSample(ref); setKeysMode(true) }
    fun instrumentFromProgramPad(location: String, pad: Int) { if (Native.instrumentFromProgramPad(location, pad)) setKeysMode(true) }
    fun instrumentProgram(location: String) { Native.instrumentProgram(location); setKeysMode(true) }
    fun clearInstrument() { Native.clearInstrument(); refreshKeys() }

    // --- Library ---
    fun libraryStatus(): LibraryStatus = Json.libraryStatus(Native.libraryStatus())
    fun libraryPacks(): List<LibraryPackInfo> = Json.libraryPacks(Native.libraryPacks())

    fun defaultLibraryFolder(): File {
        val ext = Environment.getExternalStorageDirectory()
        return listOf("MPC", "Expansions", "Samples", "Music").map { File(ext, it) }.firstOrNull { it.isDirectory } ?: ext
    }

    fun filesFolder(): String =
        setting("filesFolder", "").ifEmpty { Environment.getExternalStorageDirectory().absolutePath }
}

/** Values that change while sound plays: read every frame, cheap to compare. */
@Stable
class LiveState {
    private val ints = IntArray(8 + 256 + 256)
    private val floats = FloatArray(4)

    var voices by mutableIntStateOf(0); private set
    var lastNote by mutableIntStateOf(-1); private set
    var lastNoteSeq by mutableIntStateOf(0); private set
    var lastVelocity by mutableIntStateOf(0); private set
    var playingPattern by mutableIntStateOf(-1); private set
    var soundingPreview by mutableIntStateOf(0); private set
    var loading by mutableStateOf(false); private set
    var loopPlaying by mutableStateOf(false); private set
    var loopPosition by mutableFloatStateOf(0f); private set
    var loopTempo by mutableFloatStateOf(120f); private set
    var loadProgress by mutableFloatStateOf(0f); private set
    /** Per pad: voices sounding / hits so far (the pad flashes when its hit count changes). */
    val padVoices = Array(128) { mutableIntStateOf(0) }
    val padHits = Array(128) { mutableIntStateOf(0) }
    /** Keys mode, per MIDI note: instrument voices sounding / notes played */
    val keyVoices = Array(128) { mutableIntStateOf(0) }
    val keyHits = Array(128) { mutableIntStateOf(0) }

    private var lastActivity = 0L

    /** Returns true while pads are animating (a hit in the last moments). */
    fun poll(nanos: Long): Boolean {
        Native.poll(ints, floats)
        voices = ints[0]
        val note = ints[1]
        if (note != 0) { lastNote = note and 0x7f; lastNoteSeq = note ushr 8 }
        lastVelocity = ints[2]
        playingPattern = ints[3]
        soundingPreview = ints[4]
        loading = ints[5] != 0
        loopPlaying = ints[7] != 0
        for (p in 0 until 128) {
            val v = ints[8 + p]
            if (padVoices[p].intValue != v) padVoices[p].intValue = v
            val h = ints[136 + p]
            if (padHits[p].intValue != h) { padHits[p].intValue = h; lastActivity = nanos }
            val kv = ints[264 + p]
            if (keyVoices[p].intValue != kv) keyVoices[p].intValue = kv
            val kh = ints[392 + p]
            if (keyHits[p].intValue != kh) { keyHits[p].intValue = kh; lastActivity = nanos }
        }
        loopPosition = floats[0]
        loopTempo = floats[1]
        loadProgress = floats[2]
        return nanos - lastActivity < 400_000_000L
    }
}
