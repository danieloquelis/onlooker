// The core's C API for Kotlin: dev.onlooker.app.core.
//
// OnlookerCore has the version. Native has the phone's side of the link and
// the decoder, as functions on handles; PhoneLink, VideoDecoder and
// VideoFrame wrap them. A handle is the C pointer as a long; 0 is none.
//
// A video packet's payload belongs to the link until the next packet is
// taken, so one call here takes a packet and hands it to the decoder: the
// bytes never cross into Kotlin. A decoded frame's bytes do, once, into
// buffers the caller keeps.

#include <jni.h>

#include <cstdio>
#include <cstring>
#include <new>

#include "onlooker/onlooker.h"

namespace {

template <typename T>
T* handle(jlong h) {
    return reinterpret_cast<T*>(static_cast<intptr_t>(h));
}

jlong to_long(void* p) { return static_cast<jlong>(reinterpret_cast<intptr_t>(p)); }

void copy_text(JNIEnv* env, jstring from, char* to, size_t capacity) {
    to[0] = 0;
    if (!from) return;
    const char* text = env->GetStringUTFChars(from, nullptr);
    if (!text) return;
    std::snprintf(to, capacity, "%s", text);
    env->ReleaseStringUTFChars(from, text);
}

}  // namespace

extern "C" {

JNIEXPORT jstring JNICALL Java_dev_onlooker_app_core_OnlookerCore_version(JNIEnv* env, jobject) {
    return env->NewStringUTF(onlooker_version());
}

JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_OnlookerCore_protocolVersion(JNIEnv*, jobject) {
    return ONLOOKER_PROTOCOL_VERSION;
}

JNIEXPORT jstring JNICALL Java_dev_onlooker_app_core_OnlookerCore_standInKey(JNIEnv* env, jobject) {
    return env->NewStringUTF(ONLOOKER_STAND_IN_KEY);
}

JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_OnlookerCore_controlPort(JNIEnv*, jobject) {
    return ONLOOKER_CONTROL_PORT;
}

// The text of the pairing code, or null if the values do not make one.
JNIEXPORT jstring JNICALL Java_dev_onlooker_app_core_OnlookerCore_pairUrl(JNIEnv* env, jobject, jstring host, jint port,
                                                                          jstring key, jfloat size_mm) {
    onlooker_pair_info info{};
    copy_text(env, host, info.host, sizeof info.host);
    copy_text(env, key, info.key, sizeof info.key);
    info.port = port;
    info.size_mm = size_mm;
    char text[256];
    if (onlooker_pair_url_format(&info, text, sizeof text, nullptr) != ONLOOKER_OK) return nullptr;
    // What was written must read back as it went in.
    onlooker_pair_info back{};
    if (onlooker_pair_url_parse(text, &back) != ONLOOKER_OK || std::strcmp(back.host, info.host) != 0 ||
        std::strcmp(back.key, info.key) != 0 || back.port != info.port)
        return nullptr;
    return env->NewStringUTF(text);
}

// ---------------------------------------------------------------- the link

// `message` (one element) gets why it failed.
JNIEXPORT jlong JNICALL Java_dev_onlooker_app_core_Native_phoneLinkCreate(JNIEnv* env, jobject, jint control_port,
                                                                          jint video_port, jdouble now,
                                                                          jobjectArray message) {
    char why[256] = {};
    onlooker_phone_link* link = nullptr;
    // No cipher handed in: the core's own encrypts the link.
    if (onlooker_phone_link_create(control_port, video_port, now, nullptr, &link, why, sizeof why) != ONLOOKER_OK) {
        if (message && env->GetArrayLength(message) > 0) env->SetObjectArrayElement(message, 0, env->NewStringUTF(why));
        return 0;
    }
    return to_long(link);
}

JNIEXPORT void JNICALL Java_dev_onlooker_app_core_Native_phoneLinkDestroy(JNIEnv*, jobject, jlong link) {
    onlooker_phone_link_destroy(handle<onlooker_phone_link>(link));
}

JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_phoneLinkSetKey(JNIEnv* env, jobject, jlong link, jstring key) {
    char text[64];
    copy_text(env, key, text, sizeof text);
    return onlooker_phone_link_set_key(handle<onlooker_phone_link>(link), text);
}

// `lever`: 3 values, millimetres. `intr`: 6 values, or null before the
// first camera frame.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_phoneLinkSetDetails(
    JNIEnv* env, jobject, jlong link, jstring model, jfloat qr_mm, jfloatArray lever, jfloatArray intr,
    jboolean takes_sound, jboolean takes_depth, jboolean no_hands, jboolean takes_wearer, jstring world) {
    onlooker_phone_details d{};
    copy_text(env, model, d.model, sizeof d.model);
    copy_text(env, world, d.world, sizeof d.world);
    d.qr_mm = qr_mm;
    if (lever && env->GetArrayLength(lever) == 3) env->GetFloatArrayRegion(lever, 0, 3, d.lever_mm);
    if (intr && env->GetArrayLength(intr) == 6) {
        env->GetFloatArrayRegion(intr, 0, 6, d.intr);
        d.has_intr = 1;
    }
    d.takes_sound = takes_sound;
    d.takes_depth = takes_depth;
    d.no_hands = no_hands;
    d.takes_wearer = takes_wearer;
    return onlooker_phone_link_set_details(handle<onlooker_phone_link>(link), &d);
}

JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_phoneLinkSendPose(JNIEnv* env, jobject, jlong link, jdouble pt,
                                                                           jfloatArray position, jfloatArray rotation,
                                                                           jint state, jint epoch, jboolean key) {
    float p[3], r[4];
    if (!position || !rotation || env->GetArrayLength(position) != 3 || env->GetArrayLength(rotation) != 4)
        return ONLOOKER_ERROR_ARGUMENT;
    env->GetFloatArrayRegion(position, 0, 3, p);
    env->GetFloatArrayRegion(rotation, 0, 4, r);
    return onlooker_phone_link_send_pose(handle<onlooker_phone_link>(link), pt, p, r, state, epoch, key);
}

JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_phoneLinkSendBye(JNIEnv*, jobject, jlong link,
                                                                          jboolean forget) {
    return onlooker_phone_link_send_bye(handle<onlooker_phone_link>(link), forget);
}

JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_phoneLinkReopen(JNIEnv*, jobject, jlong link) {
    return onlooker_phone_link_reopen(handle<onlooker_phone_link>(link));
}

// The oldest event not yet taken. `fields`: kind, reset, forget.
// `address` (one element): the headset's.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_phoneLinkNextEvent(JNIEnv* env, jobject, jlong link,
                                                                            jdouble now, jintArray fields,
                                                                            jobjectArray address) {
    onlooker_link_event e{};
    onlooker_status status = onlooker_phone_link_next_event(handle<onlooker_phone_link>(link), now, &e);
    if (status != ONLOOKER_OK) return status;
    const jint values[3] = {e.kind, e.reset, e.forget};
    if (fields && env->GetArrayLength(fields) >= 3) env->SetIntArrayRegion(fields, 0, 3, values);
    if (address && env->GetArrayLength(address) > 0)
        env->SetObjectArrayElement(address, 0, env->NewStringUTF(e.address));
    return status;
}

// The link's state, in the order PhoneLink.State reads it. `texts`:
// the headset's address, the world its alignment was made in.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_phoneLinkState(JNIEnv* env, jobject, jlong link,
                                                                        jlongArray numbers, jobjectArray texts) {
    onlooker_phone_link_state s{};
    onlooker_status status = onlooker_phone_link_get_state(handle<onlooker_phone_link>(link), &s);
    if (status != ONLOOKER_OK) return status;
    const jlong values[] = {
        s.headset_known, s.video_open, s.pairing_known, s.pairing, s.pairings, s.drawing,
        static_cast<jlong>(s.hellos), static_cast<jlong>(s.pings), static_cast<jlong>(s.poses_sent),
        static_cast<jlong>(s.bad_messages), static_cast<jlong>(s.video_connections),
        static_cast<jlong>(s.video_packets), static_cast<jlong>(s.video_bytes), static_cast<jlong>(s.video_dropped),
        static_cast<jlong>(s.bad_packets), static_cast<jlong>(s.sound_packets), static_cast<jlong>(s.sound_dropped),
        static_cast<jlong>(s.sockets_reopened), s.has_key, s.lost, s.headset_sessions,
        static_cast<jlong>(s.unopened), static_cast<jlong>(s.old_version), static_cast<jlong>(s.video_refused)};
    const jsize count = static_cast<jsize>(sizeof values / sizeof values[0]);
    if (!numbers || env->GetArrayLength(numbers) < count) return ONLOOKER_ERROR_ARGUMENT;
    env->SetLongArrayRegion(numbers, 0, count, values);
    if (texts && env->GetArrayLength(texts) >= 2) {
        env->SetObjectArrayElement(texts, 0, env->NewStringUTF(s.headset));
        env->SetObjectArrayElement(texts, 1, env->NewStringUTF(s.pairing_world));
    }
    return status;
}

// Takes the link's oldest video packet and hands it to the decoder.
// ONLOOKER_NO_RESULT if the link has none. Otherwise `header` gets the
// packet's kind, codec, width, height, payload size, distances and whether
// it gave a frame, and `times` its timestamp and pose time.
// The oldest wearer packet not yet taken (PROTOCOL.md, "The wearer's
// place"). `out` (4 values) gets its timestamp and the head's x, y and z in
// the camera's frame, metres.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_phoneLinkNextWearer(JNIEnv* env, jobject, jlong link,
                                                                             jdoubleArray out) {
    if (!out || env->GetArrayLength(out) < 4) return ONLOOKER_ERROR_ARGUMENT;
    onlooker_wearer w{};
    onlooker_status status = onlooker_phone_link_next_wearer(handle<onlooker_phone_link>(link), &w);
    if (status != ONLOOKER_OK) return status;
    const jdouble values[4] = {w.timestamp, w.head[0], w.head[1], w.head[2]};
    env->SetDoubleArrayRegion(out, 0, 4, values);
    return ONLOOKER_OK;
}

JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_decodeNextVideo(JNIEnv* env, jobject, jlong link,
                                                                         jlong decoder, jintArray header,
                                                                         jdoubleArray times) {
    onlooker_video_header h{};
    const uint8_t* payload = nullptr;
    onlooker_status status = onlooker_phone_link_next_video(handle<onlooker_phone_link>(link), &h, &payload);
    if (status != ONLOOKER_OK) return status;
    onlooker_status decoded = onlooker_decoder_decode(handle<onlooker_decoder>(decoder), &h, payload);
    const jint values[7] = {h.kind, h.codec, h.width, h.height, static_cast<jint>(h.payload_size),
                            h.distances, decoded == ONLOOKER_OK};
    if (header && env->GetArrayLength(header) >= 7) env->SetIntArrayRegion(header, 0, 7, values);
    const jdouble moments[2] = {h.timestamp, h.pose_time};
    if (times && env->GetArrayLength(times) >= 2) env->SetDoubleArrayRegion(times, 0, 2, moments);
    return ONLOOKER_OK;
}

// ------------------------------------------------------------- the decoder

JNIEXPORT jlong JNICALL Java_dev_onlooker_app_core_Native_decoderCreate(JNIEnv*, jobject) {
    onlooker_decoder* decoder = nullptr;
    return onlooker_decoder_create(&decoder) == ONLOOKER_OK ? to_long(decoder) : 0;
}

JNIEXPORT void JNICALL Java_dev_onlooker_app_core_Native_decoderDestroy(JNIEnv*, jobject, jlong decoder) {
    onlooker_decoder_destroy(handle<onlooker_decoder>(decoder));
}

// packets, decoded, failed, dropped, sessions.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_decoderStats(JNIEnv* env, jobject, jlong decoder,
                                                                      jlongArray out) {
    onlooker_decoder_stats s{};
    onlooker_status status = onlooker_decoder_get_stats(handle<onlooker_decoder>(decoder), &s);
    if (status != ONLOOKER_OK) return status;
    const jlong values[5] = {static_cast<jlong>(s.packets), static_cast<jlong>(s.decoded), static_cast<jlong>(s.failed),
                             static_cast<jlong>(s.dropped), static_cast<jlong>(s.sessions)};
    if (!out || env->GetArrayLength(out) < 5) return ONLOOKER_ERROR_ARGUMENT;
    env->SetLongArrayRegion(out, 0, 5, values);
    return status;
}

// The oldest decoded frame not yet taken, as a handle that must be given
// to frameRelease, or 0. `size`: width, height (the whole frame),
// distances. `timestamp`: one element.
JNIEXPORT jlong JNICALL Java_dev_onlooker_app_core_Native_decoderNextFrame(JNIEnv* env, jobject, jlong decoder,
                                                                           jintArray size, jdoubleArray timestamp) {
    onlooker_video_frame taken{};
    if (onlooker_decoder_next_frame(handle<onlooker_decoder>(decoder), &taken) != ONLOOKER_OK) return 0;
    auto* frame = new (std::nothrow) onlooker_video_frame(taken);
    if (!frame) {
        onlooker_video_frame_release(&taken);
        return 0;
    }
    const jint values[3] = {frame->width, frame->height, frame->distances};
    if (size && env->GetArrayLength(size) >= 3) env->SetIntArrayRegion(size, 0, 3, values);
    if (timestamp && env->GetArrayLength(timestamp) >= 1) env->SetDoubleArrayRegion(timestamp, 0, 1, &frame->timestamp);
    return to_long(frame);
}

// Copies the frame's two planes, rows without padding, into direct
// buffers: `luma` width by height bytes, `chroma` width by height / 2.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_frameCopy(JNIEnv* env, jobject, jlong frame, jobject luma,
                                                                   jobject chroma) {
    auto* f = handle<onlooker_video_frame>(frame);
    if (!f || !luma || !chroma) return ONLOOKER_ERROR_ARGUMENT;
    auto* to_luma = static_cast<uint8_t*>(env->GetDirectBufferAddress(luma));
    auto* to_chroma = static_cast<uint8_t*>(env->GetDirectBufferAddress(chroma));
    if (!to_luma || !to_chroma) return ONLOOKER_ERROR_ARGUMENT;
    onlooker_video_planes planes{};
    onlooker_status status = onlooker_video_frame_map(f, &planes);
    if (status != ONLOOKER_OK) return status;
    const size_t width = static_cast<size_t>(planes.width), height = static_cast<size_t>(planes.height);
    if (static_cast<size_t>(env->GetDirectBufferCapacity(luma)) < width * height ||
        static_cast<size_t>(env->GetDirectBufferCapacity(chroma)) < width * (height / 2)) {
        onlooker_video_frame_unmap(f);
        return ONLOOKER_ERROR_BUFFER;
    }
    for (size_t row = 0; row < height; row++)
        std::memcpy(to_luma + row * width, planes.luma + row * planes.luma_stride, width);
    for (size_t row = 0; row < height / 2; row++)
        std::memcpy(to_chroma + row * width, planes.chroma + row * planes.chroma_stride, width);
    onlooker_video_frame_unmap(f);
    return ONLOOKER_OK;
}

JNIEXPORT void JNICALL Java_dev_onlooker_app_core_Native_frameRelease(JNIEnv*, jobject, jlong frame) {
    auto* f = handle<onlooker_video_frame>(frame);
    if (!f) return;
    onlooker_video_frame_release(f);
    delete f;
}

JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_pictureCorrection(JNIEnv* env, jobject, jfloatArray intr,
                                                                            jfloatArray drawn, jfloatArray image,
                                                                            jfloatArray out) {
    if (!intr || !drawn || !image || !out || env->GetArrayLength(intr) != 6 || env->GetArrayLength(drawn) != 4 ||
        env->GetArrayLength(image) != 4 || env->GetArrayLength(out) != 9)
        return ONLOOKER_ERROR_ARGUMENT;
    float lens[6], from[4], to[4], matrix[9];
    env->GetFloatArrayRegion(intr, 0, 6, lens);
    env->GetFloatArrayRegion(drawn, 0, 4, from);
    env->GetFloatArrayRegion(image, 0, 4, to);
    onlooker_status status = onlooker_picture_correction(lens, from, to, matrix);
    if (status == ONLOOKER_OK) env->SetFloatArrayRegion(out, 0, 9, matrix);
    return status;
}

// The rule of depth's numbers (onlooker_depth_rule_get): range, zero level,
// far level, far slack, margin, ramp.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_depthRule(JNIEnv* env, jobject, jfloatArray out) {
    if (!out || env->GetArrayLength(out) != 6) return ONLOOKER_ERROR_ARGUMENT;
    onlooker_depth_rule rule{};
    onlooker_depth_rule_get(&rule);
    const float numbers[6] = {rule.range, rule.zero_level, rule.far_level, rule.far_slack, rule.margin, rule.ramp};
    env->SetFloatArrayRegion(out, 0, 6, numbers);
    return ONLOOKER_OK;
}

// The stage the phone shows (onlooker_phone_stage_of) for the link as it
// stands, or -1 if the link gives no state.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_phoneLinkStage(JNIEnv* env, jobject, jlong link,
                                                                        jboolean paired, jboolean finding_room,
                                                                        jboolean pictures, jstring world) {
    onlooker_phone_link_state s{};
    if (onlooker_phone_link_get_state(handle<onlooker_phone_link>(link), &s) != ONLOOKER_OK) return -1;
    onlooker_phone_facts facts{paired ? 1 : 0, finding_room ? 1 : 0, pictures ? 1 : 0};
    const char* w = world ? env->GetStringUTFChars(world, nullptr) : nullptr;
    jint stage = onlooker_phone_stage_of(&facts, &s, w ? w : "");
    if (w) env->ReleaseStringUTFChars(world, w);
    return stage;
}

JNIEXPORT jboolean JNICALL Java_dev_onlooker_app_core_Native_phoneLinkLinedUp(JNIEnv* env, jobject, jlong link,
                                                                              jstring world) {
    onlooker_phone_link_state s{};
    if (!world || onlooker_phone_link_get_state(handle<onlooker_phone_link>(link), &s) != ONLOOKER_OK) return JNI_FALSE;
    const char* w = env->GetStringUTFChars(world, nullptr);
    jboolean lined = w && onlooker_phone_lined_up(&s, w) ? JNI_TRUE : JNI_FALSE;
    if (w) env->ReleaseStringUTFChars(world, w);
    return lined;
}

// Takes the link's oldest sound packet. `format` gets channels, rate and the
// samples for each channel; `timestamp` the moment its first sample is
// played; `out`, a direct buffer, the samples. ONLOOKER_ERROR_BUFFER if
// `out` is too small: the packet is gone then.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_phoneLinkNextSound(JNIEnv* env, jobject, jlong link,
                                                                            jintArray format, jdoubleArray timestamp,
                                                                            jobject out) {
    if (!format || !timestamp || !out || env->GetArrayLength(format) < 3 || env->GetArrayLength(timestamp) < 1)
        return ONLOOKER_ERROR_ARGUMENT;
    onlooker_sound_header h{};
    const uint8_t* payload = nullptr;
    onlooker_status status = onlooker_phone_link_next_sound(handle<onlooker_phone_link>(link), &h, &payload);
    if (status != ONLOOKER_OK) return status;
    auto* to = static_cast<uint8_t*>(env->GetDirectBufferAddress(out));
    if (!to || static_cast<uint64_t>(env->GetDirectBufferCapacity(out)) < h.payload_size) return ONLOOKER_ERROR_BUFFER;
    std::memcpy(to, payload, h.payload_size);
    const jint values[3] = {h.channels, h.rate, static_cast<jint>(h.payload_size / (2u * static_cast<unsigned>(h.channels)))};
    env->SetIntArrayRegion(format, 0, 3, values);
    env->SetDoubleArrayRegion(timestamp, 0, 1, &h.timestamp);
    return ONLOOKER_OK;
}

JNIEXPORT jlong JNICALL Java_dev_onlooker_app_core_Native_soundTrackCreate(JNIEnv*, jobject, jdouble zero, jint rate) {
    onlooker_sound_track* track = nullptr;
    if (onlooker_sound_track_create(zero, rate, &track) != ONLOOKER_OK) return 0;
    return reinterpret_cast<jlong>(track);
}

JNIEXPORT void JNICALL Java_dev_onlooker_app_core_Native_soundTrackDestroy(JNIEnv*, jobject, jlong track) {
    if (track) onlooker_sound_track_destroy(handle<onlooker_sound_track>(track));
}

// `out` gets the position, the silence to write first and the samples to skip.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_soundTrackPlace(JNIEnv* env, jobject, jlong track,
                                                                         jdouble timestamp, jint samples,
                                                                         jlongArray out) {
    if (!out || env->GetArrayLength(out) < 3) return ONLOOKER_ERROR_ARGUMENT;
    int64_t position = 0;
    int silence = 0, skip = 0;
    onlooker_status status =
        onlooker_sound_track_place(handle<onlooker_sound_track>(track), timestamp, samples, &position, &silence, &skip);
    if (status != ONLOOKER_OK) return status;
    const jlong values[3] = {static_cast<jlong>(position), silence, skip};
    env->SetLongArrayRegion(out, 0, 3, values);
    return ONLOOKER_OK;
}

JNIEXPORT jlong JNICALL Java_dev_onlooker_app_core_Native_soundMixCreate(JNIEnv*, jobject, jint rate, jint channels,
                                                                         jint sources) {
    onlooker_sound_mix* mix = nullptr;
    if (onlooker_sound_mix_create(rate, channels, sources, &mix) != ONLOOKER_OK) return 0;
    return reinterpret_cast<jlong>(mix);
}

JNIEXPORT void JNICALL Java_dev_onlooker_app_core_Native_soundMixDestroy(JNIEnv*, jobject, jlong mix) {
    if (mix) onlooker_sound_mix_destroy(handle<onlooker_sound_mix>(mix));
}

// Returns how many of the samples were left out as late, or -1 on an error.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_soundMixAdd(JNIEnv* env, jobject, jlong mix, jint source,
                                                                     jshortArray samples, jint frames, jint channels) {
    if (!samples || frames < 0 || env->GetArrayLength(samples) < frames * channels) return -1;
    jshort* from = env->GetShortArrayElements(samples, nullptr);
    int late = 0;
    onlooker_status status = onlooker_sound_mix_add(handle<onlooker_sound_mix>(mix), source, from, frames, channels, &late);
    env->ReleaseShortArrayElements(samples, from, JNI_ABORT);
    return status == ONLOOKER_OK ? late : -1;
}

// Returns the samples moved to `out` for each channel, 0 if none is
// finished, -1 on an error. `position` gets where the first goes.
JNIEXPORT jint JNICALL Java_dev_onlooker_app_core_Native_soundMixTake(JNIEnv* env, jobject, jlong mix, jboolean all,
                                                                      jshortArray out, jint capacity,
                                                                      jlongArray position) {
    if (!out || !position || env->GetArrayLength(position) < 1) return -1;
    jshort* to = env->GetShortArrayElements(out, nullptr);
    int64_t at = 0;
    int frames = 0;
    onlooker_status status =
        onlooker_sound_mix_take(handle<onlooker_sound_mix>(mix), all ? 1 : 0, to, capacity, &at, &frames);
    env->ReleaseShortArrayElements(out, to, 0);
    if (status == ONLOOKER_NO_RESULT) return 0;
    if (status != ONLOOKER_OK) return -1;
    const jlong where = static_cast<jlong>(at);
    env->SetLongArrayRegion(position, 0, 1, &where);
    return frames;
}

}  // extern "C"
