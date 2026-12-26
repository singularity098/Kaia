package io.github.singularity098.kaia

import androidx.compose.foundation.layout.size
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.unit.dp
import androidx.test.ext.junit.runners.AndroidJUnit4
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.NativeTest
import io.github.singularity098.kaia.ui.DragValue
import io.github.singularity098.kaia.ui.Knob
import io.github.singularity098.kaia.ui.PadGrid
import io.github.singularity098.kaia.ui.SkewRange
import io.github.singularity098.kaia.ui.theme.KaiaTheme
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.annotation.Config
import kotlin.math.abs

/** Touch gestures on the real controls and pads. */
@RunWith(AndroidJUnit4::class)
@Config(sdk = [34], qualifiers = "w411dp-h891dp-port-xxhdpi")
class GestureTest {
    @get:Rule val compose = createComposeRule()

    @Before fun setUp() {
        TestSupport.requireHostLib()
        TestSupport.loadDemoKit()
    }

    private fun drag(vararg steps: Float) = compose.onNodeWithTag("control").run {
        for ((i, step) in steps.withIndex()) {
            performTouchInput { if (i == 0) down(center); moveBy(Offset(step, 0f)) }
            compose.waitForIdle()        // the new value recomposes the control between two moves
        }
        performTouchInput { up() }
        compose.waitForIdle()
    }

    /** The range is made in the composable, as in Settings (Master) and Keys mode (Volume) */
    @Test fun knobKeepsTurningWhileItsValueChanges() {
        var value by mutableFloatStateOf(0f)
        compose.setContent {
            KaiaTheme(0, false) {
                Knob("Test", value, SkewRange(-1f, 1f, null, 0.01f), { "$it" }, { value = it }, Modifier.testTag("control"))
            }
        }
        drag(80f, 60f, 60f)
        val turned = value
        assertTrue("turned by the whole drag ($turned)", turned > 0.3f)
    }

    @Test fun knobTurnsBackToWhereItStarted() {
        var value by mutableFloatStateOf(0f)
        val seen = mutableListOf<Float>()
        val range = SkewRange(0f, 1f, null, 1f)      // two values: 0 and 1
        compose.setContent {
            KaiaTheme(0, false) {
                Knob("Test", value, range, { "$it" }, { value = it; seen += it }, Modifier.testTag("control"))
            }
        }
        drag(80f, 400f, -400f)       // up and back in one gesture
        assertEquals("the knob follows both ways", listOf(1f, 0f), seen)
        assertEquals(0f, value)
    }

    @Test fun dragValueKeepsMovingWhileItsValueChanges() {
        var value by mutableFloatStateOf(0f)
        compose.setContent {
            KaiaTheme(0, false) {
                DragValue(value, SkewRange(-30f, 30f, null, 0.5f), { "$it" }, { value = it }, Modifier.size(100.dp, 32.dp).testTag("control"))
            }
        }
        drag(80f, 60f, 60f)
        assertTrue("moved by the whole drag ($value)", value > 5f)
    }

    /** Leaving or entering Keys mode while a finger holds a pad must still release it */
    @Test fun heldPadIsReleasedWhenKeysModeChanges() {
        KaiaStore.setKeysMode(false)
        KaiaStore.selectBank(0)
        KaiaStore.editPad(12, "trigger" to 1, "release" to 1f)      // top left; plays while held
        Native.startAudio()
        NativeTest.render(512)
        compose.setContent { KaiaTheme(0, false) { PadGrid(Modifier.size(320.dp).testTag("control")) } }
        val pads = compose.onNodeWithTag("control")
        pads.performTouchInput { down(Offset(width * 0.1f, height * 0.1f)) }
        assertTrue("the pad sounds", NativeTest.render(1024).maxOf { abs(it) } > 0.001f)
        KaiaStore.setKeysMode(true)
        compose.waitForIdle()
        pads.performTouchInput { up() }
        NativeTest.render(1024)
        KaiaStore.live.poll(0)
        assertEquals("released", 0, KaiaStore.live.padVoices[12].intValue)
        KaiaStore.setKeysMode(false)
    }
}
