package io.github.singularity098.kaia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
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
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.Icon
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.unit.dp
import io.github.singularity098.kaia.BuildConfig
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.noteName
import io.github.singularity098.kaia.engine.padLabel
import io.github.singularity098.kaia.midi.MidiController
import io.github.singularity098.kaia.ui.theme.Kaia
import io.github.singularity098.kaia.ui.theme.themeDefs
import kotlinx.coroutines.delay
import org.json.JSONObject

private val noteChoices = (0..127).map { noteName(it) }

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun SettingsScreen(modifier: Modifier = Modifier) {
    val c = Kaia.colors
    Column(modifier.verticalScroll(rememberScrollState())) {
        Section("Appearance") {
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                themeDefs.forEachIndexed { i, t ->
                    val sel = i == KaiaStore.themeIndex
                    Column(
                        Modifier.width(96.dp).clip(RoundedCornerShape(8.dp)).background(Color(t.background))
                            .border(if (sel) 2.dp else 1.dp, if (sel) Color(t.inkB) else c.outline, RoundedCornerShape(8.dp))
                            .plainClickable { KaiaStore.setTheme(i) }.padding(10.dp),
                    ) {
                        Box(Modifier.fillMaxWidth().height(6.dp).clip(RoundedCornerShape(3.dp))
                            .background(Brush.horizontalGradient(listOf(Color(t.inkA), Color(t.inkB), Color(t.inkC)))))
                        Spacer(Modifier.height(8.dp))
                        KText(t.name, style = Kaia.type.small, color = Color(t.text))
                    }
                }
            }
            KToggle("Tint pads with the theme's colour", KaiaStore.tintPads, { KaiaStore.setTint(it) })
        }

        Section("Audio") { AudioSettings() }
        Section("MIDI") { MidiSettings() }
        Section("Drum module map") { DrumMapSettings() }
        Section("Loop beats") { BeatsFolderSettings() }

        Section("Playback") {
            KToggle("Play sample loops (WAV loop points, MPC layer loops)", KaiaStore.state.playLoops, { KaiaStore.setPlayLoops(it) })
            KText("Off by default: drum hits should never repeat. Loops play on Note on pads only.", style = Kaia.type.small, color = c.textDim, maxLines = 2)
            var touch by remember { mutableStateOf(KaiaStore.setting("touchVelocity", "position")) }
            Spacer(Modifier.height(8.dp))
            KDropdown("Pad touch velocity", listOf("From where the pad is hit (top = hardest)", "Always full (127)"),
                      if (touch == "full") 1 else 0, { touch = if (it == 1) "full" else "position"; KaiaStore.setSetting("touchVelocity", touch) },
                      Modifier.width(320.dp))
            KText("Applies the next time the pads are shown.", style = Kaia.type.small, color = c.textDim)
        }

        Section("About") {
            KText("Kaia ${BuildConfig.VERSION_NAME}", style = Kaia.type.label)
            KText("Drum sampler for MPC programs and expansions (XPM, XPN, PGM). The same engine as the desktop plugin.",
                  style = Kaia.type.small, color = c.textDim, maxLines = 3)
            KText("Settings, presets and drum maps: ${KaiaStore.configDir.absolutePath}", style = Kaia.type.small, color = c.textDim, maxLines = 3)
            Spacer(Modifier.height(10.dp))
            var about by remember { mutableStateOf(false) }
            KButton("About Kaia", { about = true })
            if (about) AboutDialog { about = false }
        }
        Spacer(Modifier.height(24.dp))
    }
}

/** What Kaia is, who makes it and the licences. */
@Composable
internal fun AboutDialog(onDismiss: () -> Unit) {
    val c = Kaia.colors
    val uri = LocalUriHandler.current
    KDialog(onDismiss, "Kaia", content = {
        Column(Modifier.verticalScroll(rememberScrollState())) {
            KText("Version ${BuildConfig.VERSION_NAME}", style = Kaia.type.small, color = c.textDim)
            Spacer(Modifier.height(16.dp))
            KText("Free software by", style = Kaia.type.small, color = c.textDim)
            Spacer(Modifier.height(8.dp))
            LunarMagmaLogo(Modifier.width(210.dp))
            Spacer(Modifier.height(16.dp))
            KText("Kaia's own code is under the MIT license. The app as a whole is under the AGPL 3, because it is built with JUCE.",
                  style = Kaia.type.small, color = c.textDim, maxLines = 4)
        }
    }, buttons = {
        KButton("Kaia on GitHub", { runCatching { uri.openUri("https://github.com/singularity098/kaia") } })
        KButton("Close", onDismiss)
    })
}

@Composable
private fun Section(title: String, content: @Composable () -> Unit) {
    val c = Kaia.colors
    Column(Modifier.fillMaxWidth().padding(bottom = 12.dp).panel(c).padding(14.dp)) {
        InkText(title.uppercase(), style = Kaia.type.label)
        Spacer(Modifier.height(10.dp))
        content()
    }
}

/** How the output reaches the device: exclusive MMAP is the shortest path, the shared mixer the longest */
private fun outputPath(info: JSONObject): String {
    val exclusive = info.optBoolean("exclusive")
    return when (info.optInt("mmap", -1)) {
        1 -> if (exclusive) "exclusive (MMAP)" else "shared MMAP"
        0 -> if (exclusive) "exclusive, no MMAP" else "shared (system mixer)"
        else -> if (exclusive) "exclusive" else "shared"
    }
}

/** The system properties aaudio.mmap_policy / aaudio.mmap_exclusive_policy */
private fun mmapPolicyName(p: Int) = when (p) { 1 -> "never"; 2 -> "auto"; 3 -> "always"; else -> "not set" }

@Composable
private fun AudioSettings() {
    val c = Kaia.colors
    var info by remember { mutableStateOf(JSONObject()) }
    var bursts by remember { mutableStateOf(KaiaStore.setting("bufferBursts", "2").toIntOrNull() ?: 2) }
    var background by remember { mutableStateOf(KaiaStore.setting("playInBackground", "0") == "1") }
    LaunchedEffect(Unit) { while (true) { info = JSONObject(Native.audioInfo()); delay(1000) } }
    val running = info.optBoolean("running")
    KText(if (!running) "Audio is stopped" else
          "%d Hz · buffer %d frames (%d per burst) · %.1f ms output latency · %s%s · %s".format(
              info.optInt("sampleRate"), info.optInt("buffer"), info.optInt("burst"), info.optDouble("latencyMs"),
              if (info.optBoolean("aaudio")) "AAudio" else "OpenSL ES", if (info.optBoolean("lowLatency")) ", low latency" else "",
              outputPath(info)),
          style = Kaia.type.small, color = c.textDim, maxLines = 3)
    val xruns = info.optInt("xruns")
    if (xruns > 0) KText("$xruns dropouts since the stream started: try a larger buffer.", style = Kaia.type.small, color = c.warning)
    Spacer(Modifier.height(8.dp))
    Row(verticalAlignment = Alignment.CenterVertically) {
        KDropdown("Buffer", listOf("1 burst (lowest latency)", "2 bursts", "3 bursts", "4 bursts (safest)"), bursts - 1, {
            bursts = it + 1
            KaiaStore.setSetting("bufferBursts", "$bursts")
            Native.setBufferBursts(bursts)
            Native.stopAudio(); Native.startAudio()
        }, Modifier.width(240.dp))
    }
    if (running && info.optBoolean("aaudio")) {
        var askForMMap by remember { mutableStateOf(KaiaStore.setting("askForMMap", "0") == "1") }
        KToggle("Ask for the direct (MMAP) path even where the phone turns it off for apps (experimental: " +
                "if it crackles, switch it off)", askForMMap, {
            askForMMap = it
            KaiaStore.setSetting("askForMMap", if (it) "1" else "0")
            Native.setAskForMMap(it)
            Native.stopAudio(); Native.startAudio()
        })
        KText("Phone's MMAP policy: ${mmapPolicyName(info.optInt("mmapPolicy"))}, exclusive: " +
              mmapPolicyName(info.optInt("mmapExclusivePolicy")), style = Kaia.type.small, color = c.textDim)
    }
    Spacer(Modifier.height(8.dp))
    var latencyTest by remember { mutableStateOf(false) }
    KButton("Measure tap-to-sound latency…", { latencyTest = true }, compact = true)
    if (latencyTest) LatencyTestDialog { latencyTest = false }
    Spacer(Modifier.height(8.dp))
    var master by remember { mutableFloatStateOf(KaiaStore.state.masterDb) }
    Knob("Master", master, SkewRange(-60f, 6f, -12f, 0.1f), ::fmtDb, { master = it; KaiaStore.setMasterDb(it) }, default = 0f)
    KToggle("Keep playing in the background (for MIDI from a drum module while another app is open)", background, {
        background = it; KaiaStore.setSetting("playInBackground", if (it) "1" else "0")
    })
}

@Composable
private fun MidiSettings() {
    val c = Kaia.colors
    val devices = MidiController.devices
    val live = KaiaStore.live
    KText(if (live.lastNoteSeq > 0) "Last note: ${noteName(live.lastNote)}, velocity ${live.lastVelocity}" else "No MIDI note received yet",
          style = Kaia.type.small, color = c.textDim)
    Spacer(Modifier.height(6.dp))
    val inputs = devices.filter { it.outputs > 0 }
    if (inputs.isEmpty()) KText("No MIDI devices. Connect a drum module or controller by USB (an OTG adapter on most phones).",
                                style = Kaia.type.small, color = c.textDim, maxLines = 3)
    for (d in inputs) {
        KToggle("Play from ${d.name}" + if (d.id in MidiController.connected) "" else " (not connected)", MidiController.isEnabled(d), { MidiController.setEnabled(d, it) })
    }
    val outs = devices.filter { it.inputs > 0 }
    Spacer(Modifier.height(6.dp))
    val sel = outs.indexOfFirst { it.id == MidiController.outDevice.value }
    KDropdown("Loop MIDI out (channel 10)", listOf("None") + outs.map { it.name }, sel + 1, {
        MidiController.setOut(if (it == 0) null else outs[it - 1])
    }, Modifier.width(320.dp))
}

/** Where the Loop tab's "My beats" live: Kaia's folder or one the user picks (e.g. synced with the desktop) */
@Composable
private fun BeatsFolderSettings() {
    val c = Kaia.colors
    var custom by remember { mutableStateOf(KaiaStore.setting("beatsFolder", "")) }
    var folder by remember { mutableStateOf(KaiaStore.beatsFolder()) }
    var choosing by remember { mutableStateOf(false) }
    KText("Folder: $folder", style = Kaia.type.small, maxLines = 3)
    KText("Beats saved in the Loop tab (My beats) go here and are listed from here. Pick a folder you sync " +
          "(e.g. with Syncthing) to share them with the desktop, whose beats are in its config folder's beats/.",
          style = Kaia.type.small, color = c.textDim, maxLines = 4)
    Spacer(Modifier.height(8.dp))
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        KButton("Choose folder…", { choosing = true }, compact = true)
        if (custom.isNotEmpty()) KButton("Use Kaia's folder", {
            KaiaStore.setBeatsFolder(""); custom = ""; folder = KaiaStore.beatsFolder()
        }, compact = true)
    }
    if (choosing) FilePickerDialog("Beats folder", true, custom.ifEmpty { KaiaStore.filesFolder() }, { choosing = false }) { picked ->
        choosing = false
        picked.firstOrNull()?.let { f ->
            KaiaStore.setBeatsFolder(f.absolutePath); custom = f.absolutePath; folder = KaiaStore.beatsFolder()
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun DrumMapSettings() {
    val c = Kaia.colors
    val triggers = KaiaStore.state.triggers
    val modules = remember(KaiaStore.filesVersion) { KaiaStore.modules() }
    var addingTo by remember { mutableStateOf(-1) }
    var learningZone by remember { mutableStateOf(-1) }
    var saving by remember { mutableStateOf(false) }
    var saveError by remember { mutableStateOf("") }
    var confirmDelete by remember { mutableStateOf(false) }
    val live = KaiaStore.live

    // Learn a note for a zone: the next note-on received
    if (learningZone >= 0) {
        val startSeq = remember(learningZone) { live.lastNoteSeq }
        LaunchedEffect(live.lastNoteSeq) {
            if (live.lastNoteSeq != startSeq) {
                val zone = learningZone
                learningZone = -1
                KaiaStore.triggers { Native.moveNoteToZone(live.lastNote, zone) }
            }
        }
    }

    val names = listOf("None: the program's own note map") + modules.map { (if (it.custom) "Custom: " else "${it.brand} ") + it.name.removePrefix(it.brand).trim() }
    val selected = if (!triggers.usesModule) 0 else modules.indexOfFirst { it.id == triggers.moduleId } + 1
    KDropdown("Module", names, selected, { i ->
        KaiaStore.triggers { Native.selectModule(if (i == 0) "" else modules[i - 1].id) }
    }, Modifier.width(340.dp), display = if (selected <= 0 && triggers.usesModule) triggers.moduleName else null)
    KText("With a module, its notes play the drum layout (A01 kick, A02 snare, A03 hi-hat ...) of any kit; other notes are ignored.",
          style = Kaia.type.small, color = c.textDim, maxLines = 3)
    if (triggers.usesModule) {
        KToggle("Closed and pedal hi-hat cut the open hi-hat", triggers.hiHatChoke, { v -> KaiaStore.triggers { Native.setHiHatChoke(v) } })
        Spacer(Modifier.height(6.dp))
        triggers.zones.forEachIndexed { zone, z ->
            Row(Modifier.fillMaxWidth().padding(vertical = 3.dp), verticalAlignment = Alignment.CenterVertically) {
                KText(padLabel(z.pad), Modifier.width(40.dp), style = Kaia.type.tiny.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold), color = c.textDim)
                KText(z.name, Modifier.width(130.dp), style = Kaia.type.small)
                FlowRow(Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(4.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    for (n in z.notes) {
                        Row(Modifier.height(30.dp).clip(RoundedCornerShape(15.dp)).background(c.panelRaised)
                                .plainClickable { KaiaStore.triggers { Native.removeZoneNote(n, zone) } }.padding(start = 10.dp, end = 6.dp),
                            verticalAlignment = Alignment.CenterVertically) {
                            KText(noteName(n), style = Kaia.type.small)
                            Icon(Icons.Default.Close, "Remove", Modifier.size(14.dp), tint = c.textDim)
                        }
                    }
                    Box(Modifier.size(30.dp).clip(RoundedCornerShape(15.dp)).background(c.panelRaised).plainClickable { addingTo = zone },
                        contentAlignment = Alignment.Center) { Icon(Icons.Default.Add, "Add note", Modifier.size(16.dp), tint = c.accent) }
                    KButton(if (learningZone == zone) "Hit a drum…" else "Learn", { learningZone = if (learningZone == zone) -1 else zone },
                            selected = learningZone == zone, compact = true)
                }
            }
        }
        Spacer(Modifier.height(8.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            if (triggers.edited && !triggers.custom) KButton("Factory notes", { KaiaStore.triggers { Native.resetModule() } }, compact = true)
            KButton("Save as custom map…", { saveError = ""; saving = true }, compact = true)
            if (triggers.custom) KButton("Delete this map", { confirmDelete = true }, compact = true)
        }
    }
    if (triggers.learned.isNotEmpty()) {
        Spacer(Modifier.height(10.dp))
        KText("Learned notes (MIDI Learn on a pad)", style = Kaia.type.label)
        for ((note, pad) in triggers.learned) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                KText("${noteName(note)}  →  ${padLabel(pad)}", Modifier.weight(1f), style = Kaia.type.small)
                SmallIcon(Icons.Default.Close, "Forget") { KaiaStore.triggers { Native.forgetLearned(pad) } }
            }
        }
    }

    if (addingTo >= 0) ChoiceDialog("Add a note to ${triggers.zones.getOrNull(addingTo)?.name ?: ""}", noteChoices, 36, { addingTo = -1 }) { n ->
        val zone = addingTo
        addingTo = -1
        KaiaStore.triggers { Native.moveNoteToZone(n, zone) }
    }
    if (saving) TextPrompt("Save drum map", triggers.moduleName, "Save", { saving = false }, { name ->
        val err = Native.saveCustomMap(name)
        if (err.isEmpty()) { saving = false; KaiaStore.triggers {} } else saveError = err
    }, hint = saveError.ifEmpty { "Saved in the config folder's drum-maps/." })
    if (confirmDelete) ConfirmDialog("Delete drum map", "Delete \"${triggers.moduleName}\"?", "Delete", { confirmDelete = false }) {
        confirmDelete = false
        val name = triggers.moduleName
        KaiaStore.triggers { Native.selectModule(""); Native.deleteCustomMap(name) }
    }
}
