package dev.onlooker.app.core

/** The core's C API (core/include/onlooker/onlooker.h), through JNI. */
object OnlookerCore {
    init {
        System.loadLibrary("onlooker_jni")
    }

    /** The core library's version. */
    external fun version(): String

    /** The protocol version the core speaks (docs/PROTOCOL.md). */
    external fun protocolVersion(): Int
}
