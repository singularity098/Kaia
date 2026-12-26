package io.github.singularity098.kaia.ui

import android.annotation.SuppressLint
import android.view.MotionEvent
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInteropFilter
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.min
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.KeysInfo
import io.github.singularity098.kaia.engine.PadInfo
import io.github.singularity098.kaia.engine.keyNames
import io.github.singularity098.kaia.engine.noteShort
import io.github.singularity098.kaia.ui.theme.Kaia
import kotlin.math.roundToInt

/**
 * Bank buttons A-H, the Keys button and the pad menu button (the selected pad's menu: pads have no
 * long press, as a held pad may be sustaining a note); in Keys mode the keys bar instead of the banks
 */
@Composable
fun BankBar(modifier: Modifier = Modifier) {
    val state = KaiaStore.state
    val kit = KaiaStore.kit
    val keys = KaiaStore.keys
    val numBanks = ((kit.pads.size + 15) / 16).coerceIn(1, 8)
    if (keys.mode) {
        KeysBar(modifier)
        return
    }
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
        // The banks share what Keys and the menu button leave; each is at least kMinBankWidth wide,
        // and when eight of those don't fit they scroll sideways (Keys and the menu always show).
        BoxWithConstraints(Modifier.weight(1f)) {
            val gap = 6.dp
            val fitted = (maxWidth - gap * 7) / 8
            val bankWidth = if (fitted > kMinBankWidth) fitted else kMinBankWidth
            val scroll = rememberScrollState()
            val density = LocalDensity.current
            LaunchedEffect(state.selectedBank, bankWidth, maxWidth) {
                // keep the selected bank in view
                with(density) {
                    val left = ((bankWidth + gap) * state.selectedBank).roundToPx()
                    val right = left + bankWidth.roundToPx()
                    val view = maxWidth.roundToPx()
                    if (left < scroll.value) scroll.animateScrollTo(left)
                    else if (right > scroll.value + view) scroll.animateScrollTo(right - view)
                }
            }
            Row(Modifier.horizontalScroll(scroll), horizontalArrangement = Arrangement.spacedBy(gap)) {
                for (b in 0 until 8) {
                    KButton(('A' + b).toString(), { KaiaStore.selectBank(b) }, Modifier.width(bankWidth),
                            selected = state.selectedBank == b, compact = true, enabled = b < numBanks)
                }
            }
        }
        KButton("Keys", { KaiaStore.setKeysMode(true) }, compact = true)
        KButton("", { if (state.selectedPad in kit.pads.indices) PadMenu.open(state.selectedPad) }, compact = true,
                icon = Icons.Default.MoreVert, enabled = state.selectedPad in kit.pads.indices)
    }
}

/** The narrowest a bank button gets before the banks scroll: room for its letter */
private val kMinBankWidth = 44.dp

/**
 * Keys mode's bar: the instrument (tap for its menu), key, scale, octave, and Keys to go back to the
 * drum pads. On narrow screens in two rows.
 */
@Composable
private fun KeysBar(modifier: Modifier) {
    val keys = KaiaStore.keys
    val c = Kaia.colors
    BoxWithConstraints(modifier) {
        val narrow = maxWidth < 520.dp
        @Composable fun sound(m: Modifier) =
            KButton(keys.instrument.ifEmpty { "Choose sound…" }, { KeysMenu.open = true }, m, compact = true)
        @Composable fun keyAndScale(m: Modifier) = Row(m, horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
            KDropdown("", keyNames, keys.root, { KaiaStore.editKeys("root" to it) }, Modifier.width(72.dp))
            KDropdown("", keys.scales, keys.scale, { KaiaStore.editKeys("scale" to it) }, Modifier.weight(1f))
            KButton("-", { KaiaStore.editKeys("octave" to keys.octave - 1) }, compact = true, enabled = keys.octave > keys.minOctave)
            KText("Oct ${keys.octave}", style = Kaia.type.small, color = c.text)
            KButton("+", { KaiaStore.editKeys("octave" to keys.octave + 1) }, compact = true, enabled = keys.octave < keys.maxOctave)
        }
        val back = @Composable { KButton("Keys", { KaiaStore.setKeysMode(false) }, selected = true, compact = true) }
        if (narrow) {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) { sound(Modifier.weight(1f)); back() }
                keyAndScale(Modifier.fillMaxWidth())
            }
        } else {
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
                sound(Modifier.weight(0.4f))
                keyAndScale(Modifier.weight(0.6f))
                back()
            }
        }
    }
}

/**
 * The 4x4 pads of the shown bank, MPC layout (pad 1 bottom left). No row switches here: the
 * desktop's are for filtering an e-drum kit's MIDI, which a phone doesn't need, so the pads take
 * the whole space (and fill it: on a tall screen they are taller than wide).
 * Touches are handled for the whole grid at once: every finger plays its pad on touch-down, at a
 * velocity from where it lands (top = hardest), and dispatch is unbuffered so a hit doesn't wait
 * for the next frame. Sliding a finger onto other pads plays each pad it enters (and releases the
 * one it left), at the velocity the finger landed with. There is no long press (a held pad may be
 * sustaining a note): the pad menu is the bank bar's menu button, Keys mode's is the sound button.
 */
@OptIn(ExperimentalComposeUiApi::class)
@SuppressLint("ClickableViewAccessibility")
@Composable
fun PadGrid(modifier: Modifier = Modifier) {
    val kit = KaiaStore.kit
    val state = KaiaStore.state
    val view = LocalView.current
    val bank = state.selectedBank
    var gridSize by remember { mutableStateOf(IntSize.Zero) }
    val touch = remember { TouchTracker() }
    DisposableEffect(touch) { onDispose { touch.stopAll() } }     // the tab may change while a pad is held
    val fixedVelocity = remember { KaiaStore.setting("touchVelocity", "position") == "full" }
    val keys = KaiaStore.keys

    BoxWithConstraints(modifier) {
        val gap = 8.dp
        // square pads where the space is wide; up to 1.5 times as tall as wide where it's tall
        val cellW: Dp = (maxWidth - gap * 3) / 4
        val cellH: Dp = min((maxHeight - gap * 3) / 4, cellW * 1.5f)
        val w = if (cellH < cellW) cellH else cellW
        Box(
            Modifier.align(Alignment.TopCenter).size(w * 4 + gap * 3, cellH * 4 + gap * 3)
                .onSizeChanged { gridSize = it }
                .pointerInteropFilter { e ->
                    if (keys.mode)
                        touch.handle(e, gridSize, 0, 16, fixedVelocity, keys.notes) { view.requestUnbufferedDispatch(e) }
                    else
                        touch.handle(e, gridSize, bank, kit.pads.size, fixedVelocity, null) { view.requestUnbufferedDispatch(e) }
                    true
                },
        ) {
            Column(Modifier.fillMaxSize(), verticalArrangement = Arrangement.spacedBy(gap)) {
                for (row in 3 downTo 0) {
                    Row(Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(gap)) {
                        for (col in 0 until 4) {
                            if (keys.mode) {
                                KeyCell(keys, row * 4 + col, Modifier.weight(1f).fillMaxSize())
                                continue
                            }
                            val index = bank * 16 + row * 4 + col
                            val pad = kit.pads.getOrNull(index)
                            PadCell(pad, index, index == state.selectedPad, state.learnPad == index, Modifier.weight(1f).fillMaxSize())
                        }
                    }
                }
            }
        }
    }
}


private class TouchTracker {
    /**
     * Per pointer: the pad it's on (-1 = none), its velocity and its last position; what it plays: the
     * drum pad, or in Keys mode a note
     */
    private class Finger(var pad: Int, val velocity: Int, var x: Float, var y: Float, var drum: Boolean = false, var note: Int = -1)
    private val fingers = HashMap<Int, Finger>()

    /** Stops what the finger plays, whatever mode the grid is in by now (Keys mode may be toggled while a pad is held) */
    private fun stop(f: Finger) {
        if (f.drum) Native.padUp(f.pad)
        if (f.note >= 0) Native.keyUp(f.note)
        f.drum = false
        f.note = -1
    }

    fun stopAll() {
        for (f in fingers.values) stop(f)
        fingers.clear()
    }

    /** keyNotes: Keys mode, the note of each pad of the bank (pads play the instrument), else null */
    fun handle(e: MotionEvent, size: IntSize, bank: Int, numPads: Int, fixedVelocity: Boolean, keyNotes: List<Int>?,
               onDown: () -> Unit) {
        if (size.width <= 0 || size.height <= 0) return
        // a pad starts: the drum pad, or in Keys mode its note (kept, as the octave may change while held)
        fun start(f: Finger, pad: Int) {
            f.pad = pad
            if (pad < 0) return
            if (keyNotes == null) {
                f.drum = true
                Native.padDown(pad, f.velocity)
            } else {
                f.note = keyNotes.getOrElse(pad % 16) { -1 }
                if (f.note >= 0) Native.keyDown(f.note, f.velocity)
            }
        }
        val cellW = size.width / 4f
        val cellH = size.height / 4f
        fun padAt(x: Float, y: Float): Pair<Int, Float>? {
            if (x < 0 || y < 0 || x >= size.width || y >= size.height) return null
            val col = (x / cellW).toInt().coerceIn(0, 3)
            val rowFromTop = (y / cellH).toInt().coerceIn(0, 3)
            val index = bank * 16 + (3 - rowFromTop) * 4 + col
            if (index >= numPads) return null
            val yInPad = (y - rowFromTop * cellH) / cellH
            return index to yInPad
        }
        // a finger sliding onto another pad releases the old one and plays the new one, at the
        // velocity it landed with (where it enters a pad says nothing about how hard it is)
        fun slide(f: Finger, x: Float, y: Float) {
            // walk the path since the last event in small steps, so a fast swipe doesn't skip pads
            val dx = x - f.x
            val dy = y - f.y
            val steps = (maxOf(kotlin.math.abs(dx), kotlin.math.abs(dy)) / (minOf(cellW, cellH) / 4f)).toInt().coerceIn(1, 64)
            for (s in 1..steps) {
                val t = s.toFloat() / steps
                val pad = padAt(f.x + dx * t, f.y + dy * t)?.first ?: -1
                if (pad != f.pad) {
                    stop(f)
                    start(f, pad)
                }
            }
            f.x = x; f.y = y
        }
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                onDown()
                val i = e.actionIndex
                val x = e.getX(i)
                val y = e.getY(i)
                val hit = padAt(x, y)
                val yInPad = hit?.second ?: 0.5f
                val velocity = if (fixedVelocity) 127 else (40f + (1f - yInPad.coerceIn(0f, 1f)) * 87f).roundToInt().coerceIn(1, 127)
                val finger = Finger(-1, velocity, x, y)
                fingers[e.getPointerId(i)] = finger
                if (hit == null) return
                val pad = hit.first
                start(finger, pad)
                if (keyNotes == null) KaiaStore.selectPad(pad)
            }
            MotionEvent.ACTION_MOVE -> {
                for (i in 0 until e.pointerCount) {
                    val f = fingers[e.getPointerId(i)] ?: continue
                    for (h in 0 until e.historySize) slide(f, e.getHistoricalX(i, h), e.getHistoricalY(i, h))
                    slide(f, e.getX(i), e.getY(i))
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                val id = e.getPointerId(e.actionIndex)
                fingers.remove(id)?.let { stop(it) }
            }
            MotionEvent.ACTION_CANCEL -> stopAll()
        }
    }
}

@Composable
private fun PadCell(pad: PadInfo?, index: Int, selected: Boolean, learning: Boolean, modifier: Modifier) {
    val c = Kaia.colors
    val live = KaiaStore.live
    val loaded = pad?.hasSample == true
    val disabled = pad?.disabled == true
    val shape = RoundedCornerShape(8.dp)
    val hits = live.padHits[index]
    val voices = live.padVoices[index]
    val flash = remember { FlashState() }

    Box(
        modifier
            .clip(shape)
            .background(if (loaded) c.padLoaded else c.padEmpty)
            .drawBehind {
                // read in the draw phase only: a hit redraws this pad, nothing recomposes
                val h = hits.intValue
                val now = KaiaStore.frameNanos.longValue
                if (flash.lastHits < 0) flash.lastHits = h
                else if (h != flash.lastHits) { flash.lastHits = h; flash.startNanos = now }
                val age = (now - flash.startNanos) / 1_000_000f
                if (c.tintPads) drawRect(c.dominant.copy(alpha = if (loaded) 0.13f else 0.06f))
                if (flash.startNanos > 0 && age < 260f) {
                    val a = (1f - age / 260f) * 0.55f
                    drawRect(c.ink(size.width, size.height, a))
                }
                if (voices.intValue > 0) {
                    val barH = 3.dp.toPx()
                    drawRoundRect(c.ink(size.width, barH), Offset(8.dp.toPx(), size.height - barH - 3.dp.toPx()),
                                  Size(size.width - 16.dp.toPx(), barH), CornerRadius(barH / 2))
                }
            }
            .then(
                when {
                    learning -> Modifier.border(2.dp, c.warning, shape)
                    selected -> if (c.gradient) Modifier.inkOutline(c, 8.dp, 1.5.dp) else Modifier.border(1.5.dp, c.accent, shape)
                    c.gradient -> Modifier.border(1.dp, c.outline, shape)
                    else -> Modifier
                }
            ),
    ) {
        if (pad == null) return@Box
        val alpha = if (disabled) 0.35f else 1f
        Column(Modifier.fillMaxSize().padding(horizontal = 8.dp, vertical = 6.dp)) {
            Row(Modifier.fillMaxWidth()) {
                if (selected) InkText(pad.label, style = Kaia.type.small.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold))
                else KText(pad.label, style = Kaia.type.small.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold), color = c.textDim.copy(alpha = alpha))
                Spacer(Modifier.weight(1f))
                val noteText = if (pad.isKeygroup) "${noteShort(pad.noteLow)}-${noteShort(pad.noteHigh)}" else noteShort(pad.inputNotes.firstOrNull() ?: pad.note)
                KText(noteText, style = Kaia.type.tiny, color = c.textDim.copy(alpha = alpha))
            }
            Box(Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) {
                KText(pad.displayName, style = Kaia.type.body, color = (if (pad.anyMissing) c.error else c.text).copy(alpha = alpha),
                      align = TextAlign.Center, maxLines = 2)
            }
            Row(Modifier.fillMaxWidth().height(14.dp), verticalAlignment = Alignment.CenterVertically) {
                val n = pad.layers.count { it.hasSample }
                for (i in 0 until minOf(n, 8)) {
                    Box(Modifier.padding(end = 3.dp).size(4.dp).clip(CircleShape).background(c.textDim.copy(alpha = alpha)))
                }
                Spacer(Modifier.weight(1f))
                val tags = buildList {
                    if (pad.mute) add("M")
                    if (pad.solo) add("S")
                    if (pad.layerMode == 1 && n > 1) add("RR")
                    if (pad.layerMode == 2 && n > 1) add("RND")
                    if (pad.muteGroup > 0) add("G${pad.muteGroup}")
                }
                if (tags.isNotEmpty()) KText(tags.joinToString(" "), style = Kaia.type.tiny.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold),
                                            color = c.textDim.copy(alpha = alpha))
            }
        }
    }
}

/** A pad in Keys mode: its note (roots lit), the scale degree, flashes and sounding bar per note */
@Composable
private fun KeyCell(keys: KeysInfo, slot: Int, modifier: Modifier) {
    val c = Kaia.colors
    val live = KaiaStore.live
    val note = keys.notes.getOrElse(slot) { -1 }
    val root = keys.roots.getOrElse(slot) { false }
    val sound = keys.hasInstrument && note >= 0
    val shape = RoundedCornerShape(8.dp)
    val hits = live.keyHits[note.coerceIn(0, 127)]
    val voices = live.keyVoices[note.coerceIn(0, 127)]
    val flash = remember(note) { FlashState() }

    Box(
        modifier
            .clip(shape)
            .background(if (sound) c.padLoaded else c.padEmpty)
            .drawBehind {
                if (note < 0) return@drawBehind
                val h = hits.intValue
                val now = KaiaStore.frameNanos.longValue
                if (flash.lastHits < 0) flash.lastHits = h
                else if (h != flash.lastHits) { flash.lastHits = h; flash.startNanos = now }
                val age = (now - flash.startNanos) / 1_000_000f
                if (c.tintPads) drawRect(c.dominant.copy(alpha = if (sound) 0.13f else 0.06f))
                if (root) drawRect(c.ink(size.width, size.height, 0.15f))
                if (flash.startNanos > 0 && age < 260f) drawRect(c.ink(size.width, size.height, (1f - age / 260f) * 0.55f))
                if (voices.intValue > 0) {
                    val barH = 3.dp.toPx()
                    drawRoundRect(c.ink(size.width, barH), Offset(8.dp.toPx(), size.height - barH - 3.dp.toPx()),
                                  Size(size.width - 16.dp.toPx(), barH), CornerRadius(barH / 2))
                }
            }
            .then(if (c.gradient) Modifier.border(1.dp, c.outline, shape) else Modifier),
    ) {
        if (note < 0) return@Box
        val degree = keys.degrees.getOrElse(slot) { 0 }
        if (degree > 0) KText("$degree", Modifier.padding(horizontal = 8.dp, vertical = 6.dp),
                              style = Kaia.type.small.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold), color = c.textDim)
        Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
            val style = Kaia.type.title.copy(fontWeight = if (root) androidx.compose.ui.text.font.FontWeight.Bold else androidx.compose.ui.text.font.FontWeight.Normal)
            if (root && sound) InkText(noteShort(note), style = style)
            else KText(noteShort(note), style = style, color = if (sound) c.text else c.textDim)
        }
    }
}

/** Keys mode's menu (the sound button) */
object KeysMenu {
    var open by mutableStateOf(false)
}

@Composable
fun KeysMenuHost() {
    if (!KeysMenu.open) return
    val c = Kaia.colors
    val keys = KaiaStore.keys
    val kit = KaiaStore.kit
    val state = KaiaStore.state
    var choosingPad by remember { mutableStateOf(false) }
    var choosingSample by remember { mutableStateOf(false) }
    val close = { KeysMenu.open = false }
    val sources = kit.pads.filter { it.hasSample }
    if (choosingPad) {
        KDialog(close, "Play a pad in Keys mode", {
            Column(Modifier.heightIn(max = 420.dp).verticalScroll(rememberScrollState())) {
                var lastBank = -1
                for (src in sources) {
                    val b = src.index / 16
                    if (b != lastBank && !src.isKeygroup) {
                        lastBank = b
                        KText("Bank ${'A' + b}", color = c.textDim, style = Kaia.type.small, modifier = Modifier.padding(top = 8.dp, bottom = 2.dp, start = 8.dp))
                    }
                    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp))
                            .plainClickable { KaiaStore.instrumentFromPad(src.index); close() }
                            .padding(vertical = 10.dp, horizontal = 8.dp)) {
                        KText(src.label, color = c.accent, modifier = Modifier.width(56.dp))
                        KText(src.displayName, maxLines = 1)
                    }
                }
            }
        }) { KButton("Cancel", close) }
        return
    }
    if (choosingSample) {
        FilePickerDialog("A sample for Keys mode", false, KaiaStore.filesFolder(), close) { files ->
            files.firstOrNull()?.let { KaiaStore.instrumentFromSample(it.absolutePath) }
            close()
        }
        return
    }
    KDialog(close, "Keys: " + keys.instrument.ifEmpty { "no sound yet" }, {
        Column(Modifier.heightIn(max = 520.dp).verticalScroll(rememberScrollState())) {
            @Composable fun item(text: String, enabled: Boolean = true, action: () -> Unit) {
                Box(Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp)).plainClickable { if (enabled) action() }.padding(vertical = 12.dp, horizontal = 8.dp)) {
                    KText(text, color = if (enabled) c.text else c.textDim, maxLines = 2)
                }
            }
            val selected = kit.pads.getOrNull(state.selectedPad)
            item("Selected pad" + (selected?.takeIf { it.hasSample }?.let { " (${it.label}  ${it.displayName})" } ?: ""),
                 selected?.hasSample == true) { KaiaStore.instrumentFromPad(state.selectedPad); close() }
            item("A pad of this kit…", sources.isNotEmpty()) { choosingPad = true }
            item("A sample…") { choosingSample = true }
            KText("Keygroup programs, and samples or pads of other packs: Play in Keys mode in the Library or Files tab.",
                  Modifier.padding(horizontal = 8.dp, vertical = 4.dp), style = Kaia.type.small, color = c.textDim, maxLines = 3)
            item("Remove the instrument", keys.hasInstrument) { KaiaStore.clearInstrument(); close() }
            Spacer(Modifier.height(8.dp))
            KText("Volume", style = Kaia.type.small, color = c.textDim, modifier = Modifier.padding(start = 8.dp, bottom = 2.dp))
            DragValue(keys.volumeDb, SkewRange(-30f, 6f, interval = 0.5f), { fmtDb(it) }, { KaiaStore.editKeys("volumeDb" to it) },
                      Modifier.fillMaxWidth().padding(horizontal = 8.dp), default = 0f)
            Spacer(Modifier.height(8.dp))
            KToggle("Let notes ring out (don't stop when released)", keys.ringOut, { KaiaStore.editKeys("ringOut" to it) }, Modifier.padding(horizontal = 8.dp))
            Spacer(Modifier.height(8.dp))
            KDropdown("MIDI input (a keyboard on this channel plays the instrument)",
                      listOf("Off") + (1..16).map { "Channel $it" }, keys.midiChannel,
                      { KaiaStore.editKeys("midiChannel" to it) }, Modifier.fillMaxWidth().padding(horizontal = 8.dp))
        }
    }) { KButton("Close", close) }
}

private class FlashState {
    var lastHits = -1
    var startNanos = 0L
}
