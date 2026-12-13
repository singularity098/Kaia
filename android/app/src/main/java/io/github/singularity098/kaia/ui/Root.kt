package io.github.singularity098.kaia.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.filled.LibraryBooks
import androidx.compose.material.icons.filled.ChevronLeft
import androidx.compose.material.icons.filled.ChevronRight
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.GridView
import androidx.compose.material.icons.filled.Loop
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Tune
import androidx.compose.material3.Icon
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.noteShort
import io.github.singularity098.kaia.engine.padLabel
import io.github.singularity098.kaia.ui.theme.Kaia

enum class Panel(val title: String, val icon: ImageVector) {
    Pads("Pads", Icons.Default.GridView),
    Edit("Pad", Icons.Default.Tune),
    Loop("Loop", Icons.Default.Loop),
    Library("Library", Icons.AutoMirrored.Filled.LibraryBooks),
    Files("Files", Icons.Default.Folder),
    Programs("Programs", Icons.Default.GridView),
    Settings("Settings", Icons.Default.Settings),
}

@Composable
fun KaiaRoot() {
    val c = Kaia.colors
    // The per-frame poll: pad activity, MIDI note, loop playhead (read where they're drawn)
    LaunchedEffect(Unit) { while (true) withFrameNanos { KaiaStore.onFrame(it) } }

    Box(
        Modifier.fillMaxSize().background(c.background)
            .drawBehind {
                // the gradient themes' corner glows
                if (c.gradient) {
                    drawRect(Brush.radialGradient(listOf(c.glowA, Color.Transparent), Offset(size.width, 0f), size.maxDimension * 0.7f))
                    drawRect(Brush.radialGradient(listOf(c.glowB, Color.Transparent), Offset(0f, size.height), size.maxDimension * 0.7f))
                }
            }
            .windowInsetsPadding(WindowInsets.safeDrawing),
    ) {
        BoxWithConstraints(Modifier.fillMaxSize()) {
            val wide = maxWidth >= 600.dp && maxWidth > maxHeight * 1.15f
            if (wide) WideLayout() else CompactLayout(tablet = maxWidth >= 600.dp)
        }
        if (c.def.scanlines) Canvas(Modifier.fillMaxSize()) {
            var y = 0f
            while (y < size.height) { drawRect(Color.Black.copy(alpha = 0.10f), Offset(0f, y), Size(size.width, 1f)); y += 3f }
        }
    }
    PadMenuHost()
    KeysMenuHost()
}

// ----------------------------------------------------------------------------------------------
// Tablets and landscape: the desktop's layout. Pads on the left, a panel on the right.

@Composable
private fun WideLayout() {
    var panel by rememberSaveable { mutableStateOf(Panel.Edit) }
    Column(Modifier.fillMaxSize().padding(horizontal = 12.dp)) {
        Header(panel, { panel = it }, wide = true)
        Row(Modifier.weight(1f).padding(vertical = 8.dp)) {
            Column(Modifier.weight(0.44f).fillMaxHeight()) {
                BankBar(Modifier.fillMaxWidth().padding(bottom = 8.dp))
                PadGrid(Modifier.weight(1f).fillMaxWidth())
            }
            Spacer(Modifier.width(12.dp))
            val c = Kaia.colors
            Box(Modifier.weight(0.56f).fillMaxHeight().panel(c).padding(14.dp)) {
                when (panel) {
                    Panel.Edit, Panel.Pads -> PadEditor(Modifier.fillMaxSize().verticalScroll(rememberScrollState()))
                    Panel.Loop -> LoopScreen(Modifier.fillMaxSize())
                    Panel.Library -> LibraryScreen(Modifier.fillMaxSize())
                    Panel.Files -> FilesScreen(Modifier.fillMaxSize())
                    Panel.Programs -> ProgramsScreen(Modifier.fillMaxSize())
                    Panel.Settings -> SettingsScreen(Modifier.fillMaxSize())
                }
            }
        }
        Footer()
    }
}

// ----------------------------------------------------------------------------------------------
// Phones (and tablets held upright): one screen at a time, navigation at the bottom

@Composable
private fun CompactLayout(tablet: Boolean) {
    val c = Kaia.colors
    var panel by rememberSaveable { mutableStateOf(Panel.Pads) }
    var overlay by rememberSaveable { mutableStateOf<Panel?>(null) }
    BackHandler(overlay != null || panel != Panel.Pads) { if (overlay != null) overlay = null else panel = Panel.Pads }

    Column(Modifier.fillMaxSize()) {
        val o = overlay
        if (o != null) {
            Row(Modifier.fillMaxWidth().height(56.dp).padding(horizontal = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                SmallIcon(Icons.AutoMirrored.Filled.ArrowBack, "Back", c.text) { overlay = null }
                KText(o.title, style = Kaia.type.title)
            }
            Box(Modifier.weight(1f).padding(horizontal = 12.dp)) {
                if (o == Panel.Programs) ProgramsScreen(Modifier.fillMaxSize()) else SettingsScreen(Modifier.fillMaxSize())
            }
            return@Column
        }

        CompactHeader(onPrograms = { overlay = Panel.Programs }, onSettings = { overlay = Panel.Settings })
        Box(Modifier.weight(1f).padding(horizontal = 12.dp)) {
            when (panel) {
                Panel.Pads -> Column(Modifier.fillMaxSize()) {
                    BankBar(Modifier.fillMaxWidth().padding(top = 4.dp, bottom = 8.dp))
                    PadGrid(Modifier.fillMaxWidth().weight(1f))
                    MidiAndStatus(Modifier.padding(vertical = 8.dp))
                }
                Panel.Edit -> PadEditor(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(top = 8.dp), compact = !tablet)
                Panel.Loop -> LoopScreen(Modifier.fillMaxSize().padding(top = 8.dp), compact = !tablet)
                Panel.Library -> LibraryScreen(Modifier.fillMaxSize().padding(top = 8.dp), wide = tablet)
                Panel.Files -> FilesScreen(Modifier.fillMaxSize().padding(top = 8.dp))
                else -> {}
            }
        }
        Row(Modifier.fillMaxWidth().background(c.panel).height(64.dp), verticalAlignment = Alignment.CenterVertically) {
            for (p in listOf(Panel.Pads, Panel.Edit, Panel.Loop, Panel.Library, Panel.Files)) {
                val sel = p == panel
                Column(Modifier.weight(1f).fillMaxHeight().plainClickable { panel = p },
                       horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.Center) {
                    Box(Modifier.width(56.dp).height(30.dp).clip(RoundedCornerShape(15.dp)).background(if (sel) c.panelRaised else Color.Transparent),
                        contentAlignment = Alignment.Center) {
                        Icon(p.icon, p.title, Modifier.size(22.dp), tint = if (sel) c.accent else c.textDim)
                    }
                    if (sel) InkText(p.title, style = Kaia.type.tiny) else KText(p.title, style = Kaia.type.tiny, color = c.textDim)
                }
            }
        }
    }
}

@Composable
private fun CompactHeader(onPrograms: () -> Unit, onSettings: () -> Unit) {
    val c = Kaia.colors
    val kit = KaiaStore.kit
    val state = KaiaStore.state
    Row(Modifier.fillMaxWidth().height(60.dp).padding(start = 12.dp, end = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        PadLogo(Modifier.size(width = 22.dp, height = 28.dp))
        Spacer(Modifier.width(12.dp))
        Column(Modifier.weight(1f).plainClickable(onPrograms)) {
            KText(kit.name.ifEmpty { "Kaia" }, style = Kaia.type.label.copy(fontSize = 16.sp))
            KText(programLine(), style = Kaia.type.tiny, color = c.textDim)
        }
        if (state.programs.size > 1) {
            SmallIcon(Icons.Default.ChevronLeft, "Previous program", c.text) { KaiaStore.stepProgram(-1) }
            SmallIcon(Icons.Default.ChevronRight, "Next program", c.text) { KaiaStore.stepProgram(1) }
        }
        SmallIcon(Icons.Default.Settings, "Settings", c.text, onSettings)
    }
    LoadingBar()
}

@Composable
private fun programLine(): String {
    val kit = KaiaStore.kit
    val state = KaiaStore.state
    return buildList {
        if (kit.format.isNotEmpty()) add(kit.format)
        if (state.programs.isNotEmpty() && state.currentProgram >= 0) add("${state.currentProgram + 1} / ${state.programs.size}")
        if (state.pack.title.isNotEmpty()) add("in ${state.pack.title}")
    }.joinToString("   ")
}

@Composable
private fun LoadingBar() {
    val c = Kaia.colors
    val live = KaiaStore.live
    Box(Modifier.fillMaxWidth().height(2.dp)) {
        if (live.loading) Box(Modifier.fillMaxHeight().fillMaxWidth(live.loadProgress.coerceIn(0.02f, 1f)).background(c.inkHorizontal))
    }
}

// ----------------------------------------------------------------------------------------------

@Composable
private fun Header(panel: Panel, onPanel: (Panel) -> Unit, wide: Boolean) {
    val c = Kaia.colors
    val kit = KaiaStore.kit
    val state = KaiaStore.state
    Column {
        Row(Modifier.fillMaxWidth().height(64.dp), verticalAlignment = Alignment.CenterVertically) {
            PadLogo(Modifier.size(width = 26.dp, height = 33.dp))
            Spacer(Modifier.width(10.dp))
            KText("KAIA", style = Kaia.type.style(22f, weight = FontWeight.Light).copy(letterSpacing = 4.sp))
            Spacer(Modifier.width(20.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                for (p in listOf(Panel.Edit, Panel.Loop, Panel.Files, Panel.Library, Panel.Programs)) {
                    KButton(p.title, { onPanel(if (panel == p && p != Panel.Edit) Panel.Edit else p) }, selected = panel == p, compact = true)
                }
                KButton("", { KaiaStore.stepProgram(-1) }, icon = Icons.Default.ChevronLeft, compact = true, enabled = state.programs.size > 1)
                KButton("", { KaiaStore.stepProgram(1) }, icon = Icons.Default.ChevronRight, compact = true, enabled = state.programs.size > 1)
            }
            Spacer(Modifier.width(14.dp))
            Box(Modifier.size(40.dp).clip(RoundedCornerShape(4.dp)).plainClickable { onPanel(Panel.Programs) }, contentAlignment = Alignment.Center) {
                val img = KaiaStore.packImage
                if (img != null) Image(img, null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop) else PadGridIcon(Modifier.fillMaxSize())
            }
            Spacer(Modifier.width(10.dp))
            Column(Modifier.weight(1f).plainClickable { onPanel(Panel.Programs) }) {
                KText(kit.name.ifEmpty { "Kaia" }, style = Kaia.type.title)
                KText(programLine(), style = Kaia.type.small, color = c.textDim)
            }
            KButton("", { onPanel(if (panel == Panel.Settings) Panel.Edit else Panel.Settings) }, icon = Icons.Default.Settings,
                    selected = panel == Panel.Settings, compact = true)
        }
        LoadingBar()
    }
}

@Composable
private fun Footer() {
    Row(Modifier.fillMaxWidth().heightIn(min = 52.dp).padding(bottom = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        MidiAndStatus(Modifier.weight(1f))
    }
}

/** Stop, the last MIDI note, the status line and the voice count (the desktop's footer) */
@Composable
private fun MidiAndStatus(modifier: Modifier = Modifier) {
    val c = Kaia.colors
    val live = KaiaStore.live
    val state = KaiaStore.state
    Row(modifier, verticalAlignment = Alignment.CenterVertically) {
        KButton("Stop", { Native.panic(); KaiaStore.setLoopPlaying(false) }, compact = true)
        Spacer(Modifier.width(8.dp))
        Row(Modifier.height(36.dp).clip(RoundedCornerShape(6.dp)).background(c.panelRaised)
                .then(if (state.learnPad >= 0) Modifier.inkOutline(c) else Modifier).padding(horizontal = 10.dp),
            verticalAlignment = Alignment.CenterVertically) {
            KText("MIDI", style = Kaia.type.tiny.copy(fontWeight = FontWeight.Bold), color = c.textDim)
            Spacer(Modifier.width(8.dp))
            if (live.lastNoteSeq > 0) {
                KText("${live.lastNote}", style = Kaia.type.label.copy(fontSize = 17.sp))
                Spacer(Modifier.width(6.dp))
                KText("${noteShort(live.lastNote)} vel ${live.lastVelocity}", style = Kaia.type.tiny, color = c.textDim)
            } else KText("--", color = c.textDim)
        }
        Spacer(Modifier.width(10.dp))
        KText(state.status, Modifier.weight(1f), style = Kaia.type.small, color = if (state.statusError) c.error else c.textDim, maxLines = 2)
        KText("${live.voices} voices", style = Kaia.type.small, color = c.textDim)
    }
}

// ----------------------------------------------------------------------------------------------
// The logo: a K built from pads (stem in the text colour, arms lit in the accent)

private val logoArms = setOf(0 to 3, 1 to 2, 2 to 1, 3 to 2, 4 to 3)

@Composable
fun PadLogo(modifier: Modifier = Modifier) {
    val c = Kaia.colors
    Canvas(modifier.aspectRatio(108f / 136f)) {
        val unit = size.width / 108f
        for (row in 0 until 5) for (col in 0 until 4) {
            val color: Any = when {
                col == 0 -> c.text
                (row to col) in logoArms -> if (c.gradient) c.inkAt((row + col) / 7f) else c.accent
                else -> c.panelRaised
            }
            drawRoundRect(color as Color, Offset(col * 28f * unit, row * 28f * unit), Size(24f * unit, 24f * unit), CornerRadius(5f * unit))
        }
    }
}

@Composable
private fun PadGridIcon(modifier: Modifier) {
    val c = Kaia.colors
    Canvas(modifier) {
        val cell = size.width / 4f
        for (r in 0 until 4) for (col in 0 until 4)
            drawRoundRect(c.inkAt((r + col) / 6f).copy(alpha = 0.8f), Offset(col * cell + 1f, r * cell + 1f), Size(cell - 2f, cell - 2f), CornerRadius(2f))
    }
}

// ----------------------------------------------------------------------------------------------
// The pad menu (the bank bar's menu button)

object PadMenu {
    var pad by mutableIntStateOf(-1)
    fun open(p: Int) { pad = p }
}

@Composable
private fun PadMenuHost() {
    val p = PadMenu.pad
    if (p < 0) return
    val c = Kaia.colors
    val pad = KaiaStore.kit.pads.getOrNull(p) ?: run { PadMenu.pad = -1; return }
    var renaming by remember { mutableStateOf(false) }
    var adding by remember { mutableStateOf(false) }
    var cloning by remember { mutableStateOf(false) }
    val close = { PadMenu.pad = -1 }
    val sources = KaiaStore.kit.pads.filter { it.index != p && it.layers.isNotEmpty() }
    if (cloning) {
        KDialog(close, "Clone onto ${padLabel(p)}", {
            Column(Modifier.heightIn(max = 420.dp).verticalScroll(rememberScrollState())) {
                KText("Copies the pad's samples and settings; ${padLabel(p)} keeps its note.",
                      color = c.textDim, style = Kaia.type.small, maxLines = 3, modifier = Modifier.padding(bottom = 8.dp))
                var lastBank = -1
                for (src in sources) {
                    val bank = src.index / 16
                    if (bank != lastBank && !src.isKeygroup) {
                        lastBank = bank
                        KText("Bank ${'A' + bank}", color = c.textDim, style = Kaia.type.small,
                              modifier = Modifier.padding(top = 8.dp, bottom = 2.dp, start = 8.dp))
                    }
                    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp))
                            .plainClickable { KaiaStore.clonePad(p, src.index); close() }
                            .padding(vertical = 10.dp, horizontal = 8.dp)) {
                        KText(src.label, color = c.accent, modifier = Modifier.width(56.dp))
                        KText(src.displayName, maxLines = 1)
                    }
                }
            }
        }) { KButton("Cancel", close) }
        return
    }
    if (renaming) { TextPrompt("Rename pad ${pad.label}", pad.name, "Rename", close, { KaiaStore.editPad(p, "name" to it); close() }); return }
    if (adding) {
        FilePickerDialog("Samples for ${pad.label}", false, KaiaStore.filesFolder(), close) { files ->
            if (files.isNotEmpty()) KaiaStore.assignSamples(p, files.map { it.absolutePath }, mode = if (pad.layers.isEmpty()) 0 else 1)
            close()
        }
        return
    }
    KDialog(close, "${padLabel(p)}  ${pad.displayName}", {
        Column {
            @Composable fun item(text: String, enabled: Boolean = true, action: () -> Unit) {
                Box(Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp)).plainClickable { if (enabled) action() }.padding(vertical = 12.dp, horizontal = 8.dp)) {
                    KText(text, color = if (enabled) c.text else c.textDim)
                }
            }
            item("Add samples…") { adding = true }
            item("Rename…") { renaming = true }
            item(if (KaiaStore.state.learnPad == p) "Cancel MIDI Learn" else "MIDI Learn (hit a drum to play this pad)") {
                if (KaiaStore.state.learnPad == p) Native.cancelLearn() else Native.startLearn(p)
                KaiaStore.refreshState(); close()
            }
            item("Forget learned notes", KaiaStore.state.triggers.learned.any { it.second == p }) { KaiaStore.triggers { Native.forgetLearned(p) }; close() }
            item(if (pad.mute) "Unmute" else "Mute") { KaiaStore.editPad(p, "mute" to !pad.mute); close() }
            item(if (pad.solo) "Unsolo" else "Solo") { KaiaStore.editPad(p, "solo" to !pad.solo); close() }
            item("Copy pad", pad.layers.isNotEmpty()) { KaiaStore.copyPad(p); close() }
            item("Paste pad", KaiaStore.hasCopiedPad()) { KaiaStore.pastePad(p); close() }
            item("Clone another pad…", sources.isNotEmpty()) { cloning = true }
            item("Clear pad", pad.layers.isNotEmpty()) { KaiaStore.editPad(p, "clear" to true); close() }
        }
    }) { KButton("Close", close) }
}
