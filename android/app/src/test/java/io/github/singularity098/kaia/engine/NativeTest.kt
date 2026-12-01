package io.github.singularity098.kaia.engine

/** Test hooks of the host build of libkaia (KaiaJni.cpp, KAIA_HOST_TEST). */
object NativeTest {
    /** Delivers JUCE's pending messages on this thread for up to [ms]. */
    @JvmStatic external fun pump(ms: Int)
    /** Renders [frames] interleaved stereo frames through the processor. */
    @JvmStatic external fun render(frames: Int): FloatArray

    val available: Boolean get() = System.getProperty("kaia.hostLib") != null

    /** Pumps messages until [done] or the timeout. */
    fun pumpUntil(timeoutMs: Long = 20_000, done: () -> Boolean): Boolean {
        val end = System.currentTimeMillis() + timeoutMs
        while (System.currentTimeMillis() < end) {
            pump(20)
            if (done()) return true
        }
        return false
    }
}
