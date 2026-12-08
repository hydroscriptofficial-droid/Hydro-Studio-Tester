package com.hydro.website

internal object NativeHydroRuntime {
    init {
        System.loadLibrary("hydro_runtime")
    }

    @JvmStatic
    external fun runSource(source: String, workDir: String): String
}
