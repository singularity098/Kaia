package io.github.singularity098.kaia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.AudioFile
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.FolderZip
import androidx.compose.material.icons.filled.GridView
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.Star
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.unit.dp
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.padLabel
import io.github.singularity098.kaia.ui.theme.Kaia
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

enum class FileKind { Folder, Audio, Program, Expansion, Preset, Other }

fun fileKind(f: File): FileKind {
    if (f.isDirectory) return FileKind.Folder
    val n = f.name.lowercase()
    return when {
        n.endsWith(".xpn") -> FileKind.Expansion
        n.endsWith(".kaiapreset") -> FileKind.Preset
        n.endsWith(".xpm") || n.endsWith(".pgm") -> FileKind.Program
        isAudioName(n) -> FileKind.Audio
        else -> FileKind.Other
    }
}

private val audioExtensions = setOf("wav", "aif", "aiff", "flac", "mp3", "ogg", "snd")
fun isAudioName(name: String) = name.substringAfterLast('.', "").lowercase() in audioExtensions

/** Natural order: "Kick 2" before "Kick 10" */
val naturalOrder = Comparator<String> { a, b ->
    var i = 0; var j = 0
    while (i < a.length && j < b.length) {
        val ca = a[i]; val cb = b[j]
        if (ca.isDigit() && cb.isDigit()) {
            var ei = i; while (ei < a.length && a[ei].isDigit()) ei++
            var ej = j; while (ej < b.length && b[ej].isDigit()) ej++
            val na = a.substring(i, ei).trimStart('0'); val nb = b.substring(j, ej).trimStart('0')
            if (na.length != nb.length) return@Comparator na.length - nb.length
            val c = na.compareTo(nb); if (c != 0) return@Comparator c
            i = ei; j = ej
        } else {
            val c = ca.lowercaseChar().compareTo(cb.lowercaseChar()); if (c != 0) return@Comparator c
            i++; j++
        }
    }
    (a.length - i) - (b.length - j)
}

fun listFolder(dir: File, kinds: Set<FileKind>): List<File> =
    (dir.listFiles() ?: emptyArray()).filter { !it.name.startsWith(".") && fileKind(it) in kinds }
        .sortedWith(compareBy<File> { !it.isDirectory }.thenComparator { a, b -> naturalOrder.compare(a.name, b.name) })

private val browsable = setOf(FileKind.Folder, FileKind.Audio, FileKind.Program, FileKind.Expansion, FileKind.Preset)

fun kindIcon(k: FileKind): ImageVector = when (k) {
    FileKind.Folder -> Icons.Default.Folder
    FileKind.Audio -> Icons.Default.AudioFile
    FileKind.Expansion -> Icons.Default.FolderZip
    FileKind.Program -> Icons.Default.GridView
    FileKind.Preset -> Icons.Default.Star
    FileKind.Other -> Icons.Default.AudioFile
}

/**
 * The Files tab: a plain folder browser over the device (never indexed or cached). Tap a sample to
 * hear it, a program, expansion or preset to load it; the menu puts samples on the selected pad.
 * The filter walks the whole folder once in the background and matches every word against the
 * file name or its folder path.
 */
@Composable
fun FilesScreen(modifier: Modifier = Modifier) {
    val selectedPad = KaiaStore.state.selectedPad
    FileBrowser(
        modifier, startFolder = KaiaStore.filesFolder(), kinds = browsable,
        onFolderChanged = { KaiaStore.setSetting("filesFolder", it.absolutePath) },
        onOpen = { f ->
            when (fileKind(f)) {
                FileKind.Audio -> Native.previewSample(f.absolutePath)
                FileKind.Preset -> KaiaStore.loadPreset(f.absolutePath)
                FileKind.Program, FileKind.Expansion -> KaiaStore.openFile(f.absolutePath)
                else -> {}
            }
        },
        menu = { f, close ->
            when (fileKind(f)) {
                FileKind.Audio -> {
                    KMenuItem("Play") { close(); Native.previewSample(f.absolutePath) }
                    KMenuItem("Put on pad ${padLabel(selectedPad)}") { close(); KaiaStore.assignSamples(selectedPad, listOf(f.absolutePath)) }
                    KMenuItem("Add as layer of ${padLabel(selectedPad)}") { close(); KaiaStore.assignSamples(selectedPad, listOf(f.absolutePath), mode = 1) }
                    KMenuItem("Play in Keys mode") { close(); KaiaStore.instrumentFromSample(f.absolutePath) }
                }
                FileKind.Folder -> {
                    KMenuItem("Open as kit (samples on pads)") { close(); KaiaStore.openFile(f.absolutePath) }
                    KMenuItem("Add to library folders") { close(); Native.addLibraryRoot(f.absolutePath) }
                }
                FileKind.Program -> {
                    KMenuItem("Open") { close(); KaiaStore.openFile(f.absolutePath) }
                    KMenuItem("Play in Keys mode (keygroup programs)") { close(); KaiaStore.instrumentProgram(f.absolutePath) }
                }
                else -> KMenuItem("Open") { close(); if (fileKind(f) == FileKind.Preset) KaiaStore.loadPreset(f.absolutePath) else KaiaStore.openFile(f.absolutePath) }
            }
        },
        trailing = { f ->
            if (fileKind(f) == FileKind.Audio) {
                SmallIcon(Icons.Default.PlayArrow, "Play") { Native.previewSample(f.absolutePath) }
            }
        },
    )
}

@Composable
fun SmallIcon(icon: ImageVector, description: String, tint: Color = Kaia.colors.textDim, onClick: () -> Unit) {
    IconButton(onClick, Modifier.size(40.dp)) { Icon(icon, description, Modifier.size(20.dp), tint = tint) }
}

@Composable
fun FileBrowser(
    modifier: Modifier = Modifier,
    startFolder: String,
    kinds: Set<FileKind>,
    onFolderChanged: (File) -> Unit = {},
    onOpen: (File) -> Unit,
    menu: (@Composable (File, () -> Unit) -> Unit)? = null,
    trailing: @Composable (File) -> Unit = {},
    header: @Composable () -> Unit = {},
    selected: Set<String> = emptySet(),
) {
    val c = Kaia.colors
    val root = remember { android.os.Environment.getExternalStorageDirectory() }
    var folder by remember { mutableStateOf(File(startFolder).takeIf { it.isDirectory } ?: root) }
    var entries by remember { mutableStateOf(emptyList<File>()) }
    var filter by remember { mutableStateOf("") }
    val results = remember { mutableStateListOf<File>() }
    var searching by remember { mutableStateOf(false) }
    var searchNote by remember { mutableStateOf("") }
    val scope = rememberCoroutineScope()
    var searchJob by remember { mutableStateOf<Job?>(null) }
    val listState = rememberLazyListState()

    LaunchedEffect(folder) {
        entries = withContext(Dispatchers.IO) { listFolder(folder, kinds) }
        listState.scrollToItem(0)
        onFolderChanged(folder)
    }

    // Filter: one walk of the folder per search text change (debounced), at most 300k files, 1000 results
    LaunchedEffect(filter, folder) {
        searchJob?.cancel()
        results.clear()
        val words = filter.lowercase().split(' ').filter { it.isNotBlank() }
        if (words.isEmpty()) { searching = false; return@LaunchedEffect }
        kotlinx.coroutines.delay(250)
        searching = true
        searchJob = scope.launch(Dispatchers.IO) {
            val found = ArrayList<File>()
            var visited = 0
            val base = folder.absolutePath.length
            val stack = ArrayDeque<File>().apply { add(folder) }
            while (stack.isNotEmpty() && isActive && visited < 300_000 && found.size < 1000) {
                val dir = stack.removeLast()
                val children = dir.listFiles() ?: continue
                for (f in children) {
                    if (f.name.startsWith(".")) continue
                    visited++
                    if (f.isDirectory) { stack.add(f); continue }
                    val k = fileKind(f)
                    if (k !in kinds || k == FileKind.Folder) continue
                    val rel = f.absolutePath.substring(base).lowercase()
                    if (words.all { rel.contains(it) }) found += f
                }
            }
            found.sortWith { a, b -> naturalOrder.compare(a.absolutePath, b.absolutePath) }
            withContext(Dispatchers.Main) {
                results.clear(); results.addAll(found)
                searching = false
                searchNote = if (found.size >= 1000) "First 1000 results" else if (visited >= 300_000) "Stopped after 300,000 files" else ""
            }
        }
    }

    Column(modifier) {
        header()
        Row(verticalAlignment = Alignment.CenterVertically) {
            SmallIcon(Icons.AutoMirrored.Filled.ArrowBack, "Up", c.text) { folder.parentFile?.takeIf { it.canRead() }?.let { folder = it } }
            SmallIcon(Icons.Default.Home, "Home", c.text) { folder = root }
            KText(folder.absolutePath.removePrefix(root.parent ?: "").ifEmpty { "/" }, Modifier.weight(1f).padding(start = 4.dp), color = c.textDim, style = Kaia.type.small)
        }
        SearchField(filter, { filter = it }, "Filter files below this folder", Modifier.fillMaxWidth().padding(vertical = 6.dp))
        if (filter.isNotBlank()) {
            KText(if (searching) "Searching…" else "${results.size} files" + if (searchNote.isNotEmpty()) " · $searchNote" else "",
                  style = Kaia.type.small, color = c.textDim, modifier = Modifier.padding(bottom = 4.dp))
        }
        val shown = if (filter.isBlank()) entries else results
        LazyColumn(Modifier.fillMaxSize(), state = listState) {
            items(shown, key = { it.absolutePath }) { f ->
                FileRow(f, if (filter.isBlank()) null else f.parentFile?.absolutePath?.removePrefix(folder.absolutePath)?.trimStart('/'),
                        f.absolutePath in selected,
                        onClick = { if (f.isDirectory) { filter = ""; folder = f } else onOpen(f) }, menu = menu, trailing = trailing)
            }
            if (shown.isEmpty() && filter.isBlank()) item {
                KText("Nothing here that Kaia can open.", Modifier.padding(16.dp), color = c.textDim)
            }
        }
    }
}

@Composable
private fun FileRow(
    f: File, subtitle: String?, isSelected: Boolean, onClick: () -> Unit,
    menu: (@Composable (File, () -> Unit) -> Unit)?, trailing: @Composable (File) -> Unit,
) {
    val c = Kaia.colors
    var menuOpen by remember { mutableStateOf(false) }
    val kind = fileKind(f)
    Box {
        Row(
            Modifier.fillMaxWidth().height(if (subtitle.isNullOrEmpty()) 48.dp else 56.dp).clip(RoundedCornerShape(6.dp))
                .background(if (isSelected) c.panelRaised else Color.Transparent)
                .combinedClickable(onClick = onClick, onLongClick = if (menu != null) ({ menuOpen = true }) else null)
                .padding(start = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Icon(kindIcon(kind), null, Modifier.size(20.dp), tint = if (kind == FileKind.Folder || isSelected) c.accent else c.textDim)
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                KText(f.name)
                if (!subtitle.isNullOrEmpty()) KText(subtitle, style = Kaia.type.tiny, color = c.textDim)
            }
            trailing(f)
            if (menu != null) SmallIcon(Icons.Default.MoreVert, "More") { menuOpen = true }
        }
        if (menu != null) KMenu(menuOpen, { menuOpen = false }) { menu(f) { menuOpen = false } }
    }
}

@Composable
fun SearchField(value: String, onChange: (String) -> Unit, hint: String, modifier: Modifier = Modifier) {
    val c = Kaia.colors
    Row(
        modifier.height(40.dp).clip(RoundedCornerShape(6.dp)).background(c.panelRaised).border(1.dp, c.outline, RoundedCornerShape(6.dp))
            .padding(horizontal = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Icon(Icons.Default.Search, null, Modifier.size(18.dp), tint = c.textDim)
        Spacer(Modifier.width(8.dp))
        Box(Modifier.weight(1f)) {
            if (value.isEmpty()) KText(hint, color = c.textDim)
            BasicTextField(value, onChange, Modifier.fillMaxWidth(), textStyle = Kaia.type.body.copy(color = c.text),
                           singleLine = true, cursorBrush = SolidColor(c.accent))
        }
        if (value.isNotEmpty()) SmallIcon(Icons.Default.Close, "Clear") { onChange("") }
    }
}

/** Picks audio files (several) or a folder, in a full-screen dialog. */
@Composable
fun FilePickerDialog(
    title: String, folderMode: Boolean, startFolder: String,
    onDismiss: () -> Unit, onPicked: (List<File>) -> Unit,
) {
    val c = Kaia.colors
    val picked = remember { mutableStateListOf<String>() }
    var current by remember { mutableStateOf(File(startFolder)) }
    androidx.compose.ui.window.Dialog(onDismiss, androidx.compose.ui.window.DialogProperties(usePlatformDefaultWidth = false)) {
        Column(Modifier.fillMaxSize().background(c.background).padding(16.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                KText(title, Modifier.weight(1f), style = Kaia.type.title)
                KButton("Cancel", onDismiss, compact = true)
                Spacer(Modifier.width(8.dp))
                if (folderMode) KButton("Use this folder", { onPicked(listOf(current)) }, selected = true, compact = true)
                else KButton(if (picked.isEmpty()) "Add" else "Add ${picked.size}", { onPicked(picked.map { File(it) }) },
                             selected = picked.isNotEmpty(), enabled = picked.isNotEmpty(), compact = true)
            }
            Spacer(Modifier.height(8.dp))
            FileBrowser(
                Modifier.weight(1f), startFolder,
                kinds = if (folderMode) setOf(FileKind.Folder) else setOf(FileKind.Folder, FileKind.Audio),
                onFolderChanged = { current = it },
                onOpen = { f ->
                    if (!folderMode) {
                        if (f.absolutePath in picked) picked.remove(f.absolutePath) else picked.add(f.absolutePath)
                        Native.previewSample(f.absolutePath)
                    }
                },
                selected = picked.toSet(),
            )
        }
    }
}
