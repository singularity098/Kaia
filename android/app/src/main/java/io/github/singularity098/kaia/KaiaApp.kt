package io.github.singularity098.kaia

import android.app.Application
import io.github.singularity098.kaia.engine.KaiaStore

class KaiaApp : Application() {
    override fun onCreate() {
        super.onCreate()
        KaiaStore.init(this)
    }
}
