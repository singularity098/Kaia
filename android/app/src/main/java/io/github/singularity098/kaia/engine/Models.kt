package io.github.singularity098.kaia.engine

import androidx.compose.runtime.Immutable
import org.json.JSONArray
import org.json.JSONObject

// Kotlin mirrors of the native model (Source/Model/Kit.h, Loop.h, TriggerMap.h), parsed from the
// JSON that libkaia sends. Immutable: Compose skips what didn't change.

private fun JSONArray?.ints(): List<Int> =
    if (this == null) emptyList() else List(length()) { getInt(it) }

private fun JSONArray?.strings(): List<String> =
    if (this == null) emptyList() else List(length()) { getString(it) }

private inline fun <T> JSONArray?.objects(f: (JSONObject) -> T): List<T> =
    if (this == null) emptyList() else List(length()) { f(getJSONObject(it)) }

@Immutable
data class LayerInfo(
    val name: String, val ref: String, val enabled: Boolean,
    val gainDb: Float, val pan: Float, val tune: Float,
    val velLow: Int, val velHigh: Int,
    val start: Long, val end: Long, val reverse: Boolean, val loop: Boolean,
    val missing: Boolean, val frames: Long, val rate: Double, val channels: Int,
) {
    val hasSample get() = ref.isNotEmpty()
    companion object {
        fun from(o: JSONObject) = LayerInfo(
            o.optString("name"), o.optString("ref"), o.optBoolean("enabled", true),
            o.optDouble("gainDb").toFloat(), o.optDouble("pan").toFloat(), o.optDouble("tune").toFloat(),
            o.optInt("velLow"), o.optInt("velHigh", 127),
            o.optLong("start"), o.optLong("end"), o.optBoolean("reverse"), o.optBoolean("loop"),
            o.optBoolean("missing"), o.optLong("frames"), o.optDouble("rate", 44100.0), o.optInt("channels", 1),
        )
    }
}

@Immutable
data class PadInfo(
    val index: Int, val label: String, val name: String,
    val note: Int, val noteLow: Int, val noteHigh: Int, val keyTrack: Boolean,
    val layerMode: Int, val trigger: Int,
    val volumeDb: Float, val pan: Float, val tune: Float, val velToLevel: Float,
    val adMode: Boolean, val decayFromEnd: Boolean,
    val attack: Float, val hold: Float, val decay: Float, val sustain: Float, val release: Float,
    val filter: Int, val cutoff: Float, val resonance: Float, val velToCutoff: Float,
    val muteGroup: Int, val muteTargets: List<Int>, val simultTargets: List<Int>,
    val mono: Boolean, val polyphony: Int, val output: Int, val mute: Boolean, val solo: Boolean,
    val disabled: Boolean, val inputNotes: List<Int>, val layers: List<LayerInfo>,
) {
    val isKeygroup get() = noteLow >= 0
    val hasSample get() = layers.any { it.hasSample && it.enabled }
    val anyMissing get() = layers.any { it.missing }
    /** The pad's caption: its name, else its first sample's. */
    val displayName: String get() = name.ifEmpty { layers.firstOrNull { it.hasSample }?.name ?: "" }
    /** 0 Tail fade, 1 Decay, 2 AHDSR (the desktop's "Envelope" box) */
    val envMode get() = if (!adMode) 2 else if (decayFromEnd) 0 else 1
    val auditionNote get() = if (isKeygroup) 60.coerceIn(noteLow, noteHigh) else note

    companion object {
        fun from(o: JSONObject) = PadInfo(
            o.optInt("index"), o.optString("label"), o.optString("name"),
            o.optInt("note", -1), o.optInt("noteLow", -1), o.optInt("noteHigh", -1), o.optBoolean("keyTrack"),
            o.optInt("layerMode"), o.optInt("trigger"),
            o.optDouble("volumeDb").toFloat(), o.optDouble("pan").toFloat(), o.optDouble("tune").toFloat(),
            o.optDouble("velToLevel", 1.0).toFloat(),
            o.optBoolean("adMode", true), o.optBoolean("decayFromEnd", true),
            o.optDouble("attack").toFloat(), o.optDouble("hold").toFloat(), o.optDouble("decay").toFloat(),
            o.optDouble("sustain", 1.0).toFloat(), o.optDouble("release").toFloat(),
            o.optInt("filter"), o.optDouble("cutoff", 20000.0).toFloat(), o.optDouble("resonance").toFloat(),
            o.optDouble("velToCutoff").toFloat(),
            o.optInt("muteGroup"), o.optJSONArray("muteTargets").ints(), o.optJSONArray("simultTargets").ints(),
            o.optBoolean("mono"), o.optInt("polyphony"), o.optInt("output"), o.optBoolean("mute"), o.optBoolean("solo"),
            o.optBoolean("disabled"), o.optJSONArray("inputNotes").ints(),
            o.optJSONArray("layers").objects { LayerInfo.from(it) },
        )
    }
}

@Immutable
data class KitInfo(
    val name: String = "", val sourcePath: String = "", val format: String = "", val keygroup: Boolean = false,
    val volumeDb: Float = 0f, val tune: Float = 0f, val samples: Int = 0, val missing: Int = 0,
    val pads: List<PadInfo> = emptyList(), val outNotes: List<Int> = emptyList(),
) {
    companion object {
        fun from(o: JSONObject) = KitInfo(
            o.optString("name"), o.optString("sourcePath"), o.optString("format"), o.optBoolean("keygroup"),
            o.optDouble("volumeDb").toFloat(), o.optDouble("tune").toFloat(), o.optInt("samples"), o.optInt("missing"),
            o.optJSONArray("pads").objects { PadInfo.from(it) }, o.optJSONArray("outNotes").ints(),
        )
    }
}

@Immutable
data class ProgramEntry(val name: String, val folder: String, val archive: Boolean, val location: String)

@Immutable
data class PackSummary(
    val title: String = "", val manufacturer: String = "", val description: String = "",
    val isProtected: Boolean = false, val imageSize: Int = 0,
)

@Immutable
data class ZoneInfo(val name: String, val pad: Int, val notes: List<Int>)

@Immutable
data class TriggerMapInfo(
    val moduleId: String = "", val moduleName: String = "", val hiHatChoke: Boolean = true,
    val edited: Boolean = false, val custom: Boolean = false,
    val zones: List<ZoneInfo> = emptyList(), val learned: List<Pair<Int, Int>> = emptyList(),
) {
    val usesModule get() = moduleId.isNotEmpty()
    companion object {
        fun from(o: JSONObject?) = if (o == null) TriggerMapInfo() else TriggerMapInfo(
            o.optString("moduleId"), o.optString("moduleName"), o.optBoolean("hiHatChoke", true),
            o.optBoolean("edited"), o.optBoolean("custom"),
            o.optJSONArray("zones").objects { ZoneInfo(it.optString("name"), it.optInt("pad"), it.optJSONArray("notes").ints()) },
            o.optJSONArray("learned")?.let { a -> List(a.length()) { a.getJSONArray(it).let { p -> p.getInt(0) to p.getInt(1) } } } ?: emptyList(),
        )
    }
}

@Immutable
data class AppState(
    val status: String = "", val statusError: Boolean = false, val warnings: List<String> = emptyList(),
    val loading: Boolean = false, val selectedPad: Int = 0, val selectedBank: Int = 0,
    val anyPadDisabled: Boolean = false, val playLoops: Boolean = false, val masterDb: Float = 0f, val learnPad: Int = -1,
    val packFile: String = "", val pack: PackSummary = PackSummary(),
    val programs: List<ProgramEntry> = emptyList(), val currentProgram: Int = -1,
    val triggers: TriggerMapInfo = TriggerMapInfo(),
) {
    companion object {
        fun from(o: JSONObject) = AppState(
            o.optString("status"), o.optBoolean("statusError"), o.optJSONArray("warnings").strings(),
            o.optBoolean("loading"), o.optInt("selectedPad"), o.optInt("selectedBank"),
            o.optBoolean("anyPadDisabled"), o.optBoolean("playLoops"), o.optDouble("masterDb").toFloat(), o.optInt("learnPad", -1),
            o.optString("packFile"),
            o.optJSONObject("pack")?.let {
                PackSummary(it.optString("title"), it.optString("manufacturer"), it.optString("description"),
                            it.optBoolean("protected"), it.optInt("imageSize"))
            } ?: PackSummary(),
            o.optJSONArray("programs").objects {
                ProgramEntry(it.optString("name"), it.optString("folder"), it.optBoolean("archive"), it.optString("location"))
            },
            o.optInt("currentProgram", -1),
            TriggerMapInfo.from(o.optJSONObject("triggerMap")),
        )
    }
}

/** One pattern: hits as flat (tick, pad, velocity) triples. */
@Immutable
data class PatternInfo(val bars: Int, val hits: IntArray) {
    val isEmpty get() = hits.isEmpty()
    override fun equals(other: Any?) = other is PatternInfo && bars == other.bars && hits.contentEquals(other.hits)
    override fun hashCode() = bars * 31 + hits.contentHashCode()
}

/** Keys mode (Source/Model/Keys.h): the pads play the instrument in a key and scale. */
@Immutable
data class KeysInfo(
    val mode: Boolean = false, val root: Int = 0, val scale: Int = 2, val octave: Int = 3,
    val minOctave: Int = -2, val maxOctave: Int = 8, val midiChannel: Int = 0, val volumeDb: Float = 0f,
    val ringOut: Boolean = false, val instrument: String = "", val scales: List<String> = emptyList(),
    /** per pad slot (pad 1 first): MIDI note (-1 none), scale degree (0 none), is a root */
    val notes: List<Int> = List(16) { -1 }, val degrees: List<Int> = List(16) { 0 }, val roots: List<Boolean> = List(16) { false },
) {
    val hasInstrument get() = instrument.isNotEmpty()
    companion object {
        fun from(o: JSONObject) = KeysInfo(
            o.optBoolean("mode"), o.optInt("root"), o.optInt("scale", 2), o.optInt("octave", 3),
            o.optInt("minOctave", -2), o.optInt("maxOctave", 8), o.optInt("midiChannel"), o.optDouble("volumeDb", 0.0).toFloat(),
            o.optBoolean("ringOut"), o.optString("instrument"), o.optJSONArray("scales").strings(),
            o.optJSONArray("notes").ints(), o.optJSONArray("degrees").ints(),
            o.optJSONArray("roots").let { a -> if (a == null) List(16) { false } else List(a.length()) { a.getBoolean(it) } },
        )
    }
}

val keyNames = listOf("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B")

@Immutable
data class LoopInfo(
    val numerator: Int = 4, val denominator: Int = 4, val grid: Int = 2, val gridTicks: Int = 12,
    val syncToHost: Boolean = false, val bpm: Double = 120.0, val swing: Int = 50, val swingUnit: Int = 2,
    val output: Int = 0, val current: Int = 0, val ticksPerBar: Int = 192, val stepsPerBeat: Int = 4,
    val patterns: List<PatternInfo> = List(8) { PatternInfo(1, IntArray(0)) },
) {
    val pattern get() = patterns[current]
    val lengthTicks get() = ticksPerBar * pattern.bars
    val numSteps get() = (lengthTicks + gridTicks - 1) / gridTicks

    /** Velocity of the first hit inside a cell (0 = none), like `Loop::cellVelocity`. */
    fun cellVelocity(pad: Int, step: Int): Int {
        val start = step * gridTicks
        val end = start + gridTicks
        val h = pattern.hits
        var i = 0
        while (i < h.size) {
            if (h[i + 1] == pad && h[i] >= start && h[i] < end) return h[i + 2]
            i += 3
        }
        return 0
    }

    fun cellOffGrid(pad: Int, step: Int): Boolean {
        val start = step * gridTicks
        val h = pattern.hits
        var i = 0
        while (i < h.size) {
            if (h[i + 1] == pad && h[i] >= start && h[i] < start + gridTicks) return h[i] != start
            i += 3
        }
        return false
    }

    fun padHasHits(pad: Int): Boolean {
        val h = pattern.hits
        var i = 1
        while (i < h.size) { if (h[i] == pad) return true; i += 3 }
        return false
    }

    companion object {
        fun from(o: JSONObject) = LoopInfo(
            o.optInt("numerator", 4), o.optInt("denominator", 4), o.optInt("grid", 2), o.optInt("gridTicks", 12),
            o.optBoolean("syncToHost"), o.optDouble("bpm", 120.0), o.optInt("swing", 50), o.optInt("swingUnit", 2),
            o.optInt("output"), o.optInt("current"), o.optInt("ticksPerBar", 192), o.optInt("stepsPerBeat", 4),
            o.optJSONArray("patterns").objects { PatternInfo(it.optInt("bars", 1), it.optJSONArray("hits").ints().toIntArray()) },
        )

        /** LoopGrid ids (Loop.h) in menu order, with names */
        val grids = listOf(3 to "1/4T", 0 to "1/4", 4 to "1/8T", 1 to "1/8", 5 to "1/16T", 2 to "1/16", 7 to "1/32T", 6 to "1/32")
        fun gridName(id: Int) = grids.firstOrNull { it.first == id }?.second ?: "?"
    }
}

@Immutable
data class DrumModuleInfo(val id: String, val name: String, val brand: String, val custom: Boolean)

@Immutable
data class TemplateInfo(val index: Int, val name: String, val style: String, val signature: String)

/** A saved beat ("My beats"); group = its subfolder, empty at the top */
@Immutable
data class BeatInfo(val name: String, val group: String, val path: String)

@Immutable
data class PresetInfo(val name: String, val path: String)

@Immutable
data class LibraryStatus(
    val root: String = "", val scanning: Boolean = false, val status: String = "",
    val packs: Int = 0, val programs: Int = 0, val samples: Int = 0,
    /** every library folder (root is the first) */
    val roots: List<String> = emptyList(),
)

@Immutable
data class LibraryPackInfo(
    val index: Int, val title: String, val path: String, val file: String,
    val archive: Boolean, val isProtected: Boolean, val programs: Int, val samples: Int,
)

@Immutable
data class LibraryItem(
    val pack: Int, val item: Int, val name: String, val folder: String, val ref: String,
    val key: String, val fav: Boolean, val preview: String, val packTitle: String,
    /** Path inside the pack (archive entry for .xpn files) */
    val path: String = "",
) {
    companion object {
        fun from(o: JSONObject) = LibraryItem(
            o.optInt("pack"), o.optInt("item"), o.optString("name"), o.optString("folder"), o.optString("ref"),
            o.optString("key"), o.optBoolean("fav"), o.optString("preview"), o.optString("packTitle"), o.optString("path"),
        )
        /** Without repeats: a zip may hold two entries of one name, and lists need unique keys */
        fun list(a: JSONArray?) = a.objects { from(it) }.distinctBy { it.ref }
    }
}

@Immutable
data class ProgramPadInfo(val index: Int, val label: String, val name: String, val layers: Int)

object Json {
    fun array(s: String) = JSONArray(s)
    fun obj(s: String) = JSONObject(s)
    fun patch(vararg pairs: Pair<String, Any?>): String {
        val o = JSONObject()
        for ((k, v) in pairs) o.put(k, when (v) {
            is List<*> -> JSONArray(v)
            is IntArray -> JSONArray(v.toList())
            null -> JSONObject.NULL
            else -> v
        })
        return o.toString()
    }
    fun modules(s: String) = JSONArray(s).objects { DrumModuleInfo(it.optString("id"), it.optString("name"), it.optString("brand"), it.optBoolean("custom")) }
    fun templates(s: String) = JSONArray(s).let { a -> List(a.length()) { i -> a.getJSONObject(i).let { TemplateInfo(i, it.optString("name"), it.optString("style"), it.optString("signature")) } } }
    fun beats(s: String) = JSONArray(s).objects { BeatInfo(it.optString("name"), it.optString("group"), it.optString("path")) }
    fun presets(s: String) = JSONArray(s).objects { PresetInfo(it.optString("name"), it.optString("path")) }
    fun libraryPacks(s: String) = JSONArray(s).let { a -> List(a.length()) { i -> a.getJSONObject(i).let {
        LibraryPackInfo(i, it.optString("title"), it.optString("path"), it.optString("file"), it.optBoolean("archive"),
                        it.optBoolean("protected"), it.optInt("programs"), it.optInt("samples")) } } }
    fun libraryStatus(s: String) = JSONObject(s).let {
        LibraryStatus(it.optString("root"), it.optBoolean("scanning"), it.optString("status"),
                      it.optInt("packs"), it.optInt("programs"), it.optInt("samples"), it.optJSONArray("roots").strings())
    }
    fun programPads(s: String) = JSONArray(s).objects { ProgramPadInfo(it.optInt("index"), it.optString("label"), it.optString("name"), it.optInt("layers")) }
}

/** "A01" .. "H16" */
fun padLabel(index: Int) = "${'A' + index / 16}${(index % 16 + 1).toString().padStart(2, '0')}"

private val noteNames = arrayOf("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B")
/** "C#1" (MPC convention: C3 = 60, like the desktop's noteName without the number) */
fun noteShort(note: Int) = if (note < 0) "-" else noteNames[note % 12] + (note / 12 - 2)
fun noteName(note: Int) = if (note < 0) "None" else "${noteShort(note)} ($note)"
