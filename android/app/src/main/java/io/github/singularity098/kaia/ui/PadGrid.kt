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
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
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
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.min
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.PadInfo
import io.github.singularity098.kaia.engine.noteShort
import io.github.singularity098.kaia.ui.theme.Kaia
import kotlin.math.roundToInt

/** Bank buttons A-H */
@Composable
fun BankBar(modifier: Modifier = Modifier) {
    val state = KaiaStore.state
    val kit = KaiaStore.kit
    val numBanks = ((kit.pads.size + 15) / 16).coerceIn(1, 8)
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        for (b in 0 until 8) {
            KButton(('A' + b).toString(), { KaiaStore.selectBank(b) }, Modifier.weight(1f),
                    selected = state.selectedBank == b, compact = true, enabled = b < numBanks)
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
 * one it left), at the velocity the finger landed with. A long press opens the pad's menu.
 */
@OptIn(ExperimentalComposeUiApi::class)
@SuppressLint("ClickableViewAccessibility")
@Composable
fun PadGrid(modifier: Modifier = Modifier, onPadMenu: (Int) -> Unit) {
    val kit = KaiaStore.kit
    val state = KaiaStore.state
    val view = LocalView.current
    val bank = state.selectedBank
    var gridSize by remember { mutableStateOf(IntSize.Zero) }
    val touch = remember { TouchTracker() }
    val fixedVelocity = remember { KaiaStore.setting("touchVelocity", "position") == "full" }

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
                    touch.handle(e, gridSize, bank, kit.pads.size, fixedVelocity,
                                 onDown = { view.requestUnbufferedDispatch(e) }, onLongPress = onPadMenu)
                    true
                },
        ) {
            Column(Modifier.fillMaxSize(), verticalArrangement = Arrangement.spacedBy(gap)) {
                for (row in 3 downTo 0) {
                    Row(Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(gap)) {
                        for (col in 0 until 4) {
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
    /** per pointer: the pad it plays (-1 = none), its velocity and its last position */
    private class Finger(var pad: Int, val velocity: Int, var x: Float, var y: Float)
    private val fingers = HashMap<Int, Finger>()
    private val main = android.os.Handler(android.os.Looper.getMainLooper())
    private var longPress: Runnable? = null
    private var downX = 0f
    private var downY = 0f

    fun handle(e: MotionEvent, size: IntSize, bank: Int, numPads: Int, fixedVelocity: Boolean,
               onDown: () -> Unit, onLongPress: (Int) -> Unit) {
        if (size.width <= 0 || size.height <= 0) return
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
                    if (f.pad >= 0) Native.padUp(f.pad)
                    if (pad >= 0) Native.padDown(pad, f.velocity)
                    f.pad = pad
                    cancelLongPress()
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
                fingers[e.getPointerId(i)] = Finger(hit?.first ?: -1, velocity, x, y)
                if (hit == null) return
                val pad = hit.first
                Native.padDown(pad, velocity)
                KaiaStore.selectPad(pad)
                if (e.actionMasked == MotionEvent.ACTION_DOWN) {
                    downX = e.x; downY = e.y
                    cancelLongPress()
                    longPress = Runnable { onLongPress(pad) }.also { main.postDelayed(it, 550) }
                } else cancelLongPress()
            }
            MotionEvent.ACTION_MOVE -> {
                if (longPress != null && (kotlin.math.abs(e.x - downX) > 24 || kotlin.math.abs(e.y - downY) > 24)) cancelLongPress()
                for (i in 0 until e.pointerCount) {
                    val f = fingers[e.getPointerId(i)] ?: continue
                    for (h in 0 until e.historySize) slide(f, e.getHistoricalX(i, h), e.getHistoricalY(i, h))
                    slide(f, e.getX(i), e.getY(i))
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                val id = e.getPointerId(e.actionIndex)
                fingers.remove(id)?.let { if (it.pad >= 0) Native.padUp(it.pad) }
                if (e.actionMasked == MotionEvent.ACTION_UP) cancelLongPress()
            }
            MotionEvent.ACTION_CANCEL -> {
                for (f in fingers.values) if (f.pad >= 0) Native.padUp(f.pad)
                fingers.clear()
                cancelLongPress()
            }
        }
    }

    private fun cancelLongPress() {
        longPress?.let { main.removeCallbacks(it) }
        longPress = null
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

private class FlashState {
    var lastHits = -1
    var startNanos = 0L
}
