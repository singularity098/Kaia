package io.github.singularity098.kaia.ui

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.FolderZip
import androidx.compose.material.icons.filled.GridView
import androidx.compose.material3.Icon
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.unit.dp
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.ui.theme.Kaia

/** The programs of the open pack (expansion or folder), the pack's details, presets and kit actions. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun ProgramsScreen(modifier: Modifier = Modifier) {
    val c = Kaia.colors
    val state = KaiaStore.state
    val kit = KaiaStore.kit
    var savingPreset by remember { mutableStateOf(false) }
    var relinking by remember { mutableStateOf(false) }
    var confirmNew by remember { mutableStateOf(false) }
    var showRecents by remember { mutableStateOf(false) }
    var presetError by remember { mutableStateOf("") }
    val listState = rememberLazyListState()
    LaunchedEffect(state.currentProgram) { if (state.currentProgram >= 0) listState.animateScrollToItem(maxOf(0, state.currentProgram - 3)) }

    Column(modifier) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(72.dp).clip(RoundedCornerShape(6.dp)).background(c.panelRaised), contentAlignment = Alignment.Center) {
                val img = KaiaStore.packImage
                if (img != null) Image(img, null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
                else PadLogo(Modifier.size(40.dp))
            }
            Spacer(Modifier.width(14.dp))
            Column(Modifier.weight(1f)) {
                KText(state.pack.title.ifEmpty { kit.name.ifEmpty { "No pack open" } }, style = Kaia.type.title)
                if (state.pack.manufacturer.isNotEmpty()) KText(state.pack.manufacturer, color = c.textDim)
                KText(listOf(kit.format, "${kit.samples} samples", if (kit.missing > 0) "${kit.missing} missing" else "").filter { it.isNotEmpty() }.joinToString(" · "),
                      style = Kaia.type.small, color = if (kit.missing > 0) c.warning else c.textDim)
            }
        }
        if (state.pack.description.isNotEmpty()) KText(state.pack.description, Modifier.padding(top = 8.dp), style = Kaia.type.small, color = c.textDim, maxLines = 4)
        Spacer(Modifier.height(10.dp))
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            KButton("Recent…", { showRecents = true }, compact = true)
            KButton("Save as preset…", { presetError = ""; savingPreset = true }, compact = true)
            KButton("Relink missing…", { relinking = true }, compact = true, enabled = kit.missing > 0)
            KButton("New empty kit", { confirmNew = true }, compact = true)
        }
        if (state.warnings.isNotEmpty()) {
            Spacer(Modifier.height(8.dp))
            Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp)).background(c.panelRaised).padding(10.dp)) {
                KText("Warnings", style = Kaia.type.label, color = c.warning)
                for (w in state.warnings.take(6)) KText(w, style = Kaia.type.small, color = c.textDim, maxLines = 2)
                if (state.warnings.size > 6) KText("… and ${state.warnings.size - 6} more", style = Kaia.type.small, color = c.textDim)
            }
        }
        Spacer(Modifier.height(10.dp))
        if (state.programs.isEmpty()) {
            KText("Open an MPC expansion (.xpn), program (.xpm, .pgm) or folder from the Library or Files tab: its programs are listed here.",
                  color = c.textDim, maxLines = 4)
        } else {
            KText("PROGRAMS (${state.programs.size})", style = Kaia.type.tiny.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold), color = c.textDim)
            LazyColumn(Modifier.fillMaxSize(), state = listState) {
                var lastFolder = ""
                itemsIndexed(state.programs, key = { i, p -> "$i:${p.location}" }) { i, p ->
                    val current = i == state.currentProgram
                    Column {
                        if (p.folder.isNotEmpty() && (i == 0 || state.programs[i - 1].folder != p.folder))
                            KText(p.folder, Modifier.padding(top = 10.dp, bottom = 2.dp, start = 4.dp), style = Kaia.type.tiny, color = c.textDim)
                        Row(
                            Modifier.fillMaxWidth().height(46.dp).clip(RoundedCornerShape(6.dp))
                                .background(if (current) c.panelRaised else Color.Transparent)
                                .then(if (current && c.gradient) Modifier.inkOutline(c) else Modifier)
                                .plainClickable { KaiaStore.loadProgramAt(i) }.padding(horizontal = 10.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Icon(if (p.archive) Icons.Default.FolderZip else Icons.Default.GridView, null, Modifier.size(18.dp),
                                 tint = if (current) c.accent else c.textDim)
                            Spacer(Modifier.width(12.dp))
                            if (current) InkText(p.name, style = Kaia.type.body) else KText(p.name)
                        }
                    }
                    lastFolder = p.folder
                }
            }
        }
    }

    if (savingPreset) TextPrompt("Save preset", kit.name, "Save", { savingPreset = false }, { name ->
        val err = KaiaStore.savePreset(name)
        if (err.isEmpty()) savingPreset = false else presetError = err
    }, hint = presetError.ifEmpty { "The preset refers to the samples where they are; nothing is copied." })
    if (relinking) FilePickerDialog("Folder to search for the missing samples", true, KaiaStore.filesFolder(), { relinking = false }) { picked ->
        relinking = false
        picked.firstOrNull()?.let { KaiaStore.relink(it.absolutePath) }
    }
    if (showRecents) RecentDialog { showRecents = false }
    if (confirmNew) ConfirmDialog("New empty kit", "Start an empty kit? The current one is replaced (save it as a preset first to keep it).", "New kit",
                                  { confirmNew = false }) { confirmNew = false; KaiaStore.newEmptyKit() }
}

/** Programs, expansions and folders opened lately (from the Files tab here, or the desktop's Open menu). */
@Composable
private fun RecentDialog(close: () -> Unit) {
    val c = Kaia.colors
    val recents = remember { KaiaStore.recents().map { java.io.File(it) } }
    KDialog(close, "Recent", {
        Column(Modifier.heightIn(max = 420.dp).verticalScroll(rememberScrollState())) {
            if (recents.isEmpty()) KText("Programs, expansions and folders you open from the Files tab are listed here.", color = c.textDim, maxLines = 3)
            for (f in recents) {
                val exists = remember(f) { f.exists() }
                Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp))
                        .plainClickable { if (exists) { KaiaStore.openFile(f.absolutePath); close() } }
                        .padding(vertical = 8.dp, horizontal = 8.dp)) {
                    KText(f.name, color = if (exists) c.text else c.textDim, maxLines = 1)
                    KText(f.parent.orEmpty() + if (exists) "" else " (not found)", style = Kaia.type.small, color = c.textDim, maxLines = 1)
                }
            }
        }
    }) { KButton("Close", close) }
}
