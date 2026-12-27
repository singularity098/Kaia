package io.github.singularity098.kaia.ui

import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import android.graphics.BitmapFactory
import android.util.LruCache
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyGridState
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ViewList
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.ExpandLess
import androidx.compose.material.icons.filled.ExpandMore
import androidx.compose.material.icons.filled.GridView
import androidx.compose.material.icons.filled.Lock
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Star
import androidx.compose.material.icons.filled.StarBorder
import androidx.compose.material.icons.filled.Stop
import androidx.compose.material3.Icon
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import io.github.singularity098.kaia.engine.Json
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.LibraryItem
import io.github.singularity098.kaia.engine.LibraryPackInfo
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.PresetInfo
import io.github.singularity098.kaia.engine.ProgramPadInfo
import io.github.singularity098.kaia.engine.padLabel
import io.github.singularity098.kaia.ui.theme.Kaia
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject

private data class PackContents(val programs: List<LibraryItem>, val samples: List<LibraryItem>)

/** Pack covers, downscaled, shared by the list and the tiles */
private object Covers {
    val cache = LruCache<String, ImageBitmap>(160)
    val missing = HashSet<String>()

    fun load(path: String): ImageBitmap? {
        cache.get(path)?.let { return it }
        if (synchronized(missing) { path in missing }) return null
        val bytes = Native.packArtwork(path)
        val bmp = bytes?.let {
            val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            BitmapFactory.decodeByteArray(it, 0, it.size, bounds)
            var sample = 1
            while (bounds.outWidth / sample > 512 || bounds.outHeight / sample > 512) sample *= 2
            BitmapFactory.decodeByteArray(it, 0, it.size, BitmapFactory.Options().apply { inSampleSize = sample })?.asImageBitmap()
        }
        if (bmp == null) synchronized(missing) { missing += path } else cache.put(path, bmp)
        return bmp
    }
}

/**
 * What the Library tab shows (open packs, search, tile pack, scroll positions). Kept for the
 * life of the process, outside composition, so switching to another tab and back (or rotating
 * between the phone and tablet layouts) returns to the same view.
 */
private object LibraryView {
    var query by mutableStateOf("")
    var favOnly by mutableStateOf(false)
    var openPack by mutableStateOf("")          // its file: a rescan may give it another index
    val expanded = mutableStateMapOf<String, Boolean>()
    val listState = LazyListState()
    val searchState = LazyListState()
    val tileState = LazyGridState()
    val packState = LazyListState()
    /** Pack contents read while building the list (not state), valid for one library version */
    var contents = HashMap<Int, PackContents>()
    var contentsVersion = -1
    /** Deleting programs from an .xpn (the dialog), kept here so the work finishes even if the tab changes */
    var deleting by mutableStateOf<DeleteJob?>(null)
    var renaming by mutableStateOf<RenameJob?>(null)
    val scope = MainScope()
}

/**
 * Deleting programs from an .xpn: pick them (ticks), then a warning, with the option to delete the
 * samples only they use. The archive is checked and rewritten on a background thread (XpnEditor).
 */
private class DeleteJob(val pack: LibraryPackInfo, preselected: Collection<String>) {
    enum class Stage { Choose, Checking, Confirm, Working, Failed }
    val ticked = mutableStateMapOf<String, Boolean>().apply { preselected.forEach { put(it, true) } }
    var stage by mutableStateOf(Stage.Choose)
    var chosen: List<String> = emptyList()
    var plan by mutableStateOf<JSONObject?>(null)
    var withOrphans by mutableStateOf(false)
    var error by mutableStateOf("")
    var progress by mutableStateOf(0f)
    val busy get() = stage == Stage.Checking || stage == Stage.Working

    fun check(programs: List<String>) {
        chosen = programs
        stage = Stage.Checking
        LibraryView.scope.launch {
            val p = withContext(Dispatchers.IO) { JSONObject(Native.xpnDeletePlan(pack.file, JSONArray(programs).toString())) }
            plan = p
            withOrphans = false
            val e = p.optString("error")
            if (e.isNotEmpty()) { error = e; stage = Stage.Failed } else stage = Stage.Confirm
        }
    }

    fun run() {
        stage = Stage.Working
        progress = 0f
        val orphans = withOrphans && plan?.optBoolean("canDeleteOrphans") == true
        LibraryView.scope.launch {
            val poll = launch { while (true) { progress = Native.xpnProgress(); delay(100) } }
            val e = withContext(Dispatchers.IO) { Native.xpnDeletePrograms(pack.file, JSONArray(chosen).toString(), orphans) }
            poll.cancel()
            if (e.isEmpty()) {
                Native.rescanLibrary()
                LibraryView.deleting = null
            } else { error = e; stage = Stage.Failed }
        }
    }
}

/** Renaming a program of an .xpn: the archive is rewritten on a background thread (XpnEditor). */
private class RenameJob(val file: String, val entry: String, val oldName: String) {
    var name by mutableStateOf(oldName)
    var error by mutableStateOf("")
    var working by mutableStateOf(false)
    var progress by mutableStateOf(0f)

    fun run() {
        working = true
        progress = 0f
        error = ""
        LibraryView.scope.launch {
            val poll = launch { while (true) { progress = Native.xpnProgress(); delay(100) } }
            val r = withContext(Dispatchers.IO) { JSONObject(Native.xpnRenameProgram(file, entry, name)) }
            poll.cancel()
            error = r.optString("error")
            working = false
            if (error.isEmpty()) {
                Native.programRenamed(file, entry, r.optString("entry"))
                Native.rescanLibrary()
                LibraryView.renaming = null
            }
        }
    }
}

/**
 * The Library tab: the packs found in the library folder (expansions, program folders, sample
 * folders), presets above them. Tap a program to load it, a sample or a program's pad to hear it;
 * the menus put them on the selected pad. Search words and the star filter show flat results.
 */
@Composable
fun LibraryScreen(modifier: Modifier = Modifier, wide: Boolean = true) {
    val c = Kaia.colors
    val version = KaiaStore.libraryVersion
    LaunchedEffect(Unit) { Native.ensureLibraryScanned() }
    val status = remember(version) { KaiaStore.libraryStatus() }
    val packs = remember(version) { KaiaStore.libraryPacks() }
    val presets = remember(KaiaStore.filesVersion) { KaiaStore.presets() }
    val view = LibraryView
    var query by view::query
    var favOnly by view::favOnly
    var tiles by remember { mutableStateOf(KaiaStore.setting("libraryView", "list") == "tiles") }
    var choosingFolder by remember { mutableStateOf(false) }
    var managingFolders by remember { mutableStateOf(false) }
    var menuOpen by remember { mutableStateOf(false) }
    var favVersion by remember { mutableStateOf(0) }
    val expanded = view.expanded
    if (view.contentsVersion != version) { view.contents = HashMap(); view.contentsVersion = version }
    val contents = view.contents

    Column(modifier) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            SearchField(query, { query = it; view.searchState.requestScrollToItem(0) }, "Search programs and samples", Modifier.weight(1f))
            SmallIcon(if (favOnly) Icons.Default.Star else Icons.Default.StarBorder, "Favourites", if (favOnly) c.accent else c.textDim) {
                favOnly = !favOnly; view.searchState.requestScrollToItem(0)
            }
            SmallIcon(if (tiles) Icons.AutoMirrored.Filled.ViewList else Icons.Default.GridView, "View") {
                tiles = !tiles; KaiaStore.setSetting("libraryView", if (tiles) "tiles" else "list")
            }
            Box {
                SmallIcon(Icons.Default.MoreVert, "More") { menuOpen = true }
                KMenu(menuOpen, { menuOpen = false }) {
                    KMenuItem("Add library folder…") { menuOpen = false; choosingFolder = true }
                    KMenuItem("Library folders (${status.roots.size})…", enabled = status.roots.isNotEmpty()) { menuOpen = false; managingFolders = true }
                    KMenuItem("Rescan", enabled = status.roots.isNotEmpty()) { menuOpen = false; Native.rescanLibrary() }
                    KMenuItem("Collapse all") { menuOpen = false; expanded.clear() }
                    if (tiles) for (n in 2..4) KMenuItem("$n columns", selected = KaiaStore.setting("libraryColumns", "3") == "$n") {
                        menuOpen = false; KaiaStore.setSetting("libraryColumns", "$n"); favVersion++
                    }
                }
            }
        }
        val line = when {
            status.roots.isEmpty() -> ""
            status.scanning -> status.status
            else -> (if (status.roots.size > 1) "${status.roots.size} folders · " else "") +
                    "${status.packs} packs · ${status.programs} programs · ${status.samples} samples"
        }
        if (line.isNotEmpty()) KText(line, Modifier.padding(vertical = 6.dp), style = Kaia.type.small, color = c.textDim)

        if (status.roots.isEmpty()) {
            Column(Modifier.fillMaxSize().padding(24.dp), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.Center) {
                KText("Add the folders that hold your MPC expansions, programs and samples (as many as you like).", color = c.textDim, maxLines = 3, align = TextAlign.Center)
                Spacer(Modifier.height(16.dp))
                KButton("Add library folder", { choosingFolder = true }, selected = true)
                KText("Kaia only reads it: nothing in your library is changed unless you delete or rename programs in an expansion.", Modifier.padding(top = 12.dp), style = Kaia.type.small, color = c.textDim, maxLines = 2)
            }
        } else if (query.isNotBlank() || favOnly) {
            val results by produceState<PackContents?>(null, query, favOnly, version, favVersion) {
                value = withContext(Dispatchers.IO) {
                    val o = JSONObject(Native.librarySearch(query, favOnly, 500))
                    PackContents(LibraryItem.list(o.optJSONArray("programs")), LibraryItem.list(o.optJSONArray("samples")))
                }
            }
            val r = results
            LazyColumn(Modifier.fillMaxSize(), state = view.searchState) {
                if (r == null) item { KText("Searching…", Modifier.padding(12.dp), color = c.textDim) }
                else {
                    if (r.programs.isEmpty() && r.samples.isEmpty()) item { KText("Nothing found.", Modifier.padding(12.dp), color = c.textDim) }
                    if (r.programs.isNotEmpty()) {
                        item { Heading("Programs (${r.programs.size})") }
                        programRows(r.programs, packs, expanded, showPack = true) { favVersion++ }
                    }
                    if (r.samples.isNotEmpty()) {
                        item { Heading("Samples (${r.samples.size})") }
                        items(r.samples, key = { "s" + it.key }) { SampleRow(it, showPack = true) { favVersion++ } }
                    }
                }
            }
        } else if (tiles) {
            val columns = remember(favVersion) { KaiaStore.setting("libraryColumns", if (wide) "3" else "2").toIntOrNull()?.coerceIn(2, 4) ?: 3 }
            var openPack by view::openPack
            val shownPack = packs.firstOrNull { it.file == openPack }
            if (shownPack != null) {
                Column(Modifier.fillMaxSize()) {
                    KButton("All packs", { openPack = "" }, compact = true)
                    Spacer(Modifier.height(6.dp))
                    LazyColumn(Modifier.fillMaxSize(), state = view.packState) {
                        packRows(shownPack, expanded, contents, packs, forceOpen = true) { favVersion++ }
                    }
                }
            } else {
                LazyVerticalGrid(GridCells.Fixed(columns), Modifier.fillMaxSize(), state = view.tileState,
                                 horizontalArrangement = Arrangement.spacedBy(10.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    items(packs, key = { it.file }) { p ->
                        PackTile(p) { openPack = p.file; view.packState.requestScrollToItem(0) }
                    }
                }
            }
        } else {
            LazyColumn(Modifier.fillMaxSize(), state = view.listState) {
                if (presets.isNotEmpty()) {
                    val open = expanded["presets"] == true
                    item(key = "presets") { Heading("My presets (${presets.size})", open) { expanded["presets"] = !open } }
                    if (open) items(presets, key = { "p" + it.path }) { PresetRow(it) }
                }
                for (p in packs) packRows(p, expanded, contents, packs) { favVersion++ }
            }
        }
    }

    if (choosingFolder) FilePickerDialog("Add a library folder", true,
                                         status.roots.lastOrNull()?.let { java.io.File(it).parent } ?: KaiaStore.defaultLibraryFolder().absolutePath,
                                         { choosingFolder = false }) { picked ->
        choosingFolder = false
        picked.firstOrNull()?.let { Native.addLibraryRoot(it.absolutePath) }
    }
    if (managingFolders) LibraryFoldersDialog(status.roots, { managingFolders = false }) { managingFolders = false; choosingFolder = true }
    view.deleting?.let { DeleteProgramsDialog(it) }
    view.renaming?.let { RenameProgramDialog(it) }
}

private fun renameAction(p: LibraryPackInfo?, pr: LibraryItem): (() -> Unit)? =
    if (p != null && p.archive && !p.isProtected) ({ LibraryView.renaming = RenameJob(p.file, pr.path, pr.name) }) else null

@Composable
private fun RenameProgramDialog(job: RenameJob) {
    val c = Kaia.colors
    val close = { if (!job.working) LibraryView.renaming = null }
    val problem = Native.programNameProblem(job.name)
    val ready = !job.working && problem.isEmpty() && job.name.trim() != job.oldName
    val focus = remember { FocusRequester() }
    var field by remember { mutableStateOf(TextFieldValue(job.name, TextRange(0, job.name.length))) }
    val file = java.io.File(job.file).name
    KDialog(close, if (job.working) "Renaming…" else "Rename program", {
        Column {
            if (job.working) {
                KText("Rewriting $file. The expansion isn't changed until the new file is complete.", color = c.textDim, maxLines = 4)
                Spacer(Modifier.height(12.dp))
                Box(Modifier.fillMaxWidth().height(8.dp).clip(RoundedCornerShape(4.dp)).background(c.panelRaised)) {
                    Box(Modifier.fillMaxWidth(job.progress.coerceIn(0f, 1f)).height(8.dp).background(c.accent))
                }
            } else {
                BasicTextField(
                    field, { if (it.text != field.text) job.error = ""; field = it; job.name = it.text },
                    Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp)).background(c.panelRaised)
                        .border(1.dp, c.outline, RoundedCornerShape(6.dp)).padding(12.dp).focusRequester(focus),
                    textStyle = Kaia.type.body.copy(color = c.text), cursorBrush = SolidColor(c.accent), singleLine = true,
                    keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done),
                    keyboardActions = KeyboardActions(onDone = { if (ready) job.run() }),
                )
                LaunchedEffect(Unit) { focus.requestFocus() }
                val wrong = job.error.ifEmpty { if (job.name.isBlank()) "" else problem }
                KText(wrong.ifEmpty { "Changes the program inside $file. Its preview and star stay with it; the sounds don't change." },
                      Modifier.padding(top = 10.dp), style = Kaia.type.small, color = if (wrong.isEmpty()) c.textDim else c.error, maxLines = 5)
            }
        }
    }) {
        if (!job.working) {
            KButton("Cancel", close)
            KButton("Rename", { job.run() }, enabled = ready, selected = ready)
        }
    }
}

private fun deleteAction(p: LibraryPackInfo?, preselected: Collection<String>): (() -> Unit)? =
    if (p != null && p.archive && !p.isProtected && p.programs > 0) ({ LibraryView.deleting = DeleteJob(p, preselected) }) else null

/** A tick box row (the label may wrap) */
@Composable
private fun TickRow(label: String, checked: Boolean, sub: String = "", maxLines: Int = 1, onChange: (Boolean) -> Unit) {
    val c = Kaia.colors
    Row(
        Modifier.fillMaxWidth().heightIn(min = 44.dp).clip(RoundedCornerShape(6.dp)).clickable { onChange(!checked) }.padding(horizontal = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(
            Modifier.size(22.dp).clip(RoundedCornerShape(4.dp)).background(if (checked) c.error.copy(alpha = 0.25f) else c.panelRaised)
                .border(1.dp, if (checked) c.error else c.outline, RoundedCornerShape(4.dp)),
            contentAlignment = Alignment.Center,
        ) {
            if (checked) Icon(Icons.Default.Check, null, Modifier.size(16.dp), tint = c.error)
        }
        Spacer(Modifier.width(10.dp))
        Column(Modifier.weight(1f)) {
            KText(label, color = if (checked) c.text else c.textDim, maxLines = maxLines)
            if (sub.isNotEmpty()) KText(sub, style = Kaia.type.tiny, color = c.textDim)
        }
    }
}

@Composable
private fun DeleteProgramsDialog(job: DeleteJob) {
    val c = Kaia.colors
    val close = { if (!job.busy) LibraryView.deleting = null }
    val programs = remember(job) {
        LibraryItem.list(JSONObject(Native.libraryPack(job.pack.index)).optJSONArray("programs"))
            .filter { it.ref.startsWith(job.pack.file + "|") }     // the library may have changed since
    }
    val plan = job.plan
    when (job.stage) {
        DeleteJob.Stage.Choose -> {
            val n = programs.count { job.ticked[it.path] == true }
            KDialog(close, "Delete programs from ${job.pack.title}", {
                Column {
                    KText("Tick the programs to delete from ${java.io.File(job.pack.file).name}. You'll be asked to confirm.",
                          style = Kaia.type.small, color = c.textDim, maxLines = 3)
                    Row(Modifier.padding(vertical = 6.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        KButton("All", { programs.forEach { job.ticked[it.path] = true } }, compact = true)
                        KButton("None", { job.ticked.clear() }, compact = true)
                    }
                    LazyColumn(Modifier.heightIn(max = 380.dp).fillMaxWidth()) {
                        items(programs, key = { it.path }) { pr ->
                            TickRow(pr.name, job.ticked[pr.path] == true, pr.folder) { job.ticked[pr.path] = it }
                        }
                    }
                }
            }) {
                KButton("Cancel", close)
                KButton(if (n == 0) "Delete…" else "Delete $n…", {
                    job.check(programs.filter { job.ticked[it.path] == true }.map { it.path })
                }, enabled = n > 0, selected = true)
            }
        }
        DeleteJob.Stage.Checking -> KDialog({}, "Delete programs", {
            KText("Checking which samples the other programs use…", color = c.textDim, maxLines = 3)
        }) {}
        DeleteJob.Stage.Confirm -> if (plan != null) {
            val n = plan.optInt("programs")
            val previews = plan.optInt("previews")
            val orphans = plan.optInt("orphans")
            val unreadable = plan.optInt("unreadable")
            val names = programs.filter { it.path in job.chosen }.map { it.name }
            KDialog(close, "Delete $n program${if (n == 1) "" else "s"}?", {
                Column(Modifier.heightIn(max = 460.dp).verticalScroll(rememberScrollState())) {
                    KText("Warning: this permanently changes the expansion ${java.io.File(job.pack.file).name}. Kaia rewrites the file without " +
                          names.take(8).joinToString(", ") + (if (names.size > 8) " and ${names.size - 8} more" else "") +
                          (if (previews > 0) " (and $previews preview render${if (previews == 1) "" else "s"})" else "") +
                          ". This can't be undone: keep a copy of the .xpn if you may want them back.",
                          color = c.error, maxLines = 12)
                    Spacer(Modifier.height(10.dp))
                    KText(when {
                        orphans == 0 -> "Every sample of these programs is also used by other programs, so all samples are kept."
                        unreadable > 0 -> "$orphans samples seem to be used only by these programs, but $unreadable other program" +
                                          (if (unreadable == 1) "" else "s") + " couldn't be read, so Kaia can't tell whether they use them: all samples are kept."
                        else -> "$orphans sample${if (orphans == 1) " is" else "s are"} used only by these programs."
                    }, color = c.textDim, maxLines = 6)
                    if (plan.optBoolean("canDeleteOrphans")) {
                        Spacer(Modifier.height(6.dp))
                        TickRow("Also delete the $orphans sample${if (orphans == 1) "" else "s"} no other program uses (${plan.optString("orphanSize")})",
                                job.withOrphans, maxLines = 3) { job.withOrphans = it }
                    }
                }
            }) {
                KButton("Cancel", close)
                KButton("Delete", { job.run() }, selected = true)
            }
        }
        DeleteJob.Stage.Working -> KDialog({}, "Deleting…", {
            Column {
                KText("Rewriting ${java.io.File(job.pack.file).name}. The expansion isn't changed until the new file is complete.",
                      color = c.textDim, maxLines = 4)
                Spacer(Modifier.height(12.dp))
                Box(Modifier.fillMaxWidth().height(8.dp).clip(RoundedCornerShape(4.dp)).background(c.panelRaised)) {
                    Box(Modifier.fillMaxWidth(job.progress.coerceIn(0f, 1f)).height(8.dp).background(c.accent))
                }
            }
        }) {}
        DeleteJob.Stage.Failed -> KDialog(close, "Couldn't delete", { KText(job.error, color = c.textDim, maxLines = 8) }) {
            KButton("Close", close, selected = true)
        }
    }
}

/** The library folders: remove one, or add another (Kaia only reads them) */
@Composable
private fun LibraryFoldersDialog(roots: List<String>, onDismiss: () -> Unit, onAdd: () -> Unit) {
    val c = Kaia.colors
    KDialog(onDismiss, "Library folders", {
        Column(Modifier.heightIn(max = 420.dp).verticalScroll(rememberScrollState())) {
            KText("Packs from every folder are listed together. Kaia only reads them (unless you delete or rename programs in an expansion).", style = Kaia.type.small, color = c.textDim,
                  maxLines = 3, modifier = Modifier.padding(bottom = 8.dp))
            for (r in roots) {
                Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                    val missing = !java.io.File(r).isDirectory
                    KText(r + if (missing) "  (not found)" else "", Modifier.weight(1f), style = Kaia.type.small,
                          color = if (missing) c.error else c.text, maxLines = 3)
                    KButton("Remove", { Native.removeLibraryRoot(r) }, compact = true)
                }
            }
        }
    }) {
        KButton("Add folder…", onAdd)
        KButton("Done", onDismiss, selected = true)
    }
}

private fun LazyListScope.packRows(
    p: LibraryPackInfo, expanded: MutableMap<String, Boolean>, contents: MutableMap<Int, PackContents>,
    packs: List<LibraryPackInfo>, forceOpen: Boolean = false, onFav: () -> Unit,
) {
    val key = "pack:" + p.file
    val open = forceOpen || expanded[key] == true
    item(key = key) { PackRow(p, open, deleteAction(p, emptyList())) { expanded[key] = !open } }
    if (!open) return
    if (p.isProtected) {
        item(key = "$key:prot") { KTextDim("Copy-protected expansion: Kaia can't play it.") }
        return
    }
    val pc = contents[p.index] ?: run {
        val o = JSONObject(Native.libraryPack(p.index))
        PackContents(LibraryItem.list(o.optJSONArray("programs")), LibraryItem.list(o.optJSONArray("samples"))).also { contents[p.index] = it }
    }
    if (pc.programs.isNotEmpty()) {
        val pk = "$key:programs"
        val po = expanded[pk] != false
        item(key = pk) { Heading("Programs (${pc.programs.size})", po, indent = 1) { expanded[pk] = !po } }
        if (po) programRows(pc.programs, packs, expanded, keyPrefix = key, onFav = onFav)
    }
    if (pc.samples.isNotEmpty()) {
        val sk = "$key:samples"
        val so = expanded[sk] == true
        item(key = sk) { Heading("Samples (${pc.samples.size})", so, indent = 1) { expanded[sk] = !so } }
        if (so) items(pc.samples, key = { "$key:s:" + it.item }) { SampleRow(it, onFav = onFav) }
    }
}

private fun LazyListScope.programRows(
    programs: List<LibraryItem>, packs: List<LibraryPackInfo>, expanded: MutableMap<String, Boolean>,
    showPack: Boolean = false, keyPrefix: String = "r", onFav: () -> Unit,
) {
    for (pr in programs) {
        val k = "$keyPrefix:prog:" + pr.ref
        val open = expanded[k] == true
        item(key = k) {
            ProgramRow(pr, open, showPack, onToggle = { expanded[k] = !open }, onFav = onFav,
                       onDelete = deleteAction(packs.getOrNull(pr.pack), listOf(pr.path)), onRename = renameAction(packs.getOrNull(pr.pack), pr)) {
                packs.getOrNull(pr.pack)?.let { KaiaStore.openPack(it.file, pr.ref) }
            }
        }
        if (open) item(key = "$k:pads") { ProgramPads(pr.ref) }
    }
}

@Composable
private fun KTextDim(text: String) = KText(text, Modifier.padding(start = 32.dp, top = 8.dp, bottom = 8.dp), color = Kaia.colors.textDim, style = Kaia.type.small)

@Composable
private fun Heading(text: String, open: Boolean? = null, indent: Int = 0, onClick: (() -> Unit)? = null) {
    val c = Kaia.colors
    Row(
        Modifier.fillMaxWidth().height(40.dp).then(if (onClick != null) Modifier.plainClickable(onClick) else Modifier)
            .padding(start = (8 + indent * 20).dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (open != null) Icon(if (open) Icons.Default.ExpandLess else Icons.Default.ExpandMore, null, Modifier.size(18.dp), tint = c.textDim)
        Spacer(Modifier.width(6.dp))
        KText(text.uppercase(), style = Kaia.type.tiny.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold), color = c.textDim)
    }
}

@Composable
private fun PackRow(p: LibraryPackInfo, open: Boolean, onDelete: (() -> Unit)? = null, onClick: () -> Unit) {
    val c = Kaia.colors
    val cover by produceState<ImageBitmap?>(Covers.cache.get(p.file), p.file) {
        if (value == null) value = withContext(Dispatchers.IO) { Covers.load(p.file) }
    }
    Row(
        Modifier.fillMaxWidth().height(60.dp).padding(vertical = 2.dp).clip(RoundedCornerShape(6.dp))
            .background(if (open) c.panelRaised else Color.Transparent).plainClickable(onClick).padding(horizontal = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(48.dp).clip(RoundedCornerShape(4.dp)).background(c.panelRaised), contentAlignment = Alignment.Center) {
            val img = cover
            if (img != null) Image(img, null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
            else KText(p.title.take(2).uppercase(), style = Kaia.type.label, color = c.textDim)
        }
        Spacer(Modifier.width(12.dp))
        Column(Modifier.weight(1f)) {
            if (open) InkText(p.title, style = Kaia.type.body) else KText(p.title)
            KText(buildString {
                if (p.programs > 0) append("${p.programs} programs")
                if (p.samples > 0) { if (isNotEmpty()) append(" · "); append("${p.samples} samples") }
                if (p.archive) append(" · xpn")
            }, style = Kaia.type.tiny, color = c.textDim)
        }
        if (p.isProtected) Icon(Icons.Default.Lock, "Protected", Modifier.size(18.dp), tint = c.textDim)
        Icon(if (open) Icons.Default.ExpandLess else Icons.Default.ExpandMore, null, tint = c.textDim)
        if (onDelete != null) {
            var menu by remember { mutableStateOf(false) }
            Box {
                SmallIcon(Icons.Default.MoreVert, "More") { menu = true }
                KMenu(menu, { menu = false }) {
                    KMenuItem("Delete programs…") { menu = false; onDelete() }
                }
            }
        }
    }
}

@Composable
private fun PackTile(p: LibraryPackInfo, onClick: () -> Unit) {
    val c = Kaia.colors
    val cover by produceState<ImageBitmap?>(Covers.cache.get(p.file), p.file) {
        if (value == null) value = withContext(Dispatchers.IO) { Covers.load(p.file) }
    }
    Column(Modifier.clip(RoundedCornerShape(8.dp)).background(c.panel).plainClickable(onClick)) {
        Box(Modifier.fillMaxWidth().aspectRatio(1f).background(c.panelRaised), contentAlignment = Alignment.Center) {
            val img = cover
            if (img != null) Image(img, p.title, Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
            else KText(p.title, Modifier.padding(12.dp), style = Kaia.type.title, color = c.textDim, align = TextAlign.Center, maxLines = 3)
        }
        Column(Modifier.padding(8.dp)) {
            KText(p.title, style = Kaia.type.small)
            KText(if (p.programs > 0) "${p.programs} programs" else "${p.samples} samples", style = Kaia.type.tiny, color = c.textDim)
        }
    }
}

@Composable
private fun ProgramRow(
    item: LibraryItem, open: Boolean, showPack: Boolean, onToggle: () -> Unit, onFav: () -> Unit,
    onDelete: (() -> Unit)? = null, onRename: (() -> Unit)? = null, onLoad: () -> Unit,
) {
    val c = Kaia.colors
    val live = KaiaStore.live
    var fav by remember(item.key, item.fav) { mutableStateOf(item.fav) }
    var previewing by remember { mutableStateOf(false) }
    if (previewing && live.soundingPreview == 0) LaunchedEffect(Unit) { kotlinx.coroutines.delay(400); if (live.soundingPreview == 0) previewing = false }
    Row(
        Modifier.fillMaxWidth().height(48.dp).clip(RoundedCornerShape(6.dp)).plainClickable(onLoad).padding(start = 32.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        SmallIcon(if (open) Icons.Default.ExpandLess else Icons.Default.ExpandMore, "Pads", c.textDim, onToggle)
        Column(Modifier.weight(1f)) {
            val current = KaiaStore.kit.sourcePath == item.ref
            if (current) InkText(item.name, style = Kaia.type.body) else KText(item.name)
            val sub = listOfNotNull(item.packTitle.takeIf { showPack && it.isNotEmpty() }, item.folder.takeIf { it.isNotEmpty() }).joinToString(" · ")
            if (sub.isNotEmpty()) KText(sub, style = Kaia.type.tiny, color = c.textDim)
        }
        if (item.preview.isNotEmpty()) {
            SmallIcon(if (previewing) Icons.Default.Stop else Icons.Default.PlayArrow, "Preview", c.accent) {
                if (previewing) { Native.stopPreview(); previewing = false } else { Native.previewSample(item.preview); previewing = true }
            }
        }
        SmallIcon(if (fav) Icons.Default.Star else Icons.Default.StarBorder, "Favourite", if (fav) c.accent else c.textDim) {
            fav = Native.toggleFavourite(item.key); onFav()
        }
        var menu by remember { mutableStateOf(false) }
        Box {
            SmallIcon(Icons.Default.MoreVert, "More") { menu = true }
            KMenu(menu, { menu = false }) {
                KMenuItem("Load program") { menu = false; onLoad() }
                KMenuItem("Play in Keys mode (keygroup programs)") { menu = false; KaiaStore.instrumentProgram(item.ref) }
                if (onRename != null) KMenuItem("Rename in expansion…") { menu = false; onRename() }
                if (onDelete != null) KMenuItem("Delete from expansion…") { menu = false; onDelete() }
            }
        }
    }
}

@Composable
private fun ProgramPads(location: String) {
    val c = Kaia.colors
    val target = KaiaStore.state.selectedPad
    val pads by produceState<List<ProgramPadInfo>?>(null, location) {
        value = withContext(Dispatchers.IO) { Json.programPads(Native.programPads(location)) }
    }
    Column(Modifier.padding(start = 72.dp)) {
        val list = pads
        if (list == null) KText("Reading…", Modifier.padding(8.dp), style = Kaia.type.small, color = c.textDim)
        else if (list.isEmpty()) KText("No pads with samples.", Modifier.padding(8.dp), style = Kaia.type.small, color = c.textDim)
        else for (p in list) androidx.compose.runtime.key(p.index) {
            var menu by remember { mutableStateOf(false) }
            Box {
                Row(
                    Modifier.fillMaxWidth().height(40.dp).clip(RoundedCornerShape(6.dp))
                        .combinedClickable(onClick = { Native.previewProgramPad(location, p.index) }, onLongClick = { menu = true }),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    KText(p.label, Modifier.width(48.dp), style = Kaia.type.tiny.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold), color = c.textDim)
                    KText(p.name, Modifier.weight(1f), style = Kaia.type.small)
                    if (p.layers > 1) KText("${p.layers} layers", style = Kaia.type.tiny, color = c.textDim)
                    SmallIcon(Icons.Default.MoreVert, "More") { menu = true }
                }
                KMenu(menu, { menu = false }) {
                    KMenuItem("Play") { menu = false; Native.previewProgramPad(location, p.index) }
                    KMenuItem("Put on pad ${padLabel(target)}") { menu = false; KaiaStore.importPad(target, location, p.index) }
                    KMenuItem("Play in Keys mode") { menu = false; KaiaStore.instrumentFromProgramPad(location, p.index) }
                }
            }
        }
    }
}

@Composable
private fun SampleRow(item: LibraryItem, showPack: Boolean = false, onFav: () -> Unit) {
    val c = Kaia.colors
    val target = KaiaStore.state.selectedPad
    var fav by remember(item.key, item.fav) { mutableStateOf(item.fav) }
    var menu by remember { mutableStateOf(false) }
    Box {
        Row(
            Modifier.fillMaxWidth().height(48.dp).clip(RoundedCornerShape(6.dp))
                .combinedClickable(onClick = { Native.previewSample(item.ref) }, onLongClick = { menu = true })
                .padding(start = 40.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(Modifier.weight(1f)) {
                KText(item.name, style = Kaia.type.small)
                val sub = listOfNotNull(item.packTitle.takeIf { showPack && it.isNotEmpty() }, item.folder.takeIf { it.isNotEmpty() }).joinToString(" · ")
                if (sub.isNotEmpty()) KText(sub, style = Kaia.type.tiny, color = c.textDim)
            }
            SmallIcon(if (fav) Icons.Default.Star else Icons.Default.StarBorder, "Favourite", if (fav) c.accent else c.textDim) {
                fav = Native.toggleFavourite(item.key); onFav()
            }
            SmallIcon(Icons.Default.MoreVert, "More") { menu = true }
        }
        KMenu(menu, { menu = false }) {
            KMenuItem("Play") { menu = false; Native.previewSample(item.ref) }
            KMenuItem("Put on pad ${padLabel(target)}") { menu = false; KaiaStore.assignSamples(target, listOf(item.ref)) }
            KMenuItem("Add as layer of ${padLabel(target)}") { menu = false; KaiaStore.assignSamples(target, listOf(item.ref), mode = 1) }
            KMenuItem("Play in Keys mode") { menu = false; KaiaStore.instrumentFromSample(item.ref) }
        }
    }
}

@Composable
private fun PresetRow(p: PresetInfo) {
    val c = Kaia.colors
    var menu by remember { mutableStateOf(false) }
    var confirm by remember { mutableStateOf(false) }
    Box {
        Row(
            Modifier.fillMaxWidth().height(48.dp).clip(RoundedCornerShape(6.dp))
                .combinedClickable(onClick = { KaiaStore.loadPreset(p.path) }, onLongClick = { menu = true }).padding(start = 32.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Icon(Icons.Default.Star, null, Modifier.size(16.dp), tint = c.textDim)
            Spacer(Modifier.width(10.dp))
            KText(p.name, Modifier.weight(1f))
            SmallIcon(Icons.Default.MoreVert, "More") { menu = true }
        }
        KMenu(menu, { menu = false }) {
            KMenuItem("Load") { menu = false; KaiaStore.loadPreset(p.path) }
            KMenuItem("Delete…") { menu = false; confirm = true }
        }
    }
    if (confirm) ConfirmDialog("Delete preset", "Delete \"${p.name}\"? Its samples stay where they are.", "Delete", { confirm = false }) {
        confirm = false; KaiaStore.deletePreset(p.path)
    }
}
