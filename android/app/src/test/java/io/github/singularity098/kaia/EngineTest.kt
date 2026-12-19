package io.github.singularity098.kaia

import androidx.test.ext.junit.runners.AndroidJUnit4
import io.github.singularity098.kaia.engine.Json
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.KitInfo
import io.github.singularity098.kaia.engine.LoopInfo
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.NativeTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.annotation.Config
import kotlin.math.abs

/** The JNI bridge against the real engine (host build of libkaia): kit JSON, edits, audio, loop, state. */
@RunWith(AndroidJUnit4::class)
@Config(sdk = [34])
class EngineTest {
    @Before fun setUp() {
        TestSupport.requireHostLib()
        TestSupport.loadDemoKit()
    }

    private fun peak(frames: Int): Float = NativeTest.render(frames).maxOf { abs(it) }

    @Test fun demoKitLoads() {
        val kit = KaiaStore.kit
        assertTrue(kit.samples > 0)
        assertEquals(128, kit.pads.size)
        assertTrue(kit.pads[0].hasSample)
        assertTrue(KaiaStore.state.programs.isNotEmpty())
    }

    @Test fun padPlaysAndStops() {
        Native.startAudio()
        peak(512)
        Native.padDown(0, 127)
        assertTrue("pad 1 should sound", peak(4096) > 0.01f)
        Native.panic()
        peak(4096)
        assertTrue("silent after panic", peak(4096) < 1e-4f)
    }

    @Test fun midiInPlaysThePadOfItsNote() {
        Native.startAudio()
        peak(512)
        val note = KaiaStore.kit.pads[1].note
        Native.midiIn(byteArrayOf(0x99.toByte(), note.toByte(), 100), 0, 3)
        assertTrue(peak(4096) > 0.01f)
    }

    @Test fun deleteProgramFromXpn() {
        val copy = java.io.File(TestSupport.demoPack().parentFile, "Delete Copy.xpn")
        TestSupport.demoPack().copyTo(copy, overwrite = true)
        val programs = org.json.JSONArray(listOf("Kaia Demo Kit - Small.xpm")).toString()
        val plan = Json.obj(Native.xpnDeletePlan(copy.absolutePath, programs))
        assertEquals("", plan.optString("error"))
        assertEquals(1, plan.optInt("programs"))
        val error = Native.xpnDeletePrograms(copy.absolutePath, programs, true)
        assertEquals("", error)
        assertEquals(1f, Native.xpnDeleteProgress(), 0.001f)
        val names = java.util.zip.ZipFile(copy).use { z -> z.entries().toList().map { it.name } }
        assertTrue("program removed", "Kaia Demo Kit - Small.xpm" !in names)
        assertTrue("other program kept", "Kaia Demo Kit.xpm" in names)
        copy.delete()
    }

    @Test fun padEditsRoundTrip() {
        KaiaStore.editPad(2, "volumeDb" to -6.5f, "trigger" to 1, "muteGroup" to 3, "name" to "Test")
        val pad = KaiaStore.kit.pads[2]
        assertEquals(-6.5f, pad.volumeDb, 0.01f)
        assertEquals(1, pad.trigger)
        assertEquals(3, pad.muteGroup)
        assertEquals("Test", pad.name)
        val fresh = KitInfo.from(Json.obj(Native.kitJson())).pads[2]
        assertEquals(pad, fresh)
    }

    @Test fun loopTemplateAndCells() {
        KaiaStore.applyLoopTemplate(0)
        assertTrue(!KaiaStore.loop.pattern.isEmpty)
        KaiaStore.editLoop("clearPattern" to true)
        KaiaStore.setLoopCell(5, 3, 100)
        val loop = LoopInfo.from(Json.obj(Native.loopJson()))
        assertEquals(100, loop.cellVelocity(5, 3))
        assertEquals(0, loop.cellVelocity(5, 2))
        KaiaStore.setLoopCellVelocity(5, 3, 60)
        assertEquals(60, KaiaStore.loop.cellVelocity(5, 3))
        val file = Native.writeLoopMidi(0)
        assertTrue(file, !file.startsWith("!") && java.io.File(file).length() > 20)
    }

    @Test fun beatsSaveListLoadAndDelete() {
        val dir = kotlin.io.path.createTempDirectory("beats").toFile()
        KaiaStore.setBeatsFolder(dir.absolutePath)
        try {
            assertEquals(dir.absolutePath, KaiaStore.beatsFolder())
            KaiaStore.editLoop("current" to 2)
            KaiaStore.editLoop("clearPattern" to true, "bars" to 2)
            KaiaStore.setLoopCell(7, 5, 90)
            assertEquals("", Native.saveLoopBeat("Groove", false))
            assertEquals("?", Native.saveLoopBeat("Groove", false))
            assertEquals("", Native.saveLoopBeat("Groove", true))
            val beats = KaiaStore.beats()
            assertEquals(listOf("Groove"), beats.map { it.name })
            assertTrue(java.io.File(beats[0].path).parentFile == dir)

            KaiaStore.editLoop("current" to 4)
            assertEquals("", KaiaStore.loadBeat(beats[0]))
            assertEquals(90, KaiaStore.loop.cellVelocity(7, 5))
            assertEquals(2, KaiaStore.loop.pattern.bars)
            assertTrue(Native.deleteLoopBeat(beats[0].path))
            assertTrue(KaiaStore.beats().isEmpty())
        } finally {
            KaiaStore.setBeatsFolder("")
            dir.deleteRecursively()
        }
    }

    @Test fun padPastesIntoAnotherKit() {
        assertTrue(KaiaStore.kit.pads[0].hasSample)
        KaiaStore.copyPad(0)
        assertTrue(KaiaStore.hasCopiedPad())
        KaiaStore.newEmptyKit()
        assertEquals(0, KaiaStore.kit.samples)
        val note = KaiaStore.kit.pads[5].note
        // The new kit doesn't have the copied pad's samples: they are loaded first
        KaiaStore.pastePad(5)
        NativeTest.pumpUntil { Json.obj(Native.kitJson()).optInt("samples") > 0 }
        KaiaStore.refreshAll()
        val pad = KaiaStore.kit.pads[5]
        assertTrue(pad.hasSample)
        assertEquals("the target keeps its note", note, pad.note)
        Native.startAudio()
        peak(512)
        Native.padDown(5, 127)
        assertTrue("the pasted pad sounds", peak(4096) > 0.01f)
    }

    @Test fun recentFiles() {
        val pack = TestSupport.demoPack()
        KaiaStore.openFile(pack.absolutePath)
        assertEquals(pack.absolutePath, KaiaStore.recents().first())
    }

    @Test fun stateSavesAndRestores() {
        KaiaStore.editPad(4, "tune" to 3.0f)
        val saved = Native.saveState()
        KaiaStore.newEmptyKit()
        assertEquals(0, KaiaStore.kit.samples)
        Native.restoreState(saved)
        NativeTest.pumpUntil { Json.obj(Native.kitJson()).optInt("samples") > 0 }
        KaiaStore.refreshAll()
        assertEquals(3.0f, KaiaStore.kit.pads[4].tune, 0.01f)
    }

    @Test fun drumModuleMapsNotes() {
        KaiaStore.triggers { Native.selectModule("roland-td10") }
        val t = KaiaStore.state.triggers
        assertTrue(t.usesModule)
        assertEquals("Roland TD-10", t.moduleName)
        assertEquals(16, t.zones.size)
        assertTrue(t.zones[0].notes.contains(36))
        KaiaStore.triggers { Native.selectModule("") }
        assertTrue(!KaiaStore.state.triggers.usesModule)
    }
}
