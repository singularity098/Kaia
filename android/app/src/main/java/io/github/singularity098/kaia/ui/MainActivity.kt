package io.github.singularity098.kaia.ui

import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.provider.Settings
import android.view.KeyEvent
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.midi.MidiController
import io.github.singularity098.kaia.ui.theme.Kaia
import io.github.singularity098.kaia.ui.theme.KaiaTheme

class MainActivity : ComponentActivity() {
    private var hasStorage by mutableStateOf(false)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        // An instrument: the screen stays on while Kaia is in front
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        hasStorage = storageGranted()
        setContent {
            KaiaTheme(KaiaStore.themeIndex, KaiaStore.tintPads) {
                if (hasStorage) KaiaRoot() else StorageGate { requestStorage() }
            }
        }
    }

    override fun onResume() {
        super.onResume()
        hasStorage = storageGranted()
        Native.startAudio()
        MidiController.start(this)
        // Steady CPU clocks where the device offers it: fewer audio dropouts under load
        if (Build.VERSION.SDK_INT >= 24) runCatching { window.setSustainedPerformanceMode(true) }
    }

    override fun onPause() {
        super.onPause()
        KaiaStore.saveSession()
        if (KaiaStore.setting("playInBackground", "0") != "1") Native.stopAudio()
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent) = (hasStorage && KeyboardPads.down(event)) || super.onKeyDown(keyCode, event)

    override fun onKeyUp(keyCode: Int, event: KeyEvent) = KeyboardPads.up(event) || super.onKeyUp(keyCode, event)

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (!hasFocus) KeyboardPads.releaseAll()
    }

    override fun onStop() {
        super.onStop()
        KaiaStore.saveSession()
    }

    private fun storageGranted() = Environment.isExternalStorageManager()

    private fun requestStorage() {
        val intent = Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:$packageName"))
        runCatching { startActivity(intent) }.onFailure { startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)) }
    }
}

@androidx.compose.runtime.Composable
private fun StorageGate(onGrant: () -> Unit) {
    val c = Kaia.colors
    Column(Modifier.fillMaxSize().background(c.background).padding(32.dp),
           horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.Center) {
        PadLogo(Modifier.size(64.dp, 80.dp))
        Spacer(Modifier.height(24.dp))
        KText("Kaia plays MPC expansions, programs and samples where they are on your device.",
              Modifier.widthIn(max = 420.dp), align = TextAlign.Center, maxLines = 3)
        Spacer(Modifier.height(8.dp))
        KText("Allow access to all files so it can read your library. Kaia never changes or adds anything there: its own files live in its private folder.",
              Modifier.widthIn(max = 420.dp), style = Kaia.type.small, color = c.textDim, align = TextAlign.Center, maxLines = 4)
        Spacer(Modifier.height(24.dp))
        KButton("Allow access", onGrant, selected = true)
    }
}
