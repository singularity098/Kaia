package io.github.singularity098.kaia.ui

import android.content.Intent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.ScrollState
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
import androidx.compose.material.icons.filled.ChevronLeft
import androidx.compose.material.icons.filled.ChevronRight
import androidx.compose.material.icons.filled.ExpandLess
import androidx.compose.material.icons.filled.ExpandMore
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Share
import androidx.compose.material.icons.filled.Stop
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.core.content.FileProvider
import io.github.singularity098.kaia.engine.BeatInfo
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.LoopInfo
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.padLabel
import io.github.singularity098.kaia.midi.MidiController
import io.github.singularity098.kaia.ui.theme.Kaia
import java.io.File
import kotlin.math.roundToInt
import kotlinx.coroutines.launch

private val bpmRange = SkewRange(30f, 300f, null, 0.5f)
private val swingRange = SkewRange(50f, 75f, null, 1f)
private const val NORMAL = 100
private const val ACCENT = 127

/**
 * The Loop tab: a step sequencer over the shown bank's 16 pads, 8 patterns, swing and templates.
 * The top bar holds what's used while programming a beat (play, BPM, patterns); "Setup" opens the
 * rest (swing, time, grid, bars, output, templates). It starts closed on phones so the grid gets
 * the room. `compact` = phone layout (patterns on their own row, narrow row labels).
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun LoopScreen(modifier: Modifier = Modifier, compact: Boolean = false) {
    val c = Kaia.colors
    val loop = KaiaStore.loop
    val live = KaiaStore.live
    val context = LocalContext.current
    var templatesOpen by remember { mutableStateOf(false) }
    var beatsOpen by remember { mutableStateOf(false) }
    var savingBeat by remember { mutableStateOf(false) }
    var saveError by remember { mutableStateOf("") }
    var replaceName by remember { mutableStateOf("") }
    var loadingBeat by remember { mutableStateOf<BeatInfo?>(null) }
    var deletingBeats by remember { mutableStateOf(false) }
    var deleteBeat by remember { mutableStateOf<BeatInfo?>(null) }
    var beats by remember { mutableStateOf(emptyList<BeatInfo>()) }
    var message by remember { mutableStateOf("") }
    androidx.compose.runtime.LaunchedEffect(message) {
        if (message.isNotEmpty()) { kotlinx.coroutines.delay(6000); message = "" }
    }
    var setupOpen by rememberSaveable { mutableStateOf(!compact) }

    Column(modifier) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            val playing = live.loopPlaying
            KButton(if (compact) "" else if (playing) "Stop" else "Play", { KaiaStore.setLoopPlaying(!playing) }, selected = playing,
                    icon = if (playing) Icons.Default.Stop else Icons.Default.PlayArrow, minWidth = if (compact) 52.dp else 96.dp)
            Spacer(Modifier.width(8.dp))
            DragValue(loop.bpm.toFloat(), bpmRange, { "%.1f".format(it).removeSuffix(".0") + " BPM" }, { KaiaStore.editLoop("bpm" to it.toDouble()) },
                      Modifier.width(96.dp), 120f, highlight = bpmRange.toProportion(loop.bpm.toFloat()))
            Spacer(Modifier.width(8.dp))
            if (compact) Spacer(Modifier.weight(1f))
            else PatternButtons(Modifier.weight(1f).horizontalScroll(rememberScrollState()), fill = false)
            Spacer(Modifier.width(8.dp))
            KButton("Setup", { setupOpen = !setupOpen }, selected = setupOpen, compact = true,
                    icon = if (setupOpen) Icons.Default.ExpandLess else Icons.Default.ExpandMore)
        }
        if (compact) PatternButtons(Modifier.fillMaxWidth().padding(top = 6.dp), fill = true)
        AnimatedVisibility(setupOpen) {
            Column(Modifier.padding(top = 8.dp)) {
                FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp),
                        itemVerticalAlignment = Alignment.Bottom) {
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
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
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
                    Box {
                        KButton("My beats", { beats = KaiaStore.beats(); beatsOpen = true }, compact = true)
                        KMenu(beatsOpen, { beatsOpen = false }) {
                            KMenuItem("Save pattern ${loop.current + 1} as a beat…", enabled = !loop.pattern.isEmpty) {
                                beatsOpen = false; saveError = ""; savingBeat = true
                            }
                            KText("MY BEATS", Modifier.padding(horizontal = 14.dp, vertical = 6.dp), style = Kaia.type.tiny, color = c.textDim)
                            if (beats.isEmpty()) KMenuItem("No saved beats yet", enabled = false) {}
                            var lastGroup = ""
                            for (b in beats) {
                                if (b.group != lastGroup) {
                                    lastGroup = b.group
                                    KText(b.group.uppercase(), Modifier.padding(horizontal = 14.dp, vertical = 6.dp), style = Kaia.type.tiny, color = c.textDim)
                                }
                                KMenuItem(b.name) {
                                    beatsOpen = false
                                    if (loop.pattern.isEmpty) message = KaiaStore.loadBeat(b).ifEmpty { "Beat: ${b.name}" } else loadingBeat = b
                                }
                            }
                            if (beats.isNotEmpty()) KMenuItem("Delete a beat…") { beatsOpen = false; deletingBeats = true }
                        }
                    }
                    KButton("Clear", { KaiaStore.editLoop("clearPattern" to true) }, compact = true, enabled = !loop.pattern.isEmpty)
                    KButton("Share MIDI", {
                        val result = Native.writeLoopMidi(loop.current)
                        if (result.startsWith("!")) message = result.drop(1)
                        else shareMidi(context, File(result))
                    }, icon = Icons.Default.Share, compact = true)
                }
            }
        }
        val warning = when {
            message.isNotEmpty() -> message
            loop.output != 0 && MidiController.outDevice.value < 0 -> "MIDI out: choose a device in Settings"
            else -> ""
        }
        val status = when {
            warning.isNotEmpty() -> warning
            !setupOpen -> ""
            live.loopPlaying -> "Playing pattern ${live.playingPattern + 1}" + if (live.playingPattern != loop.current && live.playingPattern >= 0) " · then ${loop.current + 1}" else ""
            else -> "Tap cells to set hits, long-press for an accent. Long-press a pattern to copy it. " +
                    "Scroll with the arrows or by dragging the bar strip above the grid."
        }
        if (status.isNotEmpty()) KText(status, Modifier.padding(top = 6.dp), style = Kaia.type.small, color = c.textDim, maxLines = 3)
        StepGrid(loop, Modifier.weight(1f).fillMaxWidth().padding(top = 8.dp), compact)
    }

    val folderHint = "Saved in ${KaiaStore.beatsFolder()} (the folder can be changed in Settings)."
    if (savingBeat) TextPrompt("Save pattern ${loop.current + 1} as a beat", "", "Save", { savingBeat = false }, { name ->
        when (val result = Native.saveLoopBeat(name, false)) {
            "" -> { savingBeat = false; message = "Saved the beat ${name.trim()}" }
            "?" -> { savingBeat = false; replaceName = name }
            else -> saveError = result
        }
    }, hint = saveError.ifEmpty { folderHint })
    if (replaceName.isNotEmpty()) ConfirmDialog("Replace beat", "A beat called \"${replaceName.trim()}\" already exists. Replace it?", "Replace",
                                                { replaceName = "" }) {
        val result = Native.saveLoopBeat(replaceName, true)
        message = result.ifEmpty { "Saved the beat ${replaceName.trim()}" }
        replaceName = ""
    }
    loadingBeat?.let { b ->
        ConfirmDialog("Replace pattern ${loop.current + 1}", "Replace pattern ${loop.current + 1} with the beat \"${b.name}\"? " +
                      "(Pick an empty pattern to keep this one.)", "Replace", { loadingBeat = null }) {
            loadingBeat = null
            message = KaiaStore.loadBeat(b).ifEmpty { "Beat: ${b.name}" }
        }
    }
    if (deletingBeats) ChoiceDialog("Delete a beat", beats.map { if (it.group.isEmpty()) it.name else "${it.group}/${it.name}" }, -1,
                                    { deletingBeats = false }) { i ->
        deletingBeats = false
        deleteBeat = beats.getOrNull(i)
    }
    deleteBeat?.let { b ->
        ConfirmDialog("Delete beat", "Delete the beat \"${b.name}\"?", "Delete", { deleteBeat = null }) {
            deleteBeat = null
            message = if (Native.deleteLoopBeat(b.path)) "Deleted ${b.name}" else "Couldn't delete ${b.name}"
        }
    }
}

/** Patterns 1-8: tap to pick (queued at the end of the playing one), long press to copy or clear. */
@Composable
private fun PatternButtons(modifier: Modifier, fill: Boolean) {
    val loop = KaiaStore.loop
    val live = KaiaStore.live
    var patternMenu by remember { mutableStateOf(-1) }
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        for (p in 0 until 8) {
            val queued = live.playingPattern >= 0 && loop.current == p && live.playingPattern != p
            val isPlaying = live.playingPattern == p
            Box(if (fill) Modifier.weight(1f) else Modifier) {
                PatternButton(p, loop.current == p, !loop.patterns[p].isEmpty, isPlaying, queued,
                              if (fill) Modifier.fillMaxWidth() else Modifier.width(40.dp),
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
private fun PatternButton(index: Int, current: Boolean, hasHits: Boolean, playing: Boolean, queued: Boolean, modifier: Modifier,
                          onClick: () -> Unit, onLongClick: () -> Unit) {
    val c = Kaia.colors
    var blinkOn by remember { mutableStateOf(false) }
    androidx.compose.runtime.LaunchedEffect(queued) {
        blinkOn = false
        while (queued) { kotlinx.coroutines.delay(250); blinkOn = !blinkOn }
    }
    val blink = queued && blinkOn
    Box(
        modifier.height(36.dp).clip(RoundedCornerShape(6.dp))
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
 * canvas each. Tap toggles a hit, a long press sets an accent, dragging paints. Since every drag on
 * the cells paints, scrolling has its own controls above the grid (`BarNavigator`). The playhead is
 * read in the draw phase, so playing never recomposes anything.
 */
@Composable
private fun StepGrid(loop: LoopInfo, modifier: Modifier, compact: Boolean) {
    val c = Kaia.colors
    val kit = KaiaStore.kit
    val state = KaiaStore.state
    val bank = state.selectedBank
    val density = LocalDensity.current
    val measurer = rememberTextMeasurer(64)
    val steps = loop.numSteps
    var gridWidthPx by remember { mutableStateOf(0) }
    val beatGap = with(density) { 6.dp.toPx() }
    val gapSteps = stepsPerGap(loop)
    val gapsPx = (maxOf(steps, 1) - 1) / gapSteps * beatGap
    val cellW = maxOf(with(density) { (if (compact) 30.dp else 26.dp).toPx() }, if (steps > 0) (gridWidthPx - gapsPx) / steps.toFloat() else 0f)
    val geo = StepGeometry(cellW, beatGap, gapSteps)
    val gap = with(density) { 3.dp.toPx() }
    val labelW = if (compact) 84.dp else 112.dp
    val headerH = with(density) { 18.dp.toPx() }
    val scroll = rememberScrollState()
    val live = KaiaStore.live
    val pads = (15 downTo 0).map { bank * 16 + it }
    val selectedRow = pads.indexOf(state.selectedPad)
    val laneH = if (compact) 52.dp else 64.dp
    val currentSteps = androidx.compose.runtime.rememberUpdatedState(steps)

    Column(modifier) {
        BarNavigator(loop, scroll, geo, gridWidthPx, labelW)
        Spacer(Modifier.height(4.dp))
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
                                    try {
                                        do { val e = awaitPointerEvent() } while (e.changes.any { it.pressed })
                                    } finally {
                                        Native.padUp(pad)         // also when the gesture is cancelled
                                    }
                                }
                            }
                            .padding(horizontal = if (compact) 4.dp else 6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        val bold = loop.padHasHits(pad)
                        KText(padLabel(pad), Modifier.width(if (compact) 28.dp else 32.dp), style = Kaia.type.tiny.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold),
                              color = if (bold) c.text else c.textDim)
                        KText(p?.displayName ?: "", style = Kaia.type.tiny, color = if (p?.hasSample == true) c.text else c.textDim)
                    }
                }
            }
            Spacer(Modifier.width(4.dp))
            Box(Modifier.weight(1f).fillMaxHeight().onSizeChanged { gridWidthPx = it.width }.horizontalScroll(scroll)) {
                val widthDp = with(density) { geo.width(steps).toDp() }
                Canvas(
                    Modifier.width(widthDp).fillMaxHeight()
                        .pointerInput(bank, geo) {
                            val rowH = { (size.height - headerH) / 16f }
                            fun cell(o: Offset): Pair<Int, Int>? {
                                if (o.y < headerH) return null
                                val row = ((o.y - headerH) / rowH()).toInt()
                                val step = geo.stepAt(o.x)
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
                        drawText(measurer, text, Offset(geo.x(s) + 2f, 0f),
                                 style = androidx.compose.ui.text.TextStyle(color = if (beat == 1) c.text else c.textDim, fontSize = androidx.compose.ui.unit.TextUnit(10f, androidx.compose.ui.unit.TextUnitType.Sp)))
                    }
                    for (row in 0 until 16) {
                        val pad = pads[row]
                        val y = headerH + row * rowH
                        for (s in 0 until steps) {
                            val x = geo.x(s)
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
                    drawBeatLines(loop, steps, geo, headerH, c.textDim)
                    // playhead (draw phase only)
                    val pos = live.loopPosition
                    if (live.loopPlaying && live.playingPattern == loop.current && pos >= 0f) {
                        val x = geo.x((pos / loop.gridTicks).toInt().coerceIn(0, maxOf(0, steps - 1)))
                        drawRect(c.text.copy(alpha = 0.10f), Offset(x, headerH), Size(cellW, size.height - headerH))
                        drawRect(c.accent, Offset(x + gap / 2, headerH - 4f), Size(cellW - gap, 3f))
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
                val widthDp = with(density) { geo.width(steps).toDp() }
                val pad = state.selectedPad
                Canvas(
                    Modifier.width(widthDp).fillMaxHeight().clip(RoundedCornerShape(4.dp)).background(c.panel)
                        .pointerInput(pad, geo) {
                            awaitEachGesture {
                                var ch = awaitFirstDown()
                                while (true) {
                                    val step = geo.stepAt(ch.position.x)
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
                    drawBeatLines(loop, steps, geo, 0f, c.textDim)
                    for (s in 0 until steps) {
                        val v = loop.cellVelocity(pad, s)
                        if (v <= 0) continue
                        val h = (size.height - 4f) * v / 127f
                        drawRect(c.ink(size.width, size.height), Offset(geo.x(s) + gap / 2, size.height - h), Size(cellW - gap, h))
                    }
                }
            }
        }
    }
}

/** Steps from one beat line on a step boundary to the next (more than a beat with triplet grids). */
private fun stepsPerGap(loop: LoopInfo): Int {
    val beatTicks = 48 * 4 / loop.denominator.coerceAtLeast(1)
    var a = loop.gridTicks.coerceAtLeast(1)
    var b = beatTicks
    while (b != 0) { val t = a % b; a = b; b = t }
    return (beatTicks / a).coerceAtLeast(1)
}

/**
 * Where the steps lie: cells of [cellW], with an extra [gap] where a beat starts (after every
 * [gapSteps] cells) so the beats stand apart.
 */
@androidx.compose.runtime.Immutable
private data class StepGeometry(val cellW: Float, val gap: Float, val gapSteps: Int) {
    fun x(step: Int): Float = step * cellW + (step / gapSteps) * gap
    fun width(steps: Int): Float = if (steps > 0) x(steps - 1) + cellW else 0f

    /** The step under [px] (a gap belongs half to each neighbour). */
    fun stepAt(px: Float): Int {
        if (cellW <= 0f) return 0
        val p = px.coerceAtLeast(0f)
        val period = gapSteps * cellW + gap
        val group = (p / period).toInt()
        val within = p - group * period
        val inGroup = if (within >= gapSteps * cellW + gap / 2) gapSteps else minOf(gapSteps - 1, (within / cellW).toInt())
        return group * gapSteps + inGroup
    }

    /** Where a tick lies: in the middle of the gap on a beat boundary, else inside its step. */
    fun tickX(tick: Int, gridTicks: Int): Float {
        val step = tick / gridTicks
        val rest = tick % gridTicks
        if (rest == 0 && step > 0 && step % gapSteps == 0) return x(step) - gap / 2
        return x(step) + rest.toFloat() / gridTicks * cellW
    }
}

/** Thin faint lines in the gaps between the beats (a beat can fall inside a step with triplet grids), stronger ones between bars. */
private fun DrawScope.drawBeatLines(
    loop: LoopInfo, steps: Int, geo: StepGeometry, top: Float, color: Color,
) {
    val beatTicks = 48 * 4 / loop.denominator.coerceAtLeast(1)
    val end = steps * loop.gridTicks
    val h = size.height - top
    var tick = beatTicks
    while (tick < end) {
        val x = geo.tickX(tick, loop.gridTicks.coerceAtLeast(1))
        if (tick % loop.ticksPerBar == 0) drawRect(color.copy(alpha = 0.7f), Offset(x - 1f, top), Size(2f, h))
        else drawRect(color.copy(alpha = 0.3f), Offset(x - 0.5f, top), Size(1f, h))
        tick += beatTicks
    }
}

/**
 * Scrolling the grid: arrows that page by whole bars (or beats, when less than a bar fits) and a
 * strip with every bar of the pattern, its hits and the part on screen; tap or drag it to jump there.
 */
@Composable
private fun BarNavigator(loop: LoopInfo, scroll: ScrollState, geo: StepGeometry, viewportPx: Int, labelW: Dp) {
    val c = Kaia.colors
    val scope = rememberCoroutineScope()
    val measurer = rememberTextMeasurer(16)
    val bank = KaiaStore.state.selectedBank
    val steps = loop.numSteps
    val perBeat = loop.stepsPerBeat.coerceAtLeast(1)
    val stepsPerBar = (loop.ticksPerBar / loop.gridTicks).coerceAtLeast(1)
    val contentPx = geo.width(steps)
    val canScroll = scroll.maxValue > 0

    fun page(direction: Int) {
        if (geo.cellW <= 0f) return
        val visible = geo.stepAt(viewportPx.toFloat()).coerceAtLeast(1)
        val pageSteps = when {
            visible >= stepsPerBar -> visible / stepsPerBar * stepsPerBar
            visible >= perBeat -> visible / perBeat * perBeat
            else -> visible
        }
        val first = geo.stepAt(scroll.value.toFloat())
        val unit = if (pageSteps % stepsPerBar == 0) stepsPerBar else if (pageSteps % perBeat == 0) perBeat else 1
        // land on a bar (or beat) line: the first one past (or before) the current page
        val target = if (direction > 0) (first / unit) * unit + pageSteps
                     else ((first + unit - 1) / unit) * unit - pageSteps
        scope.launch { scroll.animateScrollTo(geo.x(target.coerceAtLeast(0)).roundToInt()) }
    }

    Row(Modifier.fillMaxWidth().height(36.dp), verticalAlignment = Alignment.CenterVertically) {
        Row(Modifier.width(labelW), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            val back = canScroll && scroll.value > 0
            val forward = canScroll && scroll.value < scroll.maxValue
            KButton("", { page(-1) }, Modifier.weight(1f), icon = Icons.Default.ChevronLeft, compact = true, enabled = back)
            KButton("", { page(1) }, Modifier.weight(1f), icon = Icons.Default.ChevronRight, compact = true, enabled = forward)
        }
        Spacer(Modifier.width(4.dp))
        Canvas(
            Modifier.weight(1f).fillMaxHeight().clip(RoundedCornerShape(6.dp)).background(c.panel)
                .pointerInput(contentPx, viewportPx) {
                    awaitEachGesture {
                        var ch = awaitFirstDown()
                        while (true) {
                            if (contentPx > 0f) {
                                val target = ch.position.x / size.width * contentPx - viewportPx / 2f
                                scroll.dispatchRawDelta(target.coerceIn(0f, scroll.maxValue.toFloat()) - scroll.value)
                            }
                            ch.consume()
                            ch = awaitPointerEvent().changes.firstOrNull()?.takeIf { it.pressed } ?: break
                        }
                    }
                },
        ) {
            if (steps <= 0) return@Canvas
            val stepW = size.width / steps
            val pattern = loop.pattern
            // hits of the shown bank, one mark per step
            val marked = BooleanArray(steps)
            val h = pattern.hits
            var i = 0
            while (i + 2 < h.size) {
                val step = h[i] / loop.gridTicks
                if (h[i + 1] / 16 == bank && step in 0 until steps) marked[step] = true
                i += 3
            }
            val markH = size.height * 0.28f
            for (s in 0 until steps) if (marked[s])
                drawRect(c.textDim, Offset(s * stepW + stepW * 0.2f, size.height - markH - 4f), Size((stepW * 0.6f).coerceAtLeast(1.5f), markH))
            // bar lines and numbers
            for (b in 0 until pattern.bars) {
                val x = b * stepsPerBar * stepW
                if (b > 0) drawRect(c.outline, Offset(x - 1f, 0f), Size(2f, size.height))
                drawText(measurer, "${b + 1}", Offset(x + 6f, 2f),
                         style = androidx.compose.ui.text.TextStyle(color = c.text, fontSize = androidx.compose.ui.unit.TextUnit(11f, androidx.compose.ui.unit.TextUnitType.Sp)))
            }
            // the part on screen
            if (contentPx > 0f) {
                val x0 = scroll.value / contentPx * size.width
                val w = (viewportPx / contentPx).coerceAtMost(1f) * size.width
                drawRoundRect(c.accent.copy(alpha = 0.16f), Offset(x0, 0f), Size(w, size.height), CornerRadius(6.dp.toPx()))
                drawRoundRect(c.ink(size.width, size.height), Offset(x0 + 1f, 1f), Size(w - 2f, size.height - 2f), CornerRadius(6.dp.toPx()), style = Stroke(2.dp.toPx()))
            }
            // playhead
            val pos = KaiaStore.live.loopPosition
            if (KaiaStore.live.loopPlaying && KaiaStore.live.playingPattern == loop.current && pos >= 0f) {
                val x = pos / loop.gridTicks * stepW
                drawRect(c.text, Offset(x - 1f, 0f), Size(2f, size.height))
            }
        }
    }
}
