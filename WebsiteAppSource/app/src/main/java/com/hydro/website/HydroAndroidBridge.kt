package com.hydro.website

import android.content.Context
import android.webkit.JavascriptInterface

class HydroAndroidBridge(context: Context) {
    private val workDir = context.filesDir.absolutePath

    @JavascriptInterface
    fun run(source: String?): String {
        return NativeHydroRuntime.runSource(source.orEmpty(), workDir)
    }

    @JavascriptInterface
    fun health(): String {
        return "{\"ok\":true,\"runtime\":\"Hydro Runtime v0.7.1\",\"api\":\"android-jni-v1\"}"
    }
}
