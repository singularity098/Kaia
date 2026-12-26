package io.github.singularity098.kaia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material3.Icon
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.dp
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.LayerInfo
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.PadInfo
import io.github.singularity098.kaia.engine.noteName
import io.github.singularity098.kaia.ui.theme.Kaia
import kotlin.math.roundToInt

private val levelRange = SkewRange(-60f, 12f, -12f, 0.1f)
private val panRange = SkewRange(-1f, 1f, null, 0.01f)
private val tuneRange = SkewRange(-36f, 36f, null, 0.01f)
private val unitRange = SkewRange(0f, 1f, null, 0.01f)
private val attackRange = SkewRange(0f, 5000f, 150f, 0.1f)
private val decayRange = SkewRange(0f, 10000f, 400f, 0.1f)
private val cutoffRange = SkewRange(20f, 20000f, 1000f, 1f)
private val velRange = SkewRange(0f, 127f, null, 1f)
private val layerDbRange = SkewRange(-60f, 12f, -12f, 0.1f)
private val layerTuneRange = SkewRange(-48f, 48f, null, 0.1f)

private val triggerNames = listOf("One shot", "Note on", "Note off")
private val layerModeNames = listOf("Velocity", "Cycle", "Random")
private val envNames = listOf("Tail fade", "Decay", "AHDSR")
private val chokeNames = listOf("Off") + (1..32).map { "Group $it" }
private val filterNames = listOf("Off", "Low-pass 12 dB", "Low-pass 24 dB", "High-pass 12 dB", "High-pass 24 dB", "Band-pass 12 dB", "Band-pass 24 dB", "Notch")
private val noteNames = (0..127).map { noteName(it) }

/** The selected pad's settings and layers (the desktop's PadEditor). */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun PadEditor(modifier: Modifier = Modifier, compact: Boolean = false) {
    val c = Kaia.colors
    val state = KaiaStore.state
    val padIndex = state.selectedPad
    val pad = KaiaStore.kit.pads.getOrNull(padIndex) ?: return
    var renaming by remember { mutableStateOf(false) }
    var choosingNote by remember { mutableStateOf(false) }
    var addingLayer by remember { mutableStateOf(false) }
    var selectedLayer by remember(padIndex) { mutableIntStateOf(0) }
    fun edit(vararg p: Pair<String, Any?>) = KaiaStore.editPad(padIndex, *p)

    Column(modifier) {
        // Header: pad, name, note, mute/solo
        Row(verticalAlignment = Alignment.CenterVertically) {
            InkText(pad.label, style = Kaia.type.title)
            Spacer(Modifier.width(12.dp))
            Box(Modifier.weight(1f).clip(RoundedCornerShape(6.dp)).plainClickable { renaming = true }.padding(vertical = 6.dp)) {
                KText(pad.displayName.ifEmpty { "Empty pad" }, style = Kaia.type.body.copy(fontSize = Kaia.type.title.fontSize * 0.85f),
                      color = if (pad.displayName.isEmpty()) c.textDim else c.text)
            }
            if (!pad.isKeygroup) KButton(noteName(pad.note), { choosingNote = true }, compact = true)
            Spacer(Modifier.width(6.dp))
            KButton("M", { edit("mute" to !pad.mute) }, selected = pad.mute, compact = true)
            Spacer(Modifier.width(6.dp))
            KButton("S", { edit("solo" to !pad.solo) }, selected = pad.solo, compact = true)
        }
        if (pad.inputNotes.isNotEmpty() && (pad.inputNotes.size > 1 || pad.inputNotes[0] != pad.note)) {
            KText("Played by MIDI " + pad.inputNotes.joinToString(", ") { noteName(it) }, style = Kaia.type.small, color = c.textDim)
        }
        Spacer(Modifier.height(10.dp))

        val ahdsr = !pad.adMode
        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            val k = if (compact) 46.dp else 52.dp
            Knob("Level", pad.volumeDb.coerceAtLeast(-60f), levelRange, ::fmtDb, { edit("volumeDb" to it) }, default = 0f, size = k)
            Knob("Pan", pad.pan, panRange, ::fmtPan, { edit("pan" to it) }, default = 0f, size = k, bipolar = true)
            Knob("Tune", pad.tune, tuneRange, ::fmtSemis, { edit("tune" to it) }, default = 0f, size = k, bipolar = true)
            Knob("Vel > Level", pad.velToLevel, unitRange, ::fmtPercent, { edit("velToLevel" to it) }, default = 1f, size = k)
            Knob("Attack", pad.attack, attackRange, ::fmtMs, { edit("attack" to it) }, default = 0f, size = k)
            Knob("Hold", pad.hold, attackRange, ::fmtMs, { edit("hold" to it) }, default = 0f, size = k)
            Knob("Decay", pad.decay, decayRange, ::fmtMs, { edit("decay" to it) }, size = k)
            Knob("Sustain", pad.sustain, unitRange, ::fmtPercent, { edit("sustain" to it) }, default = 1f, enabled = ahdsr, size = k)
            Knob("Release", pad.release, decayRange, ::fmtMs, { edit("release" to it) }, enabled = ahdsr, size = k)
        }
        Spacer(Modifier.height(10.dp))
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            val w = Modifier.widthIn(min = 120.dp).width(130.dp)
            KDropdown("Trigger", triggerNames, pad.trigger, { edit("trigger" to it) }, w)
            KDropdown("Layers", layerModeNames, pad.layerMode, { edit("layerMode" to it) }, w)
            KDropdown("Envelope", envNames, pad.envMode, { edit("adMode" to (it < 2), "decayFromEnd" to (it == 0)) }, w)
            KDropdown("Choke group", chokeNames, pad.muteGroup, { edit("muteGroup" to it) }, w)
            KDropdown("Voices", listOf("Poly", "Mono"), if (pad.mono) 1 else 0, { edit("mono" to (it == 1)) }, w)
        }
        Spacer(Modifier.height(10.dp))
        Rule()
        Spacer(Modifier.height(10.dp))
        FlowRow(horizontalArrangement = Arrangement.spacedBy(10.dp), verticalArrangement = Arrangement.spacedBy(6.dp),
                itemVerticalAlignment = Alignment.CenterVertically) {
            KDropdown("Filter", filterNames, pad.filter, { edit("filter" to it) }, Modifier.width(160.dp))
            val on = pad.filter != 0
            val k = if (compact) 46.dp else 52.dp
            Knob("Cutoff", pad.cutoff.coerceIn(20f, 20000f), cutoffRange, ::fmtHz, { edit("cutoff" to it) }, default = 20000f, enabled = on, size = k)
            Knob("Resonance", pad.resonance, unitRange, ::fmtPercent, { edit("resonance" to it) }, default = 0f, enabled = on, size = k)
            Knob("Vel > Cutoff", pad.velToCutoff, unitRange, ::fmtPercent, { edit("velToCutoff" to it) }, default = 0f, enabled = on, size = k)
        }
        Spacer(Modifier.height(10.dp))
        Rule()
        Spacer(Modifier.height(6.dp))

        // Layers
        if (pad.layers.isEmpty()) {
            KText("Empty pad. Put a sample on it from the Library or Files, or add one here.", color = c.textDim, maxLines = 3,
                  modifier = Modifier.padding(vertical = 12.dp))
        } else {
            LayerHeader(compact)
            pad.layers.forEachIndexed { i, layer ->
                LayerRow(padIndex, i, layer, i == selectedLayer, compact) { selectedLayer = i }
            }
            Spacer(Modifier.height(8.dp))
            val sel = selectedLayer.coerceIn(0, pad.layers.size - 1)
            Waveform(padIndex, sel, pad.layers[sel], Modifier.fillMaxWidth().height(if (compact) 110.dp else 150.dp))
        }
        Spacer(Modifier.height(10.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            PlayButton(pad)
            Spacer(Modifier.weight(1f))
            KButton("Layer", { addingLayer = true }, icon = Icons.Default.Add, compact = true, enabled = pad.layers.size < 8)
            KButton("Clear pad", { edit("clear" to true) }, compact = true, enabled = pad.layers.isNotEmpty() || pad.name.isNotEmpty())
        }
    }

    if (renaming) TextPrompt("Rename pad ${pad.label}", pad.name, "Rename", { renaming = false }, { edit("name" to it); renaming = false })
    if (choosingNote) ChoiceDialog("MIDI note of ${pad.label}", noteNames, pad.note, { choosingNote = false }) {
        edit("note" to it); choosingNote = false
    }
    if (addingLayer) FilePickerDialog("Add samples to ${pad.label}", false, KaiaStore.filesFolder(), { addingLayer = false }) { files ->
        addingLayer = false
        if (files.isNotEmpty()) KaiaStore.assignSamples(padIndex, files.map { it.absolutePath }, mode = 1)
    }
}

/** Plays the pad while held (like the desktop's Play button). */
@Composable
fun PlayButton(pad: PadInfo) {
    val c = Kaia.colors
    Row(
        Modifier.height(40.dp).clip(RoundedCornerShape(6.dp)).background(c.panelRaised)
            .pointerInput(pad.index) {
                awaitEachGesture {
                    awaitFirstDown()
                    Native.padDown(pad.index, 110)
                    try {
                        do { val e = awaitPointerEvent() } while (e.changes.any { it.pressed })
                    } finally {
                        Native.padUp(pad.index)       // also when the gesture is cancelled
                    }
                }
            }
            .padding(horizontal = 16.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Icon(Icons.Default.PlayArrow, null, Modifier.size(20.dp), tint = c.accent)
        Spacer(Modifier.width(6.dp))
        KText("Play")
    }
}

@Composable
private fun LayerHeader(compact: Boolean) {
    val c = Kaia.colors
    val s = Kaia.type.tiny.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold)
    Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        if (compact) KText("LAYERS", Modifier.padding(start = 4.dp, end = 44.dp), style = s, color = c.textDim)
        else KText("LAYERS", Modifier.weight(1f).padding(start = 36.dp), style = s, color = c.textDim)
        for (h in listOf("VEL LO", "HI", "DB", "TUNE", "PAN")) KText(h, Modifier.width(50.dp), style = s, color = c.textDim,
                                                                     align = androidx.compose.ui.text.style.TextAlign.Center)
        Spacer(Modifier.width(80.dp))
    }
}

@Composable
private fun LayerRow(pad: Int, index: Int, layer: LayerInfo, selected: Boolean, compact: Boolean, onSelect: () -> Unit) {
    val c = Kaia.colors
    fun edit(vararg p: Pair<String, Any?>) = KaiaStore.editLayer(pad, index, *p)
    val nameColor = if (layer.missing) c.error else if (layer.enabled) c.text else c.textDim
    Column(Modifier.fillMaxWidth().padding(vertical = 1.dp).clip(RoundedCornerShape(6.dp))
        .background(if (selected) c.panelRaised else Color.Transparent).plainClickable(onSelect)) {
    // Phones: the sample's name on a line of its own, the values below
    if (compact) KText("${index + 1}  " + layer.name.ifEmpty { "(no sample)" }, Modifier.padding(start = 8.dp, top = 6.dp),
                       color = nameColor, style = Kaia.type.small)
    Row(
        Modifier.fillMaxWidth().height(40.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        KToggle("", layer.enabled, { edit("enabled" to it) })
        if (!compact) KText(layer.name.ifEmpty { "(no sample)" }, Modifier.weight(1f).padding(start = 4.dp), color = nameColor, style = Kaia.type.small)
        else Spacer(Modifier.width(4.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(2.dp)) {
            val m = Modifier.width(48.dp)
            DragValue(layer.velLow.toFloat(), velRange, { it.roundToInt().toString() }, { edit("velLow" to it.roundToInt()) }, m, 0f)
            DragValue(layer.velHigh.toFloat(), velRange, { it.roundToInt().toString() }, { edit("velHigh" to it.roundToInt()) }, m, 127f)
            DragValue(layer.gainDb, layerDbRange, { if (it <= -59.95f) "-inf" else "%.1f".format(it) }, { edit("gainDb" to it) }, m, 0f)
            DragValue(layer.tune, layerTuneRange, { "%.1f".format(it) }, { edit("tune" to it) }, m, 0f)
            DragValue(layer.pan, panRange, ::fmtPan, { edit("pan" to it) }, m, 0f)
        }
        Spacer(Modifier.width(4.dp))
        if (compact) Spacer(Modifier.weight(1f))
        KButton("Rev", { edit("reverse" to !layer.reverse) }, selected = layer.reverse, compact = true)
        SmallIcon(Icons.Default.Close, "Remove layer") { KaiaStore.editPad(pad, "removeLayer" to index) }
    }
    }
}

/** The selected layer's waveform; drag the start and end markers to trim it. */
@Composable
private fun Waveform(pad: Int, layerIndex: Int, layer: LayerInfo, modifier: Modifier) {
    val c = Kaia.colors
    var peaks by remember { mutableStateOf<FloatArray?>(null) }
    LaunchedEffect(pad, layerIndex, layer.ref) { peaks = Native.layerOverview(pad, layerIndex) }
    val frames = layer.frames.coerceAtLeast(1)
    val start = layer.start.toFloat() / frames
    val end = if (layer.end <= 0) 1f else layer.end.toFloat() / frames
    Column(modifier.clip(RoundedCornerShape(6.dp)).background(c.panel)) {
        KText(buildString {
            append(layer.name)
            if (layer.frames > 0) append("   %.1f kHz %s  %.2f s".format(layer.rate / 1000, if (layer.channels > 1) "stereo" else "mono", layer.frames / layer.rate))
            if (layer.missing) append("   missing")
        }, Modifier.padding(horizontal = 8.dp, vertical = 4.dp), style = Kaia.type.tiny, color = c.textDim)
        Canvas(
            Modifier.fillMaxWidth().weight(1f).pointerInput(pad, layerIndex, frames) {
                var dragStart = true
                detectHorizontalDragGestures(
                    onDragStart = { o ->
                        val p = o.x / size.width
                        dragStart = kotlin.math.abs(p - start) < kotlin.math.abs(p - end)
                    },
                ) { ch, _ ->
                    val p = (ch.position.x / size.width).coerceIn(0f, 1f)
                    val frame = (p * frames).toLong()
                    if (dragStart) KaiaStore.editLayer(pad, layerIndex, "start" to frame.coerceAtMost(((if (layer.end <= 0) frames else layer.end) - 64).coerceAtLeast(0)))
                    else KaiaStore.editLayer(pad, layerIndex, "end" to if (p >= 0.999f) 0L else frame.coerceAtLeast(layer.start + 64))
                }
            },
        ) {
            val p = peaks
            val mid = size.height / 2
            if (p != null && p.isNotEmpty()) {
                val w = size.width / p.size
                val brush = c.ink(size.width, size.height)
                for (i in p.indices) {
                    val h = (p[i] * mid * 0.95f).coerceAtLeast(0.5f)
                    val x = i * w
                    val inside = x / size.width in start..end
                    if (inside) drawRect(brush, Offset(x, mid - h), Size(w.coerceAtLeast(1f), h * 2))
                    else drawRect(c.textDim.copy(alpha = 0.3f), Offset(x, mid - h), Size(w.coerceAtLeast(1f), h * 2))
                }
            } else {
                drawLine(c.outline, Offset(0f, mid), Offset(size.width, mid))
            }
            drawLine(c.text, Offset(start * size.width, 0f), Offset(start * size.width, size.height), strokeWidth = 2f)
            drawLine(c.text, Offset(end * size.width - 1f, 0f), Offset(end * size.width - 1f, size.height), strokeWidth = 2f)
        }
    }
}
