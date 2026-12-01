package io.github.singularity098.kaia.midi

import android.content.Context
import android.media.midi.MidiDevice
import android.media.midi.MidiDeviceInfo
import android.media.midi.MidiManager
import android.media.midi.MidiOutputPort
import android.media.midi.MidiReceiver
import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.Native

/**
 * Android MIDI: every device that sends MIDI (an e-drum module, a pad controller, a keyboard) is
 * connected automatically, unless the user switched it off in Settings. Its bytes go straight to
 * the native engine (a lock-free FIFO read by the audio callback). One device can receive the Loop
 * tab's MIDI out.
 */
object MidiController {
    data class Device(val id: Int, val name: String, val inputs: Int, val outputs: Int, val info: MidiDeviceInfo)

    val devices = mutableStateListOf<Device>()
    val connected = mutableStateListOf<Int>()          // device ids we receive from
    val outDevice = mutableStateOf(-1)                 // device id the loop sends to
    private val disabled = mutableSetOf<String>()      // device names switched off by the user

    private var manager: MidiManager? = null
    private val main = Handler(Looper.getMainLooper())
    private val openInputs = mutableMapOf<Int, Pair<MidiDevice, MidiOutputPort>>()
    private var openOut: MidiDevice? = null

    private val receiver = object : MidiReceiver() {
        override fun onSend(msg: ByteArray, offset: Int, count: Int, timestamp: Long) {
            Native.midiIn(msg, offset, count)
        }
    }

    fun start(context: Context) {
        if (manager != null) return
        val m = context.getSystemService(Context.MIDI_SERVICE) as? MidiManager ?: return
        manager = m
        disabled += KaiaStore.setting("midiDisabledDevices", "").split('\n').filter { it.isNotEmpty() }
        @Suppress("DEPRECATION")
        m.registerDeviceCallback(object : MidiManager.DeviceCallback() {
            override fun onDeviceAdded(device: MidiDeviceInfo) = refresh()
            override fun onDeviceRemoved(device: MidiDeviceInfo) {
                close(device.id)
                if (outDevice.value == device.id) closeOut()
                refresh()
            }
        }, main)
        refresh()
    }

    private fun nameOf(info: MidiDeviceInfo): String {
        val p = info.properties
        return p.getString(MidiDeviceInfo.PROPERTY_NAME)
            ?: listOfNotNull(p.getString(MidiDeviceInfo.PROPERTY_MANUFACTURER), p.getString(MidiDeviceInfo.PROPERTY_PRODUCT)).joinToString(" ")
                .ifEmpty { "MIDI device ${info.id}" }
    }

    @Suppress("DEPRECATION")
    fun refresh() {
        val m = manager ?: return
        val infos = m.devices.toList()
        devices.clear()
        for (info in infos) {
            // Our own virtual ports aren't listed (Kaia has none); skip devices without ports
            if (info.outputPortCount == 0 && info.inputPortCount == 0) continue
            devices += Device(info.id, nameOf(info), info.inputPortCount, info.outputPortCount, info)
        }
        for (d in devices)
            if (d.outputs > 0 && d.name !in disabled && d.id !in openInputs) open(d)
        val savedOut = KaiaStore.setting("midiOutDevice", "")
        if (outDevice.value < 0 && savedOut.isNotEmpty())
            devices.firstOrNull { it.name == savedOut && it.inputs > 0 }?.let { setOut(it, remember = false) }
    }

    private fun open(d: Device) {
        val m = manager ?: return
        m.openDevice(d.info, { device ->
            if (device == null) return@openDevice
            // Listen on every output port of the device (modules with several ports send on any)
            val port = device.openOutputPort(0)
            if (port == null) { device.close(); return@openDevice }
            port.connect(receiver)
            openInputs[d.id] = device to port
            if (d.id !in connected) connected += d.id
        }, main)
    }

    private fun close(id: Int) {
        openInputs.remove(id)?.let { (device, port) ->
            runCatching { port.disconnect(receiver); port.close(); device.close() }
        }
        connected.remove(id)
    }

    fun isEnabled(d: Device) = d.name !in disabled

    fun setEnabled(d: Device, on: Boolean) {
        if (on) { disabled -= d.name; open(d) } else { disabled += d.name; close(d.id) }
        KaiaStore.setSetting("midiDisabledDevices", disabled.joinToString("\n"))
    }

    fun setOut(d: Device?, remember: Boolean = true) {
        closeOut()
        if (remember) KaiaStore.setSetting("midiOutDevice", d?.name ?: "")
        if (d == null) return
        val m = manager ?: return
        m.openDevice(d.info, { device ->
            if (device == null) return@openDevice
            if (Native.openMidiOut(device, 0)) {
                openOut = device
                outDevice.value = d.id
            } else device.close()
        }, main)
    }

    private fun closeOut() {
        Native.closeMidiOut()
        openOut?.let { runCatching { it.close() } }
        openOut = null
        outDevice.value = -1
    }
}
