package io.github.singularity098.kaia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material.icons.filled.Check
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import io.github.singularity098.kaia.ui.theme.Kaia
import io.github.singularity098.kaia.ui.theme.KaiaColors
import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.ln
import kotlin.math.pow
import kotlin.math.roundToInt

// ----------------------------------------------------------------------------------------------
// Text

@Composable
fun KText(
    text: String, modifier: Modifier = Modifier, style: TextStyle = Kaia.type.body,
    color: Color = Kaia.colors.text, align: TextAlign? = null, maxLines: Int = 1,
) {
    Text(text, modifier, color = color, style = style, textAlign = align, maxLines = maxLines, overflow = TextOverflow.Ellipsis)
}

/** Text painted with the highlight gradient (gradient themes) or the accent. */
@Composable
fun InkText(text: String, modifier: Modifier = Modifier, style: TextStyle = Kaia.type.label, align: TextAlign? = null) {
    val c = Kaia.colors
    if (!c.gradient) KText(text, modifier, style, c.accent, align)
    else Text(text, modifier, style = style.copy(brush = c.inkHorizontal), textAlign = align, maxLines = 1, overflow = TextOverflow.Ellipsis)
}

// ----------------------------------------------------------------------------------------------
// Panels and buttons

fun Modifier.panel(c: KaiaColors, raised: Boolean = false, radius: Dp = 8.dp): Modifier =
    this.clip(RoundedCornerShape(radius))
        .background(if (raised) c.panelRaised else c.panel)
        .then(if (c.gradient) Modifier.border(1.dp, c.outline, RoundedCornerShape(radius)) else Modifier)

/** A highlighted outline (gradient themes; Synthwave adds a glow). */
fun Modifier.inkOutline(c: KaiaColors, radius: Dp = 6.dp, width: Dp = 1.dp): Modifier = drawBehind {
    val r = CornerRadius(radius.toPx())
    if (c.def.neon) {
        drawRoundRect(c.inkA.copy(alpha = 0.10f), Offset(-1.5f, -1.5f), Size(size.width + 3f, size.height + 3f), CornerRadius(r.x + 1.5f), style = Stroke(3f))
        drawRoundRect(c.inkB.copy(alpha = 0.06f), Offset(-3f, -3f), Size(size.width + 6f, size.height + 6f), CornerRadius(r.x + 3f), style = Stroke(3f))
    }
    val w = width.toPx()
    drawRoundRect(c.ink(size.width, size.height), Offset(w / 2, w / 2), Size(size.width - w, size.height - w), r, style = Stroke(w))
}

@Composable
fun KButton(
    text: String, onClick: () -> Unit, modifier: Modifier = Modifier, selected: Boolean = false,
    enabled: Boolean = true, icon: ImageVector? = null, compact: Boolean = false, minWidth: Dp = 0.dp,
) {
    val c = Kaia.colors
    val shape = RoundedCornerShape(6.dp)
    val filled = selected && !c.gradient
    Row(
        modifier
            .widthIn(min = minWidth)
            .heightIn(min = if (compact) 32.dp else 40.dp)
            .clip(shape)
            .background(if (filled) c.accent else c.panelRaised)
            .then(if (selected && c.gradient) Modifier.inkOutline(c) else Modifier.border(1.dp, c.outline, shape))
            .clickable(enabled = enabled, onClick = onClick)
            .padding(horizontal = if (compact) 10.dp else 14.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.Center,
    ) {
        val color = when {
            !enabled -> c.textDim.copy(alpha = 0.5f)
            filled -> Color.White
            else -> c.text
        }
        if (icon != null) {
            if (selected && c.gradient) Icon(icon, null, Modifier.size(18.dp), tint = c.accent)
            else Icon(icon, null, Modifier.size(18.dp), tint = color)
            if (text.isNotEmpty()) Spacer(Modifier.width(6.dp))
        }
        if (text.isNotEmpty()) {
            if (selected && c.gradient) InkText(text, style = Kaia.type.body)
            else KText(text, color = color)
        }
    }
}

@Composable
fun KToggle(label: String, checked: Boolean, onChange: (Boolean) -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true) {
    val c = Kaia.colors
    Row(
        modifier.heightIn(min = 36.dp).clip(RoundedCornerShape(6.dp)).clickable(enabled = enabled) { onChange(!checked) }.padding(horizontal = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(
            Modifier.size(20.dp).clip(RoundedCornerShape(4.dp))
                .background(if (checked && !c.gradient) c.accent else c.panelRaised)
                .then(if (checked && c.gradient) Modifier.inkOutline(c, 4.dp) else Modifier.border(1.dp, c.outline, RoundedCornerShape(4.dp))),
            contentAlignment = Alignment.Center,
        ) {
            if (checked) Icon(Icons.Default.Check, null, Modifier.size(16.dp), tint = if (c.gradient) c.accent else Color.White)
        }
        if (label.isNotEmpty()) {
            Spacer(Modifier.width(8.dp))
            KText(label, color = if (enabled) c.text else c.textDim)
        }
    }
}

/** A combo box: caption above, value in a box, a menu of options. */
@Composable
fun KDropdown(
    caption: String, options: List<String>, selected: Int, onSelect: (Int) -> Unit,
    modifier: Modifier = Modifier, enabled: Boolean = true, display: String? = null,
) {
    val c = Kaia.colors
    var open by remember { mutableStateOf(false) }
    Column(modifier) {
        if (caption.isNotEmpty()) KText(caption, style = Kaia.type.small, color = c.textDim, modifier = Modifier.padding(bottom = 2.dp))
        Box {
            Row(
                Modifier.fillMaxWidth().height(36.dp).clip(RoundedCornerShape(6.dp)).background(c.panelRaised)
                    .border(1.dp, c.outline, RoundedCornerShape(6.dp))
                    .clickable(enabled = enabled) { open = true }.padding(start = 10.dp, end = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                KText(display ?: options.getOrElse(selected) { "" }, Modifier.weight(1f), color = if (enabled) c.text else c.textDim)
                Icon(Icons.Default.ArrowDropDown, null, tint = c.textDim)
            }
            KMenu(open, { open = false }) {
                options.forEachIndexed { i, s ->
                    KMenuItem(s, selected = i == selected) { open = false; onSelect(i) }
                }
            }
        }
    }
}

@Composable
fun KMenu(expanded: Boolean, onDismiss: () -> Unit, content: @Composable () -> Unit) {
    val c = Kaia.colors
    MaterialTheme(colorScheme = darkColorScheme(surface = c.panelRaised, onSurface = c.text, surfaceContainer = c.panelRaised)) {
        DropdownMenu(expanded, onDismiss, Modifier.background(c.panelRaised).heightIn(max = 480.dp)) { content() }
    }
}

@Composable
fun KMenuItem(text: String, selected: Boolean = false, enabled: Boolean = true, icon: ImageVector? = null, onClick: () -> Unit) {
    val c = Kaia.colors
    DropdownMenuItem(
        text = { if (selected) InkText(text, style = Kaia.type.body) else KText(text, color = if (enabled) c.text else c.textDim) },
        onClick = onClick, enabled = enabled,
        leadingIcon = icon?.let { { Icon(it, null, tint = c.textDim) } },
        contentPadding = PaddingValues(horizontal = 14.dp),
    )
}

// ----------------------------------------------------------------------------------------------
// Values

/**
 * JUCE's NormalisableRange with setSkewForCentre: value <-> 0..1. A data class: controls restart their
 * gesture when the range changes, so one built in a composable must equal the one before.
 */
data class SkewRange(val min: Float, val max: Float, val centre: Float? = null, val interval: Float = 0f) {
    private val skew = if (centre == null) 1.0 else ln(0.5) / ln(((centre - min) / (max - min)).toDouble())
    fun toProportion(v: Float): Float {
        val p = ((v - min) / (max - min)).coerceIn(0f, 1f)
        return if (skew == 1.0) p else p.toDouble().pow(skew).toFloat()
    }
    fun fromProportion(p: Float): Float {
        val q = p.coerceIn(0f, 1f)
        var v = if (skew == 1.0 || q == 0f) min + (max - min) * q else min + (max - min) * exp(ln(q.toDouble()) / skew).toFloat()
        if (interval > 0f) v = min + ((v - min) / interval).roundToInt() * interval
        return v.coerceIn(min, max)
    }
}

/**
 * A rotary knob: drag up/down (or sideways) to turn, double-tap to reset. The arc and caption follow
 * the desktop's knobs; gradient themes draw a ring of ticks.
 */
@Composable
fun Knob(
    caption: String, value: Float, range: SkewRange, format: (Float) -> String,
    onChange: (Float) -> Unit, modifier: Modifier = Modifier, default: Float? = null,
    enabled: Boolean = true, size: Dp = 52.dp, bipolar: Boolean = false,
) {
    val c = Kaia.colors
    val change by rememberUpdatedState(onChange)
    var proportion by remember { mutableFloatStateOf(range.toProportion(value)) }
    var dragging by remember { mutableStateOf(false) }
    val currentValue by rememberUpdatedState(value)
    LaunchedEffect(value) { if (!dragging) proportion = range.toProportion(value) }
    Column(modifier.widthIn(min = size + 8.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        KText(caption, style = Kaia.type.small, color = if (enabled) c.textDim else c.textDim.copy(alpha = 0.4f))
        Canvas(
            Modifier.padding(vertical = 3.dp).size(size)
                .pointerInput(enabled, range) {
                    if (!enabled) return@pointerInput
                    var last = 0f             // the value the drag has reached
                    detectDragGestures(
                        onDragStart = { dragging = true; last = currentValue },
                        onDragEnd = { dragging = false },
                        onDragCancel = { dragging = false },
                    ) { change, delta ->
                        change.consume()
                        proportion = (proportion + (delta.x - delta.y) / (size.toPx() * 4f)).coerceIn(0f, 1f)
                        val v = range.fromProportion(proportion)
                        if (v != last) { last = v; change(v) }
                    }
                }
                .pointerInput(enabled, default) {
                    if (!enabled || default == null) return@pointerInput
                    detectTapGestures(onDoubleTap = { proportion = range.toProportion(default); change(default) })
                },
        ) {
            val stroke = size.toPx() * 0.075f
            val start = 135f
            val sweep = 270f
            val inset = stroke / 2 + 2f
            val arcSize = Size(this.size.width - 2 * inset, this.size.height - 2 * inset)
            val alpha = if (enabled) 1f else 0.35f
            if (c.gradient) {
                // tick ring
                val ticks = 28
                val r1 = this.size.minDimension / 2 - 2f
                val r0 = r1 - stroke * 1.4f
                for (i in 0..ticks) {
                    val t = i.toFloat() / ticks
                    val a = Math.toRadians((start + sweep * t).toDouble())
                    val lit = if (bipolar) (t - 0.5f) * (proportion - 0.5f) >= 0 && abs(t - 0.5f) <= abs(proportion - 0.5f) else t <= proportion
                    val col = if (lit) c.inkAt(t).copy(alpha = alpha) else c.outline
                    val cx = center.x; val cy = center.y
                    drawLine(col, Offset(cx + r0 * kotlin.math.cos(a).toFloat(), cy + r0 * kotlin.math.sin(a).toFloat()),
                             Offset(cx + r1 * kotlin.math.cos(a).toFloat(), cy + r1 * kotlin.math.sin(a).toFloat()),
                             strokeWidth = stroke * 0.55f, cap = StrokeCap.Round)
                }
            } else {
                drawArc(c.outline, start, sweep, false, Offset(inset, inset), arcSize, style = Stroke(stroke, cap = StrokeCap.Round))
                val from = if (bipolar) start + sweep / 2 else start
                val to = start + sweep * proportion
                drawArc(c.accent.copy(alpha = alpha), minOf(from, to), abs(to - from), false, Offset(inset, inset), arcSize,
                        style = Stroke(stroke, cap = StrokeCap.Round))
            }
            // pointer
            val a = Math.toRadians((start + sweep * proportion).toDouble())
            val r = this.size.minDimension / 2 - stroke * 3.2f
            drawLine(c.text.copy(alpha = alpha), center + Offset(r * 0.35f * kotlin.math.cos(a).toFloat(), r * 0.35f * kotlin.math.sin(a).toFloat()),
                     center + Offset(r * kotlin.math.cos(a).toFloat(), r * kotlin.math.sin(a).toFloat()), strokeWidth = stroke * 0.7f, cap = StrokeCap.Round)
        }
        KText(format(value), style = Kaia.type.small, color = if (enabled) c.text else c.textDim.copy(alpha = 0.4f))
    }
}

/** A value in a box that changes when dragged sideways (the layer table's "LinearBar" sliders). */
@Composable
fun DragValue(
    value: Float, range: SkewRange, format: (Float) -> String, onChange: (Float) -> Unit,
    modifier: Modifier = Modifier, default: Float? = null, highlight: Float? = null,
) {
    val c = Kaia.colors
    val change by rememberUpdatedState(onChange)
    var proportion by remember { mutableFloatStateOf(range.toProportion(value)) }
    LaunchedEffect(value) { proportion = range.toProportion(value) }
    Box(
        modifier.height(32.dp).clip(RoundedCornerShape(4.dp)).background(c.panelRaised)
            .drawBehind {
                if (highlight != null) drawRect(c.accentDim, size = Size(size.width * highlight.coerceIn(0f, 1f), size.height))
            }
            .pointerInput(range) {
                detectDragGestures { ch, delta ->
                    ch.consume()
                    proportion = (proportion + delta.x / (size.width * 2.5f)).coerceIn(0f, 1f)
                    change(range.fromProportion(proportion))
                }
            }
            .pointerInput(default) {
                if (default != null) detectTapGestures(onDoubleTap = { change(default) })
            },
        contentAlignment = Alignment.Center,
    ) {
        KText(format(value), style = Kaia.type.small)
    }
}

// ----------------------------------------------------------------------------------------------
// Dialogs

@Composable
fun KDialog(onDismiss: () -> Unit, title: String, content: @Composable () -> Unit, buttons: @Composable () -> Unit) {
    val c = Kaia.colors
    Dialog(onDismissRequest = onDismiss) {
        Column(Modifier.widthIn(min = 280.dp, max = 520.dp).panel(c, raised = false, radius = 12.dp).padding(20.dp)) {
            KText(title, style = Kaia.type.title)
            Spacer(Modifier.height(12.dp))
            content()
            Spacer(Modifier.height(16.dp))
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End)) { buttons() }
        }
    }
}

@Composable
fun TextPrompt(title: String, initial: String, confirm: String, onDismiss: () -> Unit, onConfirm: (String) -> Unit, hint: String = "") {
    val c = Kaia.colors
    var text by remember { mutableStateOf(initial) }
    val focus = remember { FocusRequester() }
    KDialog(onDismiss, title, {
        Column {
            if (hint.isNotEmpty()) KText(hint, color = c.textDim, style = Kaia.type.small, maxLines = 3, modifier = Modifier.padding(bottom = 8.dp))
            BasicTextField(
                text, { text = it },
                Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp)).background(c.panelRaised)
                    .border(1.dp, c.outline, RoundedCornerShape(6.dp)).padding(12.dp).focusRequester(focus),
                textStyle = Kaia.type.body.copy(color = c.text), cursorBrush = SolidColor(c.accent), singleLine = true,
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done),
                keyboardActions = KeyboardActions(onDone = { if (text.isNotBlank()) onConfirm(text.trim()) }),
            )
        }
        LaunchedEffect(Unit) { focus.requestFocus() }
    }) {
        KButton("Cancel", onDismiss)
        KButton(confirm, { if (text.isNotBlank()) onConfirm(text.trim()) }, selected = true)
    }
}

@Composable
fun ConfirmDialog(title: String, message: String, confirm: String, onDismiss: () -> Unit, onConfirm: () -> Unit) {
    KDialog(onDismiss, title, { KText(message, color = Kaia.colors.textDim, maxLines = 8) }) {
        KButton("Cancel", onDismiss)
        KButton(confirm, onConfirm, selected = true)
    }
}

/** A long list to choose from (notes, groups) in a dialog. */
@Composable
fun ChoiceDialog(title: String, options: List<String>, selected: Int, onDismiss: () -> Unit, onSelect: (Int) -> Unit) {
    val c = Kaia.colors
    KDialog(onDismiss, title, {
        LazyColumn(Modifier.heightIn(max = 420.dp), state = androidx.compose.foundation.lazy.rememberLazyListState(maxOf(0, selected - 4))) {
            itemsIndexed(options) { i, s ->
                Box(Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp))
                    .background(if (i == selected) c.panelRaised else Color.Transparent)
                    .clickable { onSelect(i) }.padding(horizontal = 12.dp, vertical = 10.dp)) {
                    if (i == selected) InkText(s, style = Kaia.type.body) else KText(s)
                }
            }
        }
    }) { KButton("Close", onDismiss) }
}

/** A thin rule between sections */
@Composable
fun Rule(modifier: Modifier = Modifier) {
    Box(modifier.fillMaxWidth().height(1.dp).background(Kaia.colors.outline))
}

/** Clickable without the ripple (pads, cells: they draw their own feedback) */
fun Modifier.plainClickable(onClick: () -> Unit): Modifier = this.clickable(
    interactionSource = MutableInteractionSource(), indication = null, onClick = onClick)

// Formatting (the desktop's fmt* helpers)
fun fmtDb(v: Float) = if (v <= -59.95f) "-inf" else "%.1f dB".format(v)
fun fmtPan(v: Float) = if (abs(v) < 0.005f) "C" else if (v < 0) "L${(-v * 100).roundToInt()}" else "R${(v * 100).roundToInt()}"
fun fmtSemis(v: Float) = if (abs(v - v.roundToInt()) < 0.005f) "${v.roundToInt()} st" else "%.2f st".format(v)
fun fmtPercent(v: Float) = "${(v * 100).roundToInt()}%"
fun fmtMs(v: Float) = if (v < 1000f) (if (v < 10f) "%.1f ms".format(v) else "${v.roundToInt()} ms") else "%.2f s".format(v / 1000f)
fun fmtHz(v: Float) = if (v < 1000f) "${v.roundToInt()} Hz" else "%.1f kHz".format(v / 1000f)
