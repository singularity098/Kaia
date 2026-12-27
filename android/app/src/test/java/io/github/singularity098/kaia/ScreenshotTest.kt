package io.github.singularity098.kaia

import androidx.compose.ui.test.isDialog
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onAllNodesWithContentDescription
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onLast
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.onRoot
import androidx.compose.ui.test.performClick
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.github.takahirom.roborazzi.captureRoboImage
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.NativeTest
import io.github.singularity098.kaia.ui.AboutDialog
import io.github.singularity098.kaia.ui.KaiaRoot
import io.github.singularity098.kaia.ui.theme.KaiaTheme
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * Renders the real UI (real engine, the demo kit) to PNGs in build/outputs/roborazzi:
 * phone portrait and tablet landscape, every panel. Run with -PkaiaHostLibDir (see android/README.md).
 */
@RunWith(AndroidJUnit4::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
abstract class ScreenshotBase(private val prefix: String) {
    @get:Rule val compose = createComposeRule()

    @Before fun setUp() {
        TestSupport.requireHostLib()
        TestSupport.loadDemoKit()
        KaiaStore.selectPad(1)
        KaiaStore.applyLoopTemplate(0)
    }

    protected fun show(theme: Int = 0, tint: Boolean = false) {
        KaiaStore.themeIndex = theme
        KaiaStore.tintPads = tint
        compose.mainClock.autoAdvance = false
        compose.setContent { KaiaTheme(KaiaStore.themeIndex, KaiaStore.tintPads) { KaiaRoot() } }
        settle()
    }

    protected fun settle() {
        repeat(6) { NativeTest.pump(5); compose.mainClock.advanceTimeBy(50) }
    }

    protected fun shot(name: String) {
        settle()
        compose.onRoot().captureRoboImage("build/outputs/roborazzi/$prefix-$name.png")
    }

    protected fun tap(text: String) {
        compose.onNodeWithText(text, useUnmergedTree = true).performClick()
        settle()
    }
}

@Config(sdk = [34], qualifiers = "w411dp-h891dp-port-xxhdpi")
class PhoneScreenshots : ScreenshotBase("phone") {
    @Test fun panels() {
        show()
        shot("pads")
        tap("Pad"); shot("edit")
        tap("Loop"); shot("loop")
        tap("Library"); shot("library")
        tap("Files"); shot("files")
    }

    @Test fun themes() {
        show(theme = 5, tint = true)
        shot("pads-synthwave")
    }

    /** The program menu's Rename in expansion… (only opened: nothing is renamed) */
    @Test fun renameProgram() {
        Native.setLibraryRoot(TestSupport.demoPack().parent!!)
        check(NativeTest.pumpUntil { KaiaStore.libraryStatus().let { !it.scanning && it.packs > 0 } }) { "library not scanned" }
        KaiaStore.refreshAll()
        show()
        tap("Library")
        compose.onAllNodesWithText("Kaia Demo Kit", useUnmergedTree = true).onLast().performClick()   // the header shows it too
        settle()
        // The library's own menu, the pack's, then its first program's
        compose.onAllNodesWithContentDescription("More", useUnmergedTree = true)[2].performClick()
        settle()
        tap("Rename in expansion…")
        settle()
        compose.onNode(isDialog()).captureRoboImage("build/outputs/roborazzi/phone-rename.png")
    }

    // On its own: the Settings screen never goes idle here, so it can't be scrolled and tapped.
    @Test fun about() {
        compose.mainClock.autoAdvance = false
        compose.setContent { KaiaTheme(1, false) { AboutDialog {} } }
        settle()
        compose.onNode(isDialog()).captureRoboImage("build/outputs/roborazzi/phone-about.png")
    }
}

@Config(sdk = [34], qualifiers = "w1280dp-h800dp-land-mdpi")
class TabletScreenshots : ScreenshotBase("tablet") {
    @Test fun panels() {
        show()
        shot("edit")
        tap("Loop"); shot("loop")
        tap("Programs"); shot("programs")
        tap("Library"); shot("library")
    }

    @Test fun settings() {
        show(theme = 1)
        compose.onNodeWithText("KAIA").assertExists()
        shot("iris")
    }
}
