package io.github.singularity098.kaia.ui

import android.content.Intent
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Share
import androidx.compose.material.icons.filled.Stop
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.dp
import androidx.core.content.FileProvider
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.LoopInfo
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.padLabel
import io.github.singularity098.kaia.midi.MidiController
import io.github.singularity098.kaia.ui.theme.Kaia
import java.io.File
import kotlin.math.roundToInt

private val bpmRange = SkewRange(30f, 300f, null, 0.5f)
private val swingRange = SkewRange(50f, 75f, null, 1f)
private const val NORMAL = 100
private const val ACCENT = 127

/** The Loop tab: a step sequencer over the shown bank's 16 pads, 8 patterns, swing and templates. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun LoopScreen(modifier: Modifier = Modifier) {
    val c = Kaia.colors
    val loop = KaiaStore.loop
    val live = KaiaStore.live
    val context = LocalContext.current
    var templatesOpen by remember { mutableStateOf(false) }
    var patternMenu by remember { mutableStateOf(-1) }
    var message by remember { mutableStateOf("") }

    Column(modifier) {
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp),
                itemVerticalAlignment = Alignment.Bottom) {
            val playing = live.loopPlaying
            KButton(if (playing) "Stop" else "Play", { KaiaStore.setLoopPlaying(!playing) }, selected = playing,
                    icon = if (playing) Icons.Default.Stop else Icons.Default.PlayArrow, minWidth = 96.dp)
            Column {
                KText("BPM", style = Kaia.type.small, color = c.textDim)
                DragValue(loop.bpm.toFloat(), bpmRange, { "%.1f".format(it).removeSuffix(".0") }, { KaiaStore.editLoop("bpm" to it.toDouble()) },
                          Modifier.width(80.dp), 120f, highlight = bpmRange.toProportion(loop.bpm.toFloat()))
            }
            Column {
                KText("Swing", style = Kaia.type.small, color = c.textDim)
                DragValue(loop.swing.toFloat(), swingRange, { "${it.roundToInt()}%" }, { KaiaStore.editLoop("swing" to it.roundToInt()) },
                          Modifier.width(72.dp), 50f, highlight = swingRange.toProportion(loop.swing.toFloat()))
            }
            KDropdown("Swing on", listOf("8th", "16th"), if (loop.swingUnit == 1) 0 else 1,
                      { KaiaStore.editLoop("swingUnit" to if (it == 0) 1 else 2) }, Modifier.width(84.dp))
            KDropdown("Time", (1..16).map { "$it" }, loop.numerator - 1, { KaiaStore.editLoop("numerator" to it + 1) }, Modifier.width(64.dp))
            val dens = listOf(2, 4, 8, 16)
            KDropdown("/", dens.map { "$it" }, dens.indexOf(loop.denominator), { KaiaStore.editLoop("denominator" to dens[it]) }, Modifier.width(64.dp))
            KDropdown("Grid", LoopInfo.grids.map { it.second }, LoopInfo.grids.indexOfFirst { it.first == loop.grid },
                      { KaiaStore.editLoop("grid" to LoopInfo.grids[it].first) }, Modifier.width(84.dp))
            KDropdown("Bars", (1..8).map { "$it" }, loop.pattern.bars - 1, { KaiaStore.editLoop("bars" to it + 1) }, Modifier.width(64.dp))
            KDropdown("Output", listOf("Pads", "Pads + MIDI out", "MIDI out"), loop.output, { KaiaStore.editLoop("output" to it) }, Modifier.width(150.dp))
        }
        Spacer(Modifier.height(8.dp))
        Row(verticalAlignment = Alignment.CenterVertically) {
            Row(Modifier.weight(1f).horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                for (p in 0 until 8) {
                    val queued = live.playingPattern >= 0 && loop.current == p && live.playingPattern != p
                    val isPlaying = live.playingPattern == p
                    Box {
                        PatternButton(p, loop.current == p, !loop.patterns[p].isEmpty, isPlaying, queued,
                                      onClick = { KaiaStore.editLoop("current" to p) }, onLongClick = { patternMenu = p })
                        KMenu(patternMenu == p, { patternMenu = -1 }) {
                            for (to in 0 until 8) if (to != p) KMenuItem("Copy to pattern ${to + 1}" + if (loop.patterns[to].isEmpty) "" else " (replace)") {
                                patternMenu = -1; KaiaStore.editLoop("current" to p); KaiaStore.editLoop("copyPatternTo" to to)
                            }
                            KMenuItem("Clear pattern ${p + 1}") { patternMenu = -1; KaiaStore.editLoop("current" to p); KaiaStore.editLoop("clearPattern" to true, "bars" to 1) }
                        }
                    }
                }
            }
            Spacer(Modifier.width(8.dp))
            Box {
                KButton("Templates", { templatesOpen = true }, compact = true)
                KMenu(templatesOpen, { templatesOpen = false }) {
                    val list = remember { KaiaStore.templates() }
                    var lastStyle = ""
                    for (t in list) {
                        if (t.style != lastStyle) {
                            lastStyle = t.style
                            KText(t.style.uppercase(), Modifier.padding(horizontal = 14.dp, vertical = 6.dp), style = Kaia.type.tiny, color = c.textDim)
                        }
                        KMenuItem("${t.name}  ${t.signature}") { templatesOpen = false; KaiaStore.applyLoopTemplate(t.index) }
                    }
                }
            }
            Spacer(Modifier.width(6.dp))
            KButton("Clear", { KaiaStore.editLoop("clearPattern" to true) }, compact = true, enabled = !loop.pattern.isEmpty)
            Spacer(Modifier.width(6.dp))
            KButton("", {
                val result = Native.writeLoopMidi(loop.current)
                if (result.startsWith("!")) message = result.drop(1)
                else shareMidi(context, File(result))
            }, icon = Icons.Default.Share, compact = true)
        }
        val status = when {
            message.isNotEmpty() -> message
            loop.output != 0 && MidiController.outDevice.value < 0 -> "MIDI out: choose a device in Settings"
            live.loopPlaying -> "Playing pattern ${live.playingPattern + 1}" + if (live.playingPattern != loop.current && live.playingPattern >= 0) " · then ${loop.current + 1}" else ""
            else -> "Tap cells to set hits, long-press for an accent. Long-press a pattern to copy it."
        }
        KText(status, Modifier.padding(vertical = 6.dp), style = Kaia.type.small, color = c.textDim)
        StepGrid(loop, Modifier.weight(1f).fillMaxWidth())
    }
}

private fun shareMidi(context: android.content.Context, file: File) {
    val uri = FileProvider.getUriForFile(context, context.packageName + ".files", file)
    val send = Intent(Intent.ACTION_SEND).apply {
        type = "audio/midi"
        putExtra(Intent.EXTRA_STREAM, uri)
        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }
    context.startActivity(Intent.createChooser(send, file.nameWithoutExtension))
}

@Composable
private fun PatternButton(index: Int, current: Boolean, hasHits: Boolean, playing: Boolean, queued: Boolean, onClick: () -> Unit, onLongClick: () -> Unit) {
    val c = Kaia.colors
    var blinkOn by remember { mutableStateOf(false) }
    androidx.compose.runtime.LaunchedEffect(queued) {
        blinkOn = false
        while (queued) { kotlinx.coroutines.delay(250); blinkOn = !blinkOn }
    }
    val blink = queued && blinkOn
    Box(
        Modifier.width(40.dp).height(36.dp).clip(RoundedCornerShape(6.dp))
            .background(if (current && !c.gradient) c.accent else if (blink) c.accentDim else c.panelRaised)
            .then(if (current && c.gradient) Modifier.inkOutline(c) else Modifier)
            .pointerInput(index) {
                detectTapGestures(onTap = { onClick() }, onLongPress = { onLongClick() })
            },
        contentAlignment = Alignment.Center,
    ) {
        KText("${index + 1}", style = Kaia.type.body.copy(fontWeight = if (hasHits) androidx.compose.ui.text.font.FontWeight.Bold else null),
              color = if (current && !c.gradient) androidx.compose.ui.graphics.Color.White else if (hasHits || current) c.text else c.textDim)
        if (playing) Box(Modifier.align(Alignment.BottomCenter).padding(bottom = 3.dp).width(18.dp).height(2.dp).background(if (current && !c.gradient) androidx.compose.ui.graphics.Color.White else c.accent))
    }
}

/**
 * The cells of the shown bank (top row: pad 16) and the selected pad's velocity lane, drawn in one
 * canvas each. Tap toggles a hit, a long press sets an accent, dragging paints. The playhead is read
 * in the draw phase, so playing never recomposes anything.
 */
@Composable
private fun StepGrid(loop: LoopInfo, modifier: Modifier) {
    val c = Kaia.colors
    val kit = KaiaStore.kit
    val state = KaiaStore.state
    val bank = state.selectedBank
    val density = LocalDensity.current
    val measurer = rememberTextMeasurer(64)
    val steps = loop.numSteps
    var gridWidthPx by remember { mutableStateOf(0) }
    val cellW = maxOf(with(density) { 26.dp.toPx() }, if (steps > 0) gridWidthPx / steps.toFloat() else 0f)
    val gap = with(density) { 3.dp.toPx() }
    val labelW = 112.dp
    val headerH = with(density) { 20.dp.toPx() }
    val scroll = rememberScrollState()
    val live = KaiaStore.live
    val pads = (15 downTo 0).map { bank * 16 + it }
    val selectedRow = pads.indexOf(state.selectedPad)
    val laneH = 64.dp
    val currentSteps = androidx.compose.runtime.rememberUpdatedState(steps)

    Column(modifier) {
        Row(Modifier.weight(1f)) {
            // Row labels
            Column(Modifier.width(labelW).fillMaxHeight().padding(top = with(density) { headerH.toDp() })) {
                pads.forEachIndexed { row, pad ->
                    val p = kit.pads.getOrNull(pad)
                    Row(
                        Modifier.weight(1f).fillMaxWidth().padding(vertical = 1.dp).clip(RoundedCornerShape(4.dp))
                            .background(if (row == selectedRow) c.panelRaised else c.panel)
                            .pointerInput(pad, cellW) {
                                awaitEachGesture {
                                    awaitFirstDown()
                                    KaiaStore.selectPad(pad)
                                    Native.padDown(pad, 110)
                                    do { val e = awaitPointerEvent() } while (e.changes.any { it.pressed })
                                    Native.padUp(pad)
                                }
                            }
                            .padding(horizontal = 6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        val bold = loop.padHasHits(pad)
                        KText(padLabel(pad), Modifier.width(32.dp), style = Kaia.type.tiny.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold),
                              color = if (bold) c.text else c.textDim)
                        KText(p?.displayName ?: "", style = Kaia.type.tiny, color = if (p?.hasSample == true) c.text else c.textDim)
                    }
                }
            }
            Spacer(Modifier.width(4.dp))
            Box(Modifier.weight(1f).fillMaxHeight().onSizeChanged { gridWidthPx = it.width }.horizontalScroll(scroll)) {
                val widthDp = with(density) { (steps * cellW).toDp() }
                Canvas(
                    Modifier.width(widthDp).fillMaxHeight()
                        .pointerInput(bank, cellW) {
                            val rowH = { (size.height - headerH) / 16f }
                            fun cell(o: Offset): Pair<Int, Int>? {
                                if (o.y < headerH) return null
                                val row = ((o.y - headerH) / rowH()).toInt()
                                val step = (o.x / cellW).toInt()
                                return if (row in 0..15 && step in 0 until currentSteps.value) row to step else null
                            }
                            awaitEachGesture {
                                val down = awaitFirstDown()
                                val first = cell(down.position) ?: return@awaitEachGesture
                                val pad = pads[first.first]
                                val current = KaiaStore.loop.cellVelocity(pad, first.second)
                                var paint = if (current > 0) 0 else NORMAL
                                var last = first
                                KaiaStore.setLoopCell(pad, first.second, paint)
                                if (paint > 0) { Native.padDown(pad, paint); Native.padUp(pad) }
                                KaiaStore.selectPad(pad)
                                var moved = false
                                var longPressed = false
                                while (true) {
                                    val e = if (!moved && !longPressed) withTimeoutOrNull(450) { awaitPointerEvent() } else awaitPointerEvent()
                                    if (e == null) {
                                        // held without moving: an accent (or back to normal)
                                        longPressed = true
                                        paint = if (current >= ACCENT) NORMAL else ACCENT
                                        KaiaStore.setLoopCell(pad, first.second, paint)
                                        continue
                                    }
                                    val ch = e.changes.firstOrNull() ?: break
                                    if (!ch.pressed) break
                                    val cl = cell(ch.position)
                                    if (cl != null && cl != last) {
                                        moved = true
                                        last = cl
                                        KaiaStore.setLoopCell(pads[cl.first], cl.second, paint)
                                    }
                                    ch.consume()
                                }
                            }
                        },
                ) {
                    val rowH = (size.height - headerH) / 16f
                    val perBeat = loop.stepsPerBeat.coerceAtLeast(1)
                    val stepsPerBar = (loop.ticksPerBar / loop.gridTicks).coerceAtLeast(1)
                    // header: bar.beat numbers
                    for (s in 0 until steps step perBeat) {
                        val bar = s / stepsPerBar + 1
                        val beat = (s % stepsPerBar) / perBeat + 1
                        val text = if (beat == 1) "$bar" else "$bar.$beat"
                        drawText(measurer, text, Offset(s * cellW + 2f, 0f),
                                 style = androidx.compose.ui.text.TextStyle(color = if (beat == 1) c.text else c.textDim, fontSize = androidx.compose.ui.unit.TextUnit(10f, androidx.compose.ui.unit.TextUnitType.Sp)))
                    }
                    for (row in 0 until 16) {
                        val pad = pads[row]
                        val y = headerH + row * rowH
                        for (s in 0 until steps) {
                            val x = s * cellW
                            val v = loop.cellVelocity(pad, s)
                            val beatShade = (s / perBeat) % 2 == 1
                            val base = if (row == selectedRow) c.outline else if (beatShade) c.padLoaded else c.panelRaised
                            val rect = Size(cellW - gap, rowH - gap)
                            val tl = Offset(x + gap / 2, y + gap / 2)
                            if (v > 0) {
                                val a = 0.45f + 0.55f * (v / 127f)
                                drawRoundRect(c.ink(size.width, rowH, a), tl, rect, CornerRadius(3f))
                                if (v >= ACCENT) drawRoundRect(c.text, tl, rect, CornerRadius(3f), style = Stroke(2f))
                                if (loop.cellOffGrid(pad, s)) drawCircle(c.background, 2.5f, Offset(x + cellW / 2, y + rowH / 2))
                            } else {
                                drawRoundRect(base, tl, rect, CornerRadius(3f))
                            }
                        }
                    }
                    // playhead (draw phase only)
                    val pos = live.loopPosition
                    if (live.loopPlaying && live.playingPattern == loop.current && pos >= 0f) {
                        val x = pos / loop.gridTicks * cellW
                        drawRect(c.text.copy(alpha = 0.10f), Offset(x - x % cellW, headerH), Size(cellW, size.height - headerH))
                        drawRect(c.accent, Offset(x - x % cellW, headerH - 4f), Size(cellW - gap, 3f))
                    }
                }
            }
        }
        // Velocity lane of the selected pad
        Row(Modifier.height(laneH).padding(top = 4.dp)) {
            Column(Modifier.width(labelW).fillMaxHeight().clip(RoundedCornerShape(4.dp)).background(c.panel).padding(6.dp)) {
                KText("VELOCITY", style = Kaia.type.tiny.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold), color = c.textDim)
                KText("${padLabel(state.selectedPad)} ${kit.pads.getOrNull(state.selectedPad)?.displayName ?: ""}", style = Kaia.type.tiny)
            }
            Spacer(Modifier.width(4.dp))
            Box(Modifier.weight(1f).fillMaxHeight().horizontalScroll(scroll)) {
                val widthDp = with(density) { (steps * cellW).toDp() }
                val pad = state.selectedPad
                Canvas(
                    Modifier.width(widthDp).fillMaxHeight().clip(RoundedCornerShape(4.dp)).background(c.panel)
                        .pointerInput(pad, cellW) {
                            awaitEachGesture {
                                var ch = awaitFirstDown()
                                while (true) {
                                    val step = (ch.position.x / cellW).toInt()
                                    if (step in 0 until currentSteps.value && KaiaStore.loop.cellVelocity(pad, step) > 0) {
                                        val v = (127 * (1f - ch.position.y / size.height)).roundToInt().coerceIn(1, 127)
                                        if (v != KaiaStore.loop.cellVelocity(pad, step)) KaiaStore.setLoopCellVelocity(pad, step, v)
                                    }
                                    ch.consume()
                                    val e = awaitPointerEvent()
                                    ch = e.changes.firstOrNull()?.takeIf { it.pressed } ?: break
                                }
                            }
                        },
                ) {
                    for (s in 0 until steps) {
                        val v = loop.cellVelocity(pad, s)
                        if (v <= 0) continue
                        val h = (size.height - 4f) * v / 127f
                        drawRect(c.ink(size.width, size.height), Offset(s * cellW + gap / 2, size.height - h), Size(cellW - gap, h))
                    }
                }
            }
        }
    }
}

