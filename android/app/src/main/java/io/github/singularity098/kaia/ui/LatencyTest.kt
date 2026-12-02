package io.github.singularity098.kaia.ui

import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import android.os.SystemClock
import android.view.MotionEvent
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.input.pointer.pointerInteropFilter
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.unit.dp
import androidx.core.content.ContextCompat
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.ui.theme.Kaia
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONObject

/** One tap of the latency test: either number may be missing (< 0) */
private class TapResult(val totalMs: Double, val softwareMs: Double, val error: String)

/** Taps closer together than this would put the previous beep into the next recording */
private const val TAP_INTERVAL_MS = 1200L
/** The recording is analysed this long after the tap (it holds the 1.4 s before) */
private const val ANALYSE_AFTER_MS = 700L

private fun median(v: List<Double>): Double {
    val s = v.sorted()
    return if (s.size % 2 == 1) s[s.size / 2] else (s[s.size / 2 - 1] + s[s.size / 2]) / 2
}

/**
 * Tap-to-sound latency. Every tap on the test pad plays a short beep through Kaia's output, starting
 * where a pad hit would. Two measurements per tap:
 *  - microphone: the sound of the finger on the glass -> the beep (the whole chain, like OboeTester)
 *  - software: the touch event's time stamp -> the beep at the speaker (Oboe's timestamps), i.e. the
 *    part after the touchscreen; the difference is the touchscreen's own delay.
 */
@OptIn(ExperimentalComposeUiApi::class)
@Composable
fun LatencyTestDialog(onDismiss: () -> Unit) {
    val c = Kaia.colors
    val context = LocalContext.current
    val view = LocalView.current
    val scope = rememberCoroutineScope()

    var micGranted by remember {
        mutableStateOf(ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED)
    }
    var micDenied by remember { mutableStateOf(false) }
    val permission = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        micGranted = granted
        micDenied = !granted
    }
    LaunchedEffect(Unit) { if (!micGranted) permission.launch(Manifest.permission.RECORD_AUDIO) }
    var micOn by remember { mutableStateOf(false) }
    DisposableEffect(micGranted) {
        micOn = micGranted && Native.latencyStartMic()
        onDispose { Native.latencyStopMic() }
    }

    val results = remember { mutableStateListOf<TapResult>() }
    var lastTap by remember { mutableLongStateOf(0L) }
    var now by remember { mutableLongStateOf(SystemClock.uptimeMillis()) }
    var level by remember { mutableFloatStateOf(0f) }
    LaunchedEffect(Unit) {
        while (true) {
            delay(50)
            now = SystemClock.uptimeMillis()
            level = maxOf(Native.latencyMicLevel(), level * 0.7f)
        }
    }
    val ready = now - lastTap >= TAP_INTERVAL_MS
    val audioRunning = remember { Native.isAudioRunning() }

    KDialog(onDismiss, "Tap-to-sound latency", {
        Column(Modifier.verticalScroll(rememberScrollState())) {
            KText("Tap the pad firmly with a fingernail, about once a second. Kaia beeps for every tap, through the same " +
                  "path as a pad hit. Keep the microphone (usually at the bottom edge) close to the pad and the room quiet, " +
                  "and listen on what you play with: speaker or headphones (Bluetooth adds a lot).",
                  style = Kaia.type.small, color = c.textDim, maxLines = 8)
            Spacer(Modifier.height(8.dp))
            when {
                !audioRunning -> KText("Audio is stopped.", style = Kaia.type.small, color = c.warning)
                micOn -> Row(verticalAlignment = Alignment.CenterVertically) {
                    KText("Microphone", style = Kaia.type.small, color = c.textDim)
                    Spacer(Modifier.width(8.dp))
                    Box(Modifier.weight(1f).height(6.dp).clip(RoundedCornerShape(3.dp)).background(c.panelRaised)) {
                        Box(Modifier.fillMaxHeight().fillMaxWidth(level.coerceIn(0f, 1f)).background(c.accent))
                    }
                }
                micDenied || !micGranted -> KText("No microphone permission: only the part after the touchscreen is measured.",
                                                  style = Kaia.type.small, color = c.warning, maxLines = 2)
                else -> KText("The microphone couldn't be opened: only the part after the touchscreen is measured.",
                              style = Kaia.type.small, color = c.warning, maxLines = 2)
            }
            Spacer(Modifier.height(10.dp))

            // The test pad: same touch path as the pad grid (unbuffered, acting on ACTION_DOWN)
            val flash = (now - lastTap) < 120
            Box(
                Modifier.fillMaxWidth().heightIn(min = 120.dp).height(140.dp).clip(RoundedCornerShape(10.dp))
                    .background(if (flash) c.accent else c.panelRaised)
                    .border(1.dp, if (ready) c.accent else c.outline, RoundedCornerShape(10.dp))
                    .pointerInteropFilter { e ->
                        if (e.actionMasked == MotionEvent.ACTION_DOWN) {
                            view.requestUnbufferedDispatch(e)
                            val t = SystemClock.uptimeMillis()
                            if (t - lastTap >= TAP_INTERVAL_MS) {
                                lastTap = t
                                now = t
                                val eventNanos = if (Build.VERSION.SDK_INT >= 34) e.eventTimeNanos else e.eventTime * 1_000_000L
                                val seq = Native.latencyTap()
                                scope.launch {
                                    delay(ANALYSE_AFTER_MS)
                                    val r = JSONObject(Native.latencyResult(seq, eventNanos))
                                    results.add(0, TapResult(r.optDouble("totalMs", -1.0), r.optDouble("softwareMs", -1.0), r.optString("error")))
                                    if (results.size > 20) results.removeAt(results.size - 1)
                                }
                            }
                        }
                        true
                    },
                contentAlignment = Alignment.Center,
            ) {
                KText(if (ready) "Tap" else "Wait…", style = Kaia.type.big, color = if (ready) c.text else c.textDim)
            }
            Spacer(Modifier.height(12.dp))

            val totals = results.map { it.totalMs }.filter { it > 0 }
            val softs = results.map { it.softwareMs }.filter { it > 0 }
            if (totals.isNotEmpty())
                KText("Tap to sound: %.1f ms (median of %d)".format(median(totals), totals.size), style = Kaia.type.label)
            if (softs.isNotEmpty())
                KText("From the touch reaching Android to the speaker: %.1f ms".format(median(softs)), style = Kaia.type.body, maxLines = 2)
            if (totals.isNotEmpty() && softs.isNotEmpty())
                KText("So the touchscreen takes about %.0f ms".format(median(totals) - median(softs)), style = Kaia.type.body, maxLines = 2)
            if (results.isEmpty())
                KText("No taps yet.", style = Kaia.type.small, color = c.textDim)
            else if (softs.isEmpty() && totals.isEmpty() && results.first().error.isEmpty())
                KText("This device gives no audio timestamps.", style = Kaia.type.small, color = c.textDim)
            results.firstOrNull()?.error?.takeIf { it.isNotEmpty() }?.let {
                KText(it, style = Kaia.type.small, color = c.warning, maxLines = 2)
            }
            Spacer(Modifier.height(6.dp))
            for (r in results.take(8)) {
                val parts = listOfNotNull(
                    if (r.totalMs > 0) "%.1f ms tap to sound".format(r.totalMs) else null,
                    if (r.softwareMs > 0) "%.1f ms after the touch".format(r.softwareMs) else null,
                )
                if (parts.isNotEmpty()) KText(parts.joinToString(" · "), style = Kaia.type.small, color = c.textDim)
            }
        }
    }) {
        KButton("Reset", { results.clear() }, compact = true)
        KButton("Close", onDismiss, compact = true)
    }
}
