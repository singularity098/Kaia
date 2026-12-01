package io.github.singularity098.kaia

import io.github.singularity098.kaia.engine.Json
import io.github.singularity098.kaia.engine.KaiaStore
import io.github.singularity098.kaia.engine.Native
import io.github.singularity098.kaia.engine.NativeTest
import org.junit.Assume
import java.io.File

object TestSupport {
    private var demoPack: File? = null

    fun requireHostLib() = Assume.assumeTrue("Pass -PkaiaHostLibDir to run the native tests", NativeTest.available)

    /** "Kaia Demo Kit.xpn" made by tools/make_demo_pack.py (synthesized drums) */
    fun demoPack(): File {
        demoPack?.let { return it }
        val root = File(System.getProperty("kaia.root")!!)
        val out = File.createTempFile("kaia-demo", "").apply { delete(); mkdirs() }
        val pack = File(out, "Kaia Demo Kit.xpn")
        val p = ProcessBuilder("python3", File(root, "tools/make_demo_pack.py").absolutePath, pack.absolutePath).inheritIO().start()
        check(p.waitFor() == 0 && pack.isFile) { "make_demo_pack.py failed" }
        demoPack = pack
        return pack
    }

    /** Opens the demo pack and waits until its samples are loaded. */
    fun loadDemoKit() {
        Native.openPack(demoPack().absolutePath, "")
        check(NativeTest.pumpUntil {
            val s = Json.obj(Native.stateJson())
            !s.optBoolean("loading") && Json.obj(Native.kitJson()).optInt("samples") > 0
        }) { "demo kit didn't load" }
        KaiaStore.refreshAll()
    }
}
