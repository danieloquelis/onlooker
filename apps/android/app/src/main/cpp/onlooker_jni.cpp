// The core's C API for Kotlin: dev.onlooker.app.core.OnlookerCore.

#include <jni.h>

#include "onlooker/onlooker.h"

extern "C" {

JNIEXPORT jstring JNICALL Java_dev_onlooker_app_core_OnlookerCore_version(JNIEnv* env, jobject) {
    return env->NewStringUTF(onlooker_version());
}

JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_OnlookerCore_protocolVersion(JNIEnv*, jobject) {
    return ONLOOKER_PROTOCOL_VERSION;
}

}  // extern "C"
