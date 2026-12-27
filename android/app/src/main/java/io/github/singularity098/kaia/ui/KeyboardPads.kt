package io.github.singularity098.kaia.ui

import android.view.KeyEvent
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.Native

/**
 * A connected keyboard plays the shown bank, as on the desktop (PadGrid::keyDown): Z X C V = pads 1-4,
 * A S D F = 5-8, Q W E R = 9-12, 1 2 3 4 = 13-16. In Keys mode they play the pads' notes. The activity
 * passes on the keys nothing on screen used (a text field takes its own).
 */
object KeyboardPads {
    private const val VELOCITY = 110
    private val slots = listOf(
        KeyEvent.KEYCODE_Z, KeyEvent.KEYCODE_X, KeyEvent.KEYCODE_C, KeyEvent.KEYCODE_V,
        KeyEvent.KEYCODE_A, KeyEvent.KEYCODE_S, KeyEvent.KEYCODE_D, KeyEvent.KEYCODE_F,
        KeyEvent.KEYCODE_Q, KeyEvent.KEYCODE_W, KeyEvent.KEYCODE_E, KeyEvent.KEYCODE_R,
        KeyEvent.KEYCODE_1, KeyEvent.KEYCODE_2, KeyEvent.KEYCODE_3, KeyEvent.KEYCODE_4,
    ).withIndex().associate { (slot, code) -> code to slot }

    /** What stops each key held: its pad or note, whatever the bank or mode are by then */
    private val held = HashMap<Int, () -> Unit>()

    fun down(e: KeyEvent): Boolean {
        val slot = slots[e.keyCode] ?: return false
        if (e.isCtrlPressed || e.isAltPressed || e.isMetaPressed) return false
        if (e.keyCode in held) return true           // the key repeating
        val keys = KaiaStore.keys
        if (keys.mode) {
            val note = keys.notes.getOrElse(slot) { -1 }
            if (note >= 0) Native.keyDown(note, VELOCITY)
            held[e.keyCode] = { if (note >= 0) Native.keyUp(note) }
        } else {
            val pad = KaiaStore.state.selectedBank * 16 + slot
            Native.padDown(pad, VELOCITY)
            held[e.keyCode] = { Native.padUp(pad) }
        }
        return true
    }

    fun up(e: KeyEvent): Boolean {
        val stop = held.remove(e.keyCode) ?: return false
        stop()
        return true
    }

    /** The window lost the keyboard: key releases go elsewhere */
    fun releaseAll() {
        held.values.forEach { it() }
        held.clear()
    }
}
