package com.rmsl.juce

import android.content.Context

/**
 * JUCE's own entry point: libkaia's JNI_OnLoad (in juce_core) registers [initialiseJUCE] on this
 * class. It gives JUCE the JavaVM and the app context (threads, files, the message queue).
 */
object Java {
    @JvmStatic external fun initialiseJUCE(context: Context)
}
