/*
 * Onlooker core: the C API.
 *
 * One C++17 library behind every Onlooker plugin and app. This header is all
 * a wrapper sees. The rules:
 *
 * - Plain C. Opaque handles. Every function returns a status; nothing throws
 *   across the boundary.
 * - No callbacks. The wrapper polls (onlooker_aligner_next_event).
 * - A handle is used from one thread at a time, except a link's, which any
 *   thread may use at any time.
 * - Times are doubles in seconds. Positions are three floats in metres,
 *   rotations four floats (x, y, z, w).
 *
 * One convention for every position and rotation, in and out, on the phone's
 * side and the headset's: right-handed, y up, a camera looking along -z with
 * x to its right. It is OpenXR's and ARKit's, and what the wire carries
 * (docs/PROTOCOL.md, "Coordinates"). The core knows no engine and no device.
 * A wrapper whose engine differs converts at this boundary, both ways. For a
 * left-handed engine with y up and z forward (Unity):
 *
 *     position (x, y, z)     <->  (x, y, -z)
 *     rotation (x, y, z, w)  <->  (-x, -y, z, w)
 *
 * "Phone space" is the phone's own tracking space. "Headset space" is
 * relative to the room anchor the wrapper keeps. Both have gravity along -y.
 *
 * The wire format is docs/PROTOCOL.md.
 */
#ifndef ONLOOKER_H
#define ONLOOKER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ basics */

typedef enum onlooker_status {
    ONLOOKER_OK = 0,
    ONLOOKER_NO_RESULT = 1,          /* nothing to give: no event, no pose, a message to ignore */
    ONLOOKER_ERROR_ARGUMENT = -1,    /* a null pointer or a value out of range */
    ONLOOKER_ERROR_FORMAT = -2,      /* the input is malformed */
    ONLOOKER_ERROR_BUFFER = -3,      /* the output buffer is too small; the size needed is given */
    ONLOOKER_ERROR_INTERNAL = -4,    /* out of memory, a broken encoder or decoder, or a bug */
    ONLOOKER_ERROR_UNSUPPORTED = -5, /* not available on this platform */
    ONLOOKER_ERROR_NETWORK = -6      /* a socket could not be opened: a port in use, a bad address */
} onlooker_status;

/* The protocol version this library speaks. */
#define ONLOOKER_PROTOCOL_VERSION 2
/* Ports on the phone (PROTOCOL.md, "Roles"). */
#define ONLOOKER_CONTROL_PORT 47800
#define ONLOOKER_VIDEO_PORT 47801

/* The library's version: its release tag without the v ("0.2.0"). A build
 * after the tag adds how far past it it is ("0.2.0-3-gabc1234"). */
const char* onlooker_version(void);

/* --------------------------------------------------------- the pairing QR */

typedef struct onlooker_pair_info {
    char host[64];      /* the phone's IPv4 address */
    int port;           /* control port */
    char key[32];       /* session key; empty if absent */
    float size_mm;      /* the code's printed width */
} onlooker_pair_info;

/* Reads `onlooker://pair?h=...&p=...&k=...&s=...`. A missing port or size
 * takes the protocol's value (47800, 50 mm). ONLOOKER_ERROR_FORMAT if it is
 * not a pairing URL or has no host. */
onlooker_status onlooker_pair_url_parse(const char* url, onlooker_pair_info* out);

/* Writes the pairing URL, nul-terminated. `written` (optional) gets its
 * length without the nul, or on ONLOOKER_ERROR_BUFFER the size needed. */
onlooker_status onlooker_pair_url_format(const onlooker_pair_info* info, char* buffer,
                                         size_t capacity, size_t* written);

/* ------------------------------------------------------ control messages */

typedef enum onlooker_message_type {
    ONLOOKER_MESSAGE_HELLO = 1,   /* headset to phone */
    ONLOOKER_MESSAGE_PING = 2,    /* headset to phone */
    ONLOOKER_MESSAGE_INFO = 3,    /* phone to headset */
    ONLOOKER_MESSAGE_PONG = 4,    /* phone to headset */
    ONLOOKER_MESSAGE_POSE = 5,    /* phone to headset */
    ONLOOKER_MESSAGE_BYE = 6      /* either way */
} onlooker_message_type;

/* The length of a sid or a world id as text, without the nul (PROTOCOL.md,
 * "Version 2"). */
#define ONLOOKER_ID_LENGTH 16

/* The key the stand-ins and the package's test run use when none is given.
 * For tests only: a real phone makes a random one for each pairing. */
#define ONLOOKER_STAND_IN_KEY "standinstandin00"

/* One decoded control message. Only the fields of its type are set; the rest
 * are zero. Positions and rotations are as sent, in phone space. */
typedef struct onlooker_message {
    int type;            /* onlooker_message_type */
    int reset;           /* hello */
    int id;              /* ping, pong */
    double ts;           /* ping, pong: headset clock */
    double pt;           /* info, pong, pose: phone clock */
    float position[3];   /* pose: the back camera's lens, metres */
    float rotation[4];   /* pose */
    int state;           /* pose: 2 normal, 1 limited, 0 none */
    int epoch;           /* pose */
    int key;             /* pose: 1 if the phone kept this frame's image */
    char model[64];      /* info */
    float qr_mm;         /* info */
    int has_lever;       /* info */
    float lever[3];      /* info: lens to QR centre in the camera's frame, metres (sent in mm) */
    int has_intr;        /* info */
    float intr[6];       /* info: fx, fy, cx, cy, width, height in pixels */
    int sound;           /* info: 1 if the phone takes sound packets */
    int has_pairing;     /* ping: the headset said where its pairing stands */
    int pairing;         /* ping: onlooker_pairing */
    int pairings;        /* ping: locks since the link started */
    int depth;           /* info: 1 if the phone takes frames that carry distances */
    int no_hands;        /* info: 1 if the phone wants pictures without the hands the headset draws */
    int version;         /* hello, info: `v`; 0 if absent */
    char world[ONLOOKER_ID_LENGTH + 1]; /* info: the phone's world id `w`. ping: `pw`, the world the
                                          * headset's alignment was made in. Empty if absent */
    int forget;          /* bye: the sender drops the pairing */
    int has_drawing;     /* ping: the headset said whether its app is drawing (`dr`) */
    int drawing;         /* ping: 1 drawing, 0 paused or off the wearer's head */
    /* Set by the link, not sent: which of the sender's runs this came from,
     * counting from 1. It goes up when the sender's app starts again (a new
     * sid). 0 from the decoder alone. */
    int session;
    int wearer;          /* info: 1 if the phone takes wearer packets */
} onlooker_message;

/* Where the headset's pairing stands (PROTOCOL.md, `ping`). */
typedef enum onlooker_pairing {
    ONLOOKER_PAIRING_WAITING = 0,   /* no readings of the code yet */
    ONLOOKER_PAIRING_LINING_UP = 1, /* fitting readings; also while pairing again */
    ONLOOKER_PAIRING_LOCKED = 2
} onlooker_pairing;

/* Decodes one datagram. ONLOOKER_NO_RESULT for a well-formed message of an
 * unknown type (to be ignored), ONLOOKER_ERROR_FORMAT for anything else that
 * is not a valid message. Unknown fields are ignored. */
onlooker_status onlooker_message_decode(const char* data, size_t size, onlooker_message* out);

/* Encoders. Each writes one datagram, nul-terminated, into `buffer`.
 * `written` (optional) gets its length without the nul, or on
 * ONLOOKER_ERROR_BUFFER the size needed. */

/* Headset to phone. Carries `v: 1`. */
onlooker_status onlooker_encode_hello(int reset, char* buffer, size_t capacity, size_t* written);
/* Either way. */
onlooker_status onlooker_encode_bye(int forget, char* buffer, size_t capacity, size_t* written);
/* `pairing` (onlooker_pairing) and `pairings` are sent as `pa` and `pn`;
 * a negative `pairing` leaves both out. `world`: the world id the
 * headset's alignment was made in, sent as `pw`; null or empty leaves it
 * out. `drawing`: 1 or 0, sent as `dr`; negative leaves it out. */
onlooker_status onlooker_encode_ping(int id, double ts, int pairing, int pairings, const char* world, int drawing,
                                     char* buffer, size_t capacity, size_t* written);

/* Phone to headset. Positions and rotations in phone space; `lever_mm` in
 * millimetres; `intr` may be null before the first camera frame. `sound`
 * and `depth`: 1 if the phone takes sound packets, and frames that carry
 * distances. `no_hands`: 1 if it wants pictures without the hands the
 * headset draws. `wearer`: 1 if it takes wearer packets. `world`: the
 * phone's world id, or null or empty to leave it out. Carries `v: 1`. */
onlooker_status onlooker_encode_info(const char* model, float qr_mm, const float lever_mm[3],
                                     const float intr[6], int sound, int depth, int no_hands, int wearer,
                                     const char* world, double pt, char* buffer, size_t capacity,
                                     size_t* written);
onlooker_status onlooker_encode_pong(int id, double ts, double pt, char* buffer, size_t capacity,
                                     size_t* written);
onlooker_status onlooker_encode_pose(double pt, const float position[3], const float rotation[4],
                                     int state, int epoch, int key, char* buffer, size_t capacity,
                                     size_t* written);

/* ----------------------------------------------------------- video packets */

#define ONLOOKER_VIDEO_HEADER_SIZE 24
#define ONLOOKER_VIDEO_MAX_PAYLOAD (8u * 1024u * 1024u)

typedef enum onlooker_video_kind {
    ONLOOKER_VIDEO_SETTINGS = 0,
    ONLOOKER_VIDEO_KEY_FRAME = 1,
    ONLOOKER_VIDEO_FRAME = 2
} onlooker_video_kind;

typedef enum onlooker_video_codec {
    ONLOOKER_CODEC_H264 = 0,
    ONLOOKER_CODEC_HEVC = 1
} onlooker_video_codec;

typedef struct onlooker_video_header {
    int kind;                /* onlooker_video_kind */
    int codec;               /* onlooker_video_codec */
    int width;               /* of the picture */
    int height;              /* of the colour half; the encoded frame is twice as tall */
    uint32_t payload_size;   /* bytes after the header */
    double timestamp;        /* phone clock: the moment the picture's content stands for */
    double pose_time;        /* phone clock: the phone pose it was drawn from. On the wire it is how
                              * long before `timestamp`, in tenths of a millisecond, in two bytes;
                              * a header that does not say (zero there) reads as `timestamp` */
    int distances;           /* 1 if the frame carries distances (PROTOCOL.md, "Distances"): the top
                              * bit of the codec's byte on the wire */
} onlooker_video_header;

/* The 24 bytes in front of every packet on the video channel. A `pose_time`
 * that is not finite, not before `timestamp` or more than 6.5535 s before
 * it is written as not said. */
onlooker_status onlooker_video_header_write(const onlooker_video_header* header,
                                            uint8_t out[ONLOOKER_VIDEO_HEADER_SIZE]);
/* ONLOOKER_ERROR_FORMAT on a wrong magic, kind or codec, or a payload over
 * ONLOOKER_VIDEO_MAX_PAYLOAD: the reader then closes the connection. */
onlooker_status onlooker_video_header_read(const uint8_t in[ONLOOKER_VIDEO_HEADER_SIZE],
                                           onlooker_video_header* out);

/* ----------------------------------------------------------- sound packets */

/* The kind byte of a sound packet (PROTOCOL.md, "Sound"). It travels on the
 * video channel but is no video packet: onlooker_video_header_read refuses
 * it. */
#define ONLOOKER_SOUND_KIND 3

typedef struct onlooker_sound_header {
    int channels;            /* 1 or 2 */
    int rate;                /* samples a second, each channel */
    uint32_t payload_size;   /* bytes after the header: 2 for each sample of each channel */
    double timestamp;        /* phone clock: the moment the first sample is played */
} onlooker_sound_header;

/* The 24 bytes in front of a sound packet. ONLOOKER_ERROR_ARGUMENT for
 * channels other than 1 or 2, a rate under 1, or a payload that is not a
 * whole number of samples for every channel. */
onlooker_status onlooker_sound_header_write(const onlooker_sound_header* header,
                                            uint8_t out[ONLOOKER_VIDEO_HEADER_SIZE]);
/* ONLOOKER_ERROR_FORMAT for anything that is not a sound packet's header. */
onlooker_status onlooker_sound_header_read(const uint8_t in[ONLOOKER_VIDEO_HEADER_SIZE],
                                           onlooker_sound_header* out);

/* ---------------------------------------------------------- wearer packets */

/* The kind byte of a wearer packet (PROTOCOL.md, "The wearer's place"). It
 * travels on the video channel, between the video's and the sound's
 * packets. */
#define ONLOOKER_WEARER_KIND 4
/* A whole wearer packet: the 24 bytes and three floats. */
#define ONLOOKER_WEARER_PACKET_SIZE (ONLOOKER_VIDEO_HEADER_SIZE + 12)

/* Where the wearer's head is at `timestamp` (phone clock, the timestamp of
 * the picture it goes with): the point midway between the eyes, in the
 * frame of the phone's camera, metres. The lens looks along -z, so -z is
 * the head's distance as the content's distances are measured. */
typedef struct onlooker_wearer {
    double timestamp;
    float head[3];
} onlooker_wearer;

/* A whole wearer packet. ONLOOKER_ERROR_ARGUMENT for a number that is not
 * finite. */
onlooker_status onlooker_wearer_packet_write(const onlooker_wearer* wearer,
                                             uint8_t out[ONLOOKER_WEARER_PACKET_SIZE]);
/* Reads the 24 bytes and the payload after them, `size` bytes in all.
 * ONLOOKER_ERROR_FORMAT for anything that is not a wearer packet. */
onlooker_status onlooker_wearer_packet_read(const uint8_t* in, size_t size, onlooker_wearer* out);

/* Where a recording's sound goes, so that the track has no holes
 * (PROTOCOL.md, "Sound"). Packets' samples follow one another; a packet
 * whose timestamp is off from the count by more than half its own length is
 * put where its timestamp says, with silence before it or its first samples
 * left out. */
typedef struct onlooker_sound_track onlooker_sound_track;

/* `zero`: the phone-clock time of the track's first sample (the recording's
 * first picture). `rate`: of every packet that will be placed. */
onlooker_status onlooker_sound_track_create(double zero, int rate, onlooker_sound_track** out);
void onlooker_sound_track_destroy(onlooker_sound_track* track);
/* One packet of `samples` samples for each channel, stamped `timestamp`.
 * Write `silence` samples of silence, then the packet without its first
 * `skip` samples; `position` is where the first of all those goes, counted
 * in samples from the track's zero. A packet from before the zero is
 * skipped, wholly or in part. */
onlooker_status onlooker_sound_track_place(onlooker_sound_track* track, double timestamp, int samples, int64_t* position,
                                           int* silence, int* skip);

/* Several sources of sound added together on one track: the headset app's
 * and the phone's microphone (DESIGN.md, "Sound"). Each source is a stream
 * without holes from the track's zero, at the track's rate: place its
 * packets with an onlooker_sound_track of its own and write the silence
 * that asks for. A sample is finished once every source has got past it,
 * or once the source furthest on is half a second ahead of it, so a source
 * that has stopped or never started does not hold the others up for longer. */
typedef struct onlooker_sound_mix onlooker_sound_mix;

/* The most sources one mix takes. */
#define ONLOOKER_SOUND_MIX_SOURCES 8

/* `rate`: samples a second, of the track and of every source. `channels`:
 * of the track, 1 or 2. `sources`: 1 to ONLOOKER_SOUND_MIX_SOURCES. */
onlooker_status onlooker_sound_mix_create(int rate, int channels, int sources, onlooker_sound_mix** out);
void onlooker_sound_mix_destroy(onlooker_sound_mix* mix);
/* The next `frames` samples of source number `source` (from 0), 16 bits,
 * `channels` of them taking turns: 1 or 2, whatever the track has (one is
 * put on both of two; two are halved into one). `late`: how many of them
 * were left out because their stretch was finished already. */
onlooker_status onlooker_sound_mix_add(onlooker_sound_mix* mix, int source, const int16_t* samples, int frames,
                                       int channels, int* late);
/* Moves up to `capacity` finished samples for each channel to `out`; sums
 * are held at the ends of 16 bits. `position`: where the first goes,
 * counted in samples from the track's zero. `all` not 0: everything any
 * source has brought is finished (the recording ends). ONLOOKER_NO_RESULT
 * if none is finished. */
onlooker_status onlooker_sound_mix_take(onlooker_sound_mix* mix, int all, int16_t* out, int capacity,
                                        int64_t* position, int* frames);

/* ------------------------------------------------------- the packed frame */

/* What the encoder takes: the extra view twice, colour on top and alpha below
 * (PROTOCOL.md, "The frame"), in the 4:2:0 layout of a frame `width` by
 * `2 * height`. One byte a sample, rows of `width` bytes, no padding:
 *
 *   rows 0 to h-1        brightness of the colour half (BT.709, video range)
 *   rows h to 2h-1       alpha, as brightness (video range)
 *   rows 2h to 2.5h-1    colour difference of the colour half at half size,
 *                        blue and red taking turns along a row
 *   rows 2.5h to 3h-1    colour difference of the alpha half: 128
 *
 * `width` and `height` are the picture's (one half), both even. An engine's
 * shader writes this into a one-byte target `width` by `3 * height`.
 * Returns its size in bytes, `width * 3 * height`, or 0 for a size that is
 * not valid. */
size_t onlooker_packed_frame_size(int width, int height);

/* Distances in the packed frame (DESIGN.md, "Depth"; PROTOCOL.md,
 * "Distances"). A frame carries them when the phone asks for them.
 *
 * How far each bit of content is from the lens, along the way the lens
 * looks, goes where the frame has room: the blue colour difference of the
 * alpha half (rows 2.5h to 3h-1, the first of each pair), one value for
 * each two by two pixels. The video's levels 16 to 240 are laid evenly over
 * 0 to onlooker_depth_range() metres; 240 is that far, farther, or nothing
 * there. An engine's shader writes onlooker_depth_level(metres) / 255; a
 * phone puts the level a decoder hands back into onlooker_depth_metres.
 * Neither rounds. */
float onlooker_depth_range(void);
float onlooker_depth_level(float metres);
float onlooker_depth_metres(float level);

/* The rule of depth: how much of the real thing shows in front of content,
 * 0 (the content covers it) to 1 (it covers the content). `real_metres` is
 * the phone's own measure of the real thing at a place (its depth sensor);
 * `level` is the content's distance there as the frame carries it.
 *   - No distance for the content (the far level, less
 *     onlooker_depth_rule.far_slack), or none for the real thing (not above
 *     0, or not a number): 0. The content stays, as without depth.
 *   - Otherwise 0 until the real thing is nearer than the content by
 *     `margin`, then rising to 1 over `ramp` more. The margin keeps a
 *     headset's drawn hands in front of the real hands they lie on.
 * A phone does this sum on every pixel in a shader of its own, with the
 * numbers onlooker_depth_rule_get gives, and is tested against this one. */
typedef struct onlooker_depth_rule {
    float range;        /* metres the levels are laid over */
    float zero_level;   /* the level at 0 m */
    float far_level;    /* the level at `range`, farther, or nothing there */
    float far_slack;    /* levels: this close to far_level is read as far */
    float margin;       /* metres */
    float ramp;         /* metres */
} onlooker_depth_rule;
void onlooker_depth_rule_get(onlooker_depth_rule* out);
float onlooker_real_in_front(float real_metres, float level);

/* What the distances in a frame say, for checks and logs. `chroma` is the
 * frame's colour difference, rows `stride` bytes apart: a packed frame's
 * from its row 2h (stride `width`), or a decoded frame's own plane
 * (onlooker_video_planes). `width` and `height` are the picture's. */
typedef struct onlooker_depth_summary {
    uint32_t values;    /* distances in the frame */
    uint32_t content;   /* of those, nearer than "far" */
    float nearest;      /* metres: 1 in 100 of the content is nearer; 0 if there is none */
    float median;       /* of the content, metres */
    float farthest;     /* metres: 99 in 100 of the content are nearer */
} onlooker_depth_summary;
/* ONLOOKER_ERROR_ARGUMENT for a size that is not valid. */
onlooker_status onlooker_depth_summary_read(const uint8_t* chroma, size_t stride, int width, int height,
                                            onlooker_depth_summary* out);

/* ------------------------------------------------------------ the encoder */

/* Hardware video encoder, fed packed frames, giving packets ready to send on
 * the video channel. Android only (AMediaCodec); elsewhere create gives
 * ONLOOKER_ERROR_UNSUPPORTED. One thread at a time, which may both submit
 * and take packets. */
typedef struct onlooker_encoder onlooker_encoder;

typedef struct onlooker_encoder_settings {
    int codec;      /* onlooker_video_codec */
    int width;      /* of the picture; the encoded frame is width by 2 * height */
    int height;
    int fps;        /* frames a second the caller means to submit */
    int bitrate;    /* bits a second */
    int distances;  /* 1 if the packed frames carry distances: every packet's header then says so */
} onlooker_encoder_settings;

typedef struct onlooker_encoder_info {
    char name[128];         /* the encoder the OS gave */
    int full_settings;      /* 0 if it refused the extra settings and runs on the plain ones */
    int color_format;       /* the OS's code for the input layout it took */
    int luma_stride;        /* bytes from one row to the next in its input */
    int luma_rows;          /* rows of its luma plane: its slice height */
    uint64_t submitted;     /* frames taken in */
    uint64_t dropped;       /* frames refused: no free input buffer */
    uint64_t encoded;       /* frames out, stream settings not counted */
    uint64_t key_frames;
    uint64_t bytes;         /* payload bytes out */
} onlooker_encoder_info;

/* `message` (optional) gets why, if it fails: ONLOOKER_ERROR_UNSUPPORTED if
 * this platform or OS has no encoder for the settings, ONLOOKER_ERROR_ARGUMENT
 * if they are out of range. */
onlooker_status onlooker_encoder_create(const onlooker_encoder_settings* settings, onlooker_encoder** out,
                                        char* message, size_t capacity);
void onlooker_encoder_destroy(onlooker_encoder* encoder);

/* One packed frame of the settings' size (`size` must equal
 * onlooker_packed_frame_size), with the two times its packet's header will
 * carry: the moment its content stands for and the time of the phone pose
 * it was drawn from, both in the phone's clock (onlooker_aligner_picture
 * gives the second). Never waits: ONLOOKER_NO_RESULT if the encoder has no
 * room, and the frame is left out and counted. ONLOOKER_ERROR_INTERNAL if
 * the encoder broke: destroy it and make a new one. */
onlooker_status onlooker_encoder_submit(onlooker_encoder* encoder, const uint8_t* frame, size_t size,
                                        double timestamp, double pose_time);

/* The next packet, its 24-byte header included, waiting up to `wait`
 * seconds for one (0: not at all). `packet` stays valid until the next call
 * on this encoder. ONLOOKER_NO_RESULT if there is none yet. */
onlooker_status onlooker_encoder_next_packet(onlooker_encoder* encoder, double wait, const uint8_t** packet,
                                             size_t* size);

onlooker_status onlooker_encoder_get_info(const onlooker_encoder* encoder, onlooker_encoder_info* out);

/* ------------------------------------------------------------ the decoder */

/* Hardware video decoder, fed the video channel's packets. On Apple
 * (VideoToolbox, iOS and macOS) and Android (AMediaCodec); elsewhere create
 * gives ONLOOKER_ERROR_UNSUPPORTED. One thread at a time. */
typedef struct onlooker_decoder onlooker_decoder;

/* A decoded frame. `width` by `height` is the whole frame: twice the
 * picture's height, colour on top, alpha below. `native` is the platform's
 * image, with one reference that belongs to whoever has the frame; give it
 * up once, with onlooker_video_frame_release or by taking it over (Apple: a
 * CVPixelBufferRef, 420YpCbCr8BiPlanarVideoRange, released with CFRelease;
 * Android: the core's own copy, read with onlooker_video_frame_map). */
typedef struct onlooker_video_frame {
    double timestamp;       /* as the packet header gave it */
    int width;
    int height;
    void* native;
    int distances;          /* 1 if the packet's header said the frame carries distances */
} onlooker_video_frame;

typedef struct onlooker_decoder_stats {
    uint64_t packets;       /* handed in */
    uint64_t decoded;       /* frames out */
    uint64_t failed;        /* pictures that did not decode */
    uint64_t dropped;       /* decoded frames not taken before newer ones pushed them out */
    uint64_t sessions;      /* decoder sessions started: one per change of stream settings */
} onlooker_decoder_stats;

/* The bytes of a decoded frame, between map and unmap. */
typedef struct onlooker_video_planes {
    const uint8_t* luma;
    size_t luma_stride;
    const uint8_t* chroma;  /* blue and red taking turns; half width, half height */
    size_t chroma_stride;
    int width;
    int height;
} onlooker_video_planes;

onlooker_status onlooker_decoder_create(onlooker_decoder** out);
void onlooker_decoder_destroy(onlooker_decoder* decoder);

/* One packet: its header, as onlooker_video_header_read gave it, and its
 * payload. Decodes before returning. Every packet must go in, in order: each
 * frame builds on the one before. ONLOOKER_OK if it gave a frame,
 * ONLOOKER_NO_RESULT if not (stream settings alone, waiting for a key frame,
 * or a picture that did not decode: see the stats). */
onlooker_status onlooker_decoder_decode(onlooker_decoder* decoder, const onlooker_video_header* header,
                                        const uint8_t* payload);

/* The oldest decoded frame not yet taken, or ONLOOKER_NO_RESULT. */
onlooker_status onlooker_decoder_next_frame(onlooker_decoder* decoder, onlooker_video_frame* out);

onlooker_status onlooker_decoder_get_stats(const onlooker_decoder* decoder, onlooker_decoder_stats* out);

/* Gives up the frame's reference; `native` becomes null. Null is allowed. */
void onlooker_video_frame_release(onlooker_video_frame* frame);
onlooker_status onlooker_video_frame_map(const onlooker_video_frame* frame, onlooker_video_planes* out);
onlooker_status onlooker_video_frame_unmap(const onlooker_video_frame* frame);

/* ----------------------------------------------------------- the cipher */

/* What encrypts a link (PROTOCOL.md, "Keys and the cipher"): ChaCha20-
 * Poly1305 as in RFC 8439 and HKDF with SHA-512 as in RFC 5869. The
 * protocol around them (keys, nonces, framing, the replay check) is the
 * core's, the same on every device. Only these three functions can come
 * from outside: a link is made with the core's own, or with ones the
 * caller hands in from its platform's encryption.
 *
 * Each returns 0 when done and anything else when not. The core hands
 * them no null pointer, also where a size is 0. A link calls them from its
 * own thread and from its callers' threads, at the same time: they must be
 * safe for that, must not call the link, and `context` must outlive every
 * link made with it. */
#define ONLOOKER_CIPHER_KEY_SIZE 32
#define ONLOOKER_CIPHER_NONCE_SIZE 12
#define ONLOOKER_CIPHER_TAG_SIZE 16

typedef struct onlooker_cipher {
    void* context;   /* handed back in each call; may be null */
    /* Encrypts `size` bytes of `plain` into `sealed` and writes the tag,
     * which also signs the `aad_size` bytes of `aad`. `plain` and `sealed`
     * are the same buffer or do not overlap. */
    int (*seal)(void* context, const uint8_t* key, const uint8_t* nonce, const uint8_t* aad, size_t aad_size,
                const uint8_t* plain, size_t size, uint8_t* sealed, uint8_t* tag);
    /* The reverse. Not 0, and nothing useful in `plain`, if the tag does
     * not fit: another key, or something was changed. */
    int (*open)(void* context, const uint8_t* key, const uint8_t* nonce, const uint8_t* aad, size_t aad_size,
                const uint8_t* sealed, size_t size, const uint8_t* tag, uint8_t* plain);
    /* HKDF: `out_size` bytes from `key` (of any size), `salt` and `info`. */
    int (*derive)(void* context, const uint8_t* key, size_t key_size, const uint8_t* salt, size_t salt_size,
                  const uint8_t* info, size_t info_size, uint8_t* out, size_t out_size);
} onlooker_cipher;

/* The core's own, from Monocypher. Null in a core built without it
 * (ONLOOKER_BUILTIN_CIPHER off, as for the iPhone, which hands in the
 * system's). */
const onlooker_cipher* onlooker_cipher_builtin(void);

/* ------------------------------------------------------------- the link */

/* The two channels of PROTOCOL.md, version 2, on either device: control
 * over UDP, video over TCP, both encrypted with keys made from the QR's
 * `k`, by the link's cipher (above). A datagram or a video record that does
 * not open is dropped. Each link runs one thread of its own, which
 * answers at once what must be answered at once (pongs, the phone's info),
 * keeps the protocol's timers (hellos, pings, reconnecting the video) and
 * notes when each message arrived. The caller polls for the rest.
 *
 * Unlike the other handles, a link may be used from several threads at once:
 * the headset's frame loop takes messages while its encoder thread sends
 * video.
 *
 * The link keeps time on the caller's clock: each call that takes `now` sets
 * it, and between calls the link counts on by itself. Call one of them at
 * least once a frame. */

typedef enum onlooker_link_event_kind {
    ONLOOKER_LINK_HELLO = 1,          /* phone: a headset said hello; `reset` asks for a clean map */
    ONLOOKER_LINK_VIDEO_OPENED = 2,   /* phone: a headset opened the video connection */
    ONLOOKER_LINK_VIDEO_CLOSED = 3,   /* phone: it closed, or sent a bad header and was closed */
    ONLOOKER_LINK_LOST = 4,           /* phone: no ping for 3 s; a hello or ping that opens ends it */
    ONLOOKER_LINK_BYE = 5             /* phone: the headset said bye; `forget`: drop the pairing */
} onlooker_link_event_kind;

typedef struct onlooker_link_event {
    int kind;               /* onlooker_link_event_kind */
    int reset;              /* hello */
    char address[64];       /* the headset's */
    double time;            /* the caller's clock */
    int forget;             /* bye */
} onlooker_link_event;

/* ---- the headset's side */

typedef struct onlooker_headset_link onlooker_headset_link;

typedef struct onlooker_headset_link_state {
    int has_details;        /* an info with lever and intr has arrived; hellos stop */
    int video_open;
    int clock_known;
    double clock_offset;    /* phone time minus headset time, from the quickest recent ping */
    double round_trip;      /* of that ping, seconds */
    uint64_t hellos, pings, pongs, infos, poses;
    uint64_t messages_dropped;  /* not taken before newer ones pushed them out */
    uint64_t bad_messages;      /* datagrams that were not valid messages */
    uint64_t video_connections, video_sent, video_bytes;
    uint64_t video_dropped;     /* packets left out: no connection, no room, or waiting for a key frame */
    int takes_sound;            /* the phone's info says it takes sound packets */
    uint64_t sound_sent;        /* sound packets written to the connection */
    uint64_t sound_dropped;     /* blocks left out: no connection, no room, or the clocks not yet known */
    int takes_depth;            /* the phone's info says it takes frames that carry distances */
    int no_hands;               /* the phone's info asks for pictures without the hands the headset draws */
    int lost;                   /* heard from the phone once, and not for the lost time since (or it said bye) */
    int phone_sessions;         /* the phone's runs heard so far: 2 or more means its app started again */
    char world[ONLOOKER_ID_LENGTH + 1]; /* the phone's world id, from its newest info */
    int bye;                    /* the phone said bye, and nothing since */
    int bye_forget;             /* that bye asked to drop the pairing */
    uint64_t unopened;          /* datagrams that did not open with the key: another phone, or a wrong key */
    uint64_t old_version;       /* datagrams of an older protocol version: the phone's app is too old */
    int takes_wearer;           /* the phone's info says it takes wearer packets */
    uint64_t wearer_sent;       /* wearer packets written to the connection */
    uint64_t wearer_dropped;    /* left out: no connection or no room */
} onlooker_headset_link_state;

/* Starts the link to the phone in `pair` (from onlooker_pair_url_parse): a
 * hello with reset at once, hellos every 0.5 s until the phone's details
 * arrive, pings, and the video connection, retried every second.
 * `video_port` 0 is the protocol's. `now` is the headset's clock.
 * ONLOOKER_ERROR_NETWORK if the address is not usable; `message` (optional)
 * says why. To pair with another phone, destroy it and make a new one.
 * ONLOOKER_ERROR_ARGUMENT if `pair` has no key. `cipher`: what encrypts the
 * link, copied; null for the core's own. ONLOOKER_ERROR_UNSUPPORTED if it
 * is null and this build has none, or one of its functions is missing;
 * ONLOOKER_ERROR_INTERNAL if it made no keys. */
onlooker_status onlooker_headset_link_create(const onlooker_pair_info* pair, int video_port, double now,
                                             const onlooker_cipher* cipher, onlooker_headset_link** out,
                                             char* message, size_t capacity);
/* The same for a pairing kept from before the app started again
 * (onlooker_pairing_record): the first hello has no reset, so the phone
 * keeps its map. */
onlooker_status onlooker_headset_link_create_resumed(const onlooker_pair_info* pair, int video_port, double now,
                                                     const onlooker_cipher* cipher, onlooker_headset_link** out,
                                                     char* message, size_t capacity);
/* Sends `bye` three times at once (PROTOCOL.md, "Ending"). `forget`: the
 * phone should drop the pairing too. */
onlooker_status onlooker_headset_link_send_bye(onlooker_headset_link* link, int forget);
void onlooker_headset_link_destroy(onlooker_headset_link* link);

/* The oldest message from the phone not yet taken (info, pong, pose), and
 * the headset time it arrived: what onlooker_aligner_add_message wants.
 * ONLOOKER_NO_RESULT if none. Sets the link's clock to `now`. */
onlooker_status onlooker_headset_link_next_message(onlooker_headset_link* link, double now, onlooker_message* out,
                                                   double* arrival);

/* One packet from onlooker_encoder_next_packet, header included; copied.
 * Never waits. ONLOOKER_NO_RESULT if it was left out: no video connection,
 * no room (the network is slower than the video), or a frame after one left
 * out, until the next key frame. ONLOOKER_ERROR_FORMAT if it is not a
 * packet. */
onlooker_status onlooker_headset_link_send_video(onlooker_headset_link* link, const uint8_t* packet, size_t size);

/* One block of the app's sound, as its sound engine hands it over: `frames`
 * samples for each of `channels` channels taking turns, from -1 to 1.
 * `sample_time` is the engine's own clock for the block's first sample: it
 * counts samples, so it has no jitter, but it is not the caller's clock.
 * `now` is the caller's clock at this call. From the two, over the blocks
 * so far, the link works out when a sample is handed to the system at the
 * latest, stamps the block with that in the phone's clock, and queues it.
 * Only the first two channels are sent. May be called from the sound
 * engine's thread; never waits for the network.
 * ONLOOKER_NO_RESULT if the block was left out: the phone does not take
 * sound, there is no video connection, a clock is not known yet (the
 * phone's, or the engine's against the caller's: the first
 * 2 s of blocks), or there is no room. */
onlooker_status onlooker_headset_link_send_sound(onlooker_headset_link* link, double now, double sample_time, int rate,
                                                 int channels, const float* samples, size_t frames);
/* How long after a block is handed over (onlooker_headset_link_send_sound)
 * its first sample is heard, in seconds: what the sound engine holds ahead,
 * and what the system and the speakers take. Added to the timestamp of
 * every sound packet from then on, which is the moment the sample is
 * played (PROTOCOL.md, "Sound"). 0 until set. It depends on the headset and
 * the engine, so the caller knows it and the core does not.
 * ONLOOKER_ERROR_ARGUMENT if it is negative or more than a second. */
onlooker_status onlooker_headset_link_set_sound_delay(onlooker_headset_link* link, double seconds);

/* Where the wearer's head is for the picture stamped `wearer->timestamp`
 * (onlooker_wearer; PROTOCOL.md, "The wearer's place"). Call it as the
 * picture is drawn, before the picture goes to the encoder, so that it
 * reaches the phone first. Never waits for the network.
 * ONLOOKER_NO_RESULT if it was left out: the phone does not take wearer
 * packets (takes_wearer in the state), there is no video connection, or
 * there is no room. */
onlooker_status onlooker_headset_link_send_wearer(onlooker_headset_link* link, const onlooker_wearer* wearer);

onlooker_status onlooker_headset_link_get_state(onlooker_headset_link* link, onlooker_headset_link_state* out);

/* Where the pairing stands (onlooker_pairing), how many times the
 * alignment has locked, and the phone's world the alignment in use was
 * made in (onlooker_aligner_get_world; null or empty: there is none):
 * carried by every ping, and a ping goes at once when any of them changes.
 * Until this is called, pings carry none. Call it once a frame with the
 * aligner's state. ONLOOKER_ERROR_ARGUMENT for a pairing outside the enum,
 * a negative count or a world longer than an id. */
onlooker_status onlooker_headset_link_set_pairing(onlooker_headset_link* link, int pairing, int pairings,
                                                  const char* world);

/* Whether the headset's app is drawing its frames: 0 while it is paused or
 * the headset is off the wearer's head. Carried by every ping (`dr`), and
 * a ping goes at once when it changes. The link's own thread goes on
 * pinging while the app does not draw, so without this the phone cannot
 * tell. Until it is called, pings do not say. */
onlooker_status onlooker_headset_link_set_drawing(onlooker_headset_link* link, int drawing);

/* ---- the phone's side */

typedef struct onlooker_phone_link onlooker_phone_link;

/* What the phone answers a hello with (PROTOCOL.md, `info`). */
typedef struct onlooker_phone_details {
    char model[64];
    float qr_mm;            /* the code's width as drawn */
    float lever_mm[3];      /* lens to the code's centre, camera frame, millimetres */
    int has_intr;           /* 0 until the first camera frame */
    float intr[6];          /* fx, fy, cx, cy, width, height in pixels */
    int takes_sound;        /* 1: tell the headset to send its app's sound (onlooker_phone_link_next_sound) */
    int takes_depth;        /* 1: tell the headset to put its content's distances in the frames */
    int no_hands;           /* 1: ask the headset for pictures without the hands it draws for the wearer */
    char world[ONLOOKER_ID_LENGTH + 1]; /* the world id of the phone's map; empty: none sent */
    int takes_wearer;       /* 1: tell the headset to say where its wearer is (onlooker_phone_link_next_wearer) */
} onlooker_phone_details;

typedef struct onlooker_phone_link_state {
    int headset_known;      /* a headset has said hello; poses go to it */
    char headset[64];       /* its address */
    int video_open;
    int pairing_known;      /* the headset's pings say where its pairing stands */
    int pairing;            /* onlooker_pairing, from its latest ping */
    int pairings;           /* locks since its link started, from its latest ping */
    char pairing_world[ONLOOKER_ID_LENGTH + 1]; /* the world its alignment was made in (`pw`); empty: it has none */
    int drawing;            /* its app is drawing: 1, 0, or -1 if its pings do not say */
    uint64_t hellos, pings, poses_sent, bad_messages;
    uint64_t video_connections, video_packets, video_bytes;
    uint64_t video_dropped;     /* packets not taken in time, and the frames after them until a key frame */
    uint64_t bad_packets;       /* connections closed for a bad header */
    uint64_t sound_packets;     /* sound packets read */
    uint64_t sound_dropped;     /* of those, not taken in time: the oldest go */
    uint64_t sockets_reopened;  /* a listening socket died (the system took it) and was made again */
    int has_key;            /* onlooker_phone_link_set_key was called; nothing is taken before */
    int lost;               /* a headset was heard, and no ping for the lost time since (or it said bye) */
    int headset_sessions;   /* the headset's runs heard so far: 2 or more means its app started again */
    uint64_t unopened;      /* datagrams that did not open with the key */
    uint64_t old_version;   /* datagrams of an older protocol version: the headset's app is too old */
    int old_headset;        /* such a headset is calling: one of those datagrams came within the lost time */
    uint64_t video_refused; /* video connections from an address that has not said hello */
    uint64_t wearer_packets;    /* wearer packets read */
    uint64_t wearer_dropped;    /* of those, not taken in time: the oldest go */
} onlooker_phone_link_state;

/* ---- what the phone shows (PROTOCOL.md, "What the phone shows") */

typedef enum onlooker_phone_stage {
    ONLOOKER_PHONE_CODE = 0,            /* no headset has lined up with the phone's world: the code */
    ONLOOKER_PHONE_FINDING_ROOM = 1,    /* the tracker is looking for its place in a map it had */
    ONLOOKER_PHONE_HEADSET_AWAY = 2,    /* no pictures, and no headset heard, or gone quiet, or not drawing */
    ONLOOKER_PHONE_NOT_LINED_UP = 3,    /* the headset is there and says it has no alignment for the phone's world */
    ONLOOKER_PHONE_CONNECTING = 4,      /* all is in place and no picture has come yet */
    ONLOOKER_PHONE_RECEIVING = 5        /* the headset's pictures are arriving */
} onlooker_phone_stage;

/* The facts the stage is worked out from. None of them is a time. */
typedef struct onlooker_phone_facts {
    int paired;         /* the phone's own record: a headset has lined up with the world the phone is in */
    int finding_room;   /* the phone's tracker is looking for its place in a map it had */
    int pictures;       /* the headset's pictures are arriving */
} onlooker_phone_facts;

/* 1 if the link's state says a headset is there (heard, and not lost) and
 * its alignment was made in `world`, else 0. The phone sets its record
 * (onlooker_phone_facts.paired) when this is first 1 for its world. */
int onlooker_phone_lined_up(const onlooker_phone_link_state* link, const char* world);

/* The stage for `facts`, the link's state and the phone's world id: the
 * first row that fits in PROTOCOL.md's table. A pure function. Null
 * arguments give ONLOOKER_PHONE_CODE. */
onlooker_phone_stage onlooker_phone_stage_of(const onlooker_phone_facts* facts,
                                             const onlooker_phone_link_state* link, const char* world);

/* Listens on both ports (0: the protocol's). `now` is the phone's clock: the
 * one its camera frames are stamped with, which pongs and info carry.
 * `cipher`: what encrypts the link, copied; null for the core's own.
 * ONLOOKER_ERROR_NETWORK if a port is taken, ONLOOKER_ERROR_UNSUPPORTED if
 * `cipher` is null and this build has none, or one of its functions is
 * missing. */
onlooker_status onlooker_phone_link_create(int control_port, int video_port, double now,
                                           const onlooker_cipher* cipher, onlooker_phone_link** out, char* message,
                                           size_t capacity);
void onlooker_phone_link_destroy(onlooker_phone_link* link);

/* Copied. Hellos are answered only once these are set; set them again when
 * the lens is known. */
onlooker_status onlooker_phone_link_set_details(onlooker_phone_link* link, const onlooker_phone_details* details);

/* The key the QR shows (`k`). Nothing is taken until it is set. Setting
 * another one forgets the headset: it must scan the new code.
 * ONLOOKER_ERROR_INTERNAL, and nothing changed, if the cipher made no keys
 * from it. */
onlooker_status onlooker_phone_link_set_key(onlooker_phone_link* link, const char* key);

/* Sends `bye` three times at once to the headset that said hello last.
 * `forget`: the headset should drop the pairing too. ONLOOKER_NO_RESULT if
 * no headset has said hello. */
onlooker_status onlooker_phone_link_send_bye(onlooker_phone_link* link, int forget);

/* Makes the link's two listening sockets again on their ports, on its own
 * thread, within a moment. For a system that takes an app's sockets while
 * it is not in front, as iOS does: call it when the app is in front again.
 * A socket that says it is dead is made again without being asked; a
 * listener that was taken says nothing and only stops taking connections.
 * A video connection that is open stays. Each socket made again counts in
 * the state's sockets_reopened. */
onlooker_status onlooker_phone_link_reopen(onlooker_phone_link* link);

/* One camera frame's pose, sent at once to the headset that said hello last.
 * Phone space, as PROTOCOL.md `pose`. ONLOOKER_NO_RESULT if no headset has
 * said hello yet. */
onlooker_status onlooker_phone_link_send_pose(onlooker_phone_link* link, double pt, const float position[3],
                                              const float rotation[4], int state, int epoch, int key);

/* The oldest event not yet taken, or ONLOOKER_NO_RESULT. Sets the link's
 * clock to `now`. */
onlooker_status onlooker_phone_link_next_event(onlooker_phone_link* link, double now, onlooker_link_event* out);

/* The oldest video packet not yet taken: its header, and its payload, which
 * stays valid until the next call of this function. Take packets from one
 * thread only, and hand every one to the decoder, in order.
 * ONLOOKER_NO_RESULT if none. */
onlooker_status onlooker_phone_link_next_video(onlooker_phone_link* link, onlooker_video_header* header,
                                               const uint8_t** payload);

/* The oldest sound packet not yet taken: its header and its samples (16
 * bits each, little-endian, the channels taking turns), which stay valid
 * until the next call of this function. From one thread only; it need not
 * be the one that takes the video. ONLOOKER_NO_RESULT if none. */
onlooker_status onlooker_phone_link_next_sound(onlooker_phone_link* link, onlooker_sound_header* header,
                                               const uint8_t** payload);

/* The oldest wearer packet not yet taken. From any one thread.
 * ONLOOKER_NO_RESULT if none. A wearer packet is on the connection before
 * the picture it goes with, so once onlooker_phone_link_next_video has
 * given a picture's packet, that picture's wearer packet, if one was sent,
 * can be taken here. */
onlooker_status onlooker_phone_link_next_wearer(onlooker_phone_link* link, onlooker_wearer* out);

onlooker_status onlooker_phone_link_get_state(onlooker_phone_link* link, onlooker_phone_link_state* out);

/* --------------------------------------------------------- head motion */

/* How fast the headset has been moving lately. Feed it once a frame and pass
 * its speeds with each QR reading. */
typedef struct onlooker_head_motion onlooker_head_motion;

onlooker_status onlooker_head_motion_create(onlooker_head_motion** out);
void onlooker_head_motion_destroy(onlooker_head_motion* motion);
/* Headset clock, the head's pose in headset space. Gives the fastest turn
 * (degrees a second) and travel (metres a second) over the last half second.
 * Either output may be null. */
onlooker_status onlooker_head_motion_update(onlooker_head_motion* motion, double time,
                                            const float position[3], const float rotation[4],
                                            float* turn_speed, float* travel_speed);

/* ------------------------------------------------- pairing and alignment */

/* Runs on the headset. Matches QR readings to the phone's poses, finds the
 * alignment, decides when pairing is over, scores later sightings and starts
 * pairing again when the QR is shown on purpose. docs/DESIGN.md, "Alignment". */
typedef struct onlooker_aligner onlooker_aligner;

/* What depends on the headset's QR tracker: how exact its readings are, how
 * late they arrive, how much head movement spoils them. Measured once for
 * each kind of headset; the rules of the fit are the same for all. */
typedef struct onlooker_tracker_profile {
    double max_width_error;     /* a reading's width may differ from the stated size by this fraction */
    double max_head_turn;       /* degrees a second: readings taken with the head faster are dropped */
    double max_head_travel;     /* metres a second */
    /* How late a reading without a capture time may be: the fit tries
     * delay_first, delay_first + delay_step, ... (delay_count values, at most
     * ONLOOKER_MAX_DELAYS) and starts at index delay_start. */
    double delay_first;         /* seconds */
    double delay_step;          /* seconds */
    int delay_count;
    int delay_start;
    /* The heading from the code's rotation. */
    double max_tilt;            /* degrees a code may lean against gravity */
    double max_scatter;         /* degrees the readings must agree within */
    double orientation_doubt;   /* degrees the result is taken as unsure by */
} onlooker_tracker_profile;

#define ONLOOKER_MAX_DELAYS 16

/* Meta Quest 3, a 50 mm code on a phone screen. The only profile measured
 * so far. */
onlooker_status onlooker_tracker_profile_quest3(onlooker_tracker_profile* out);

/* `profile` is copied. ONLOOKER_ERROR_ARGUMENT if a value in it is out of
 * range. */
onlooker_status onlooker_aligner_create(const onlooker_tracker_profile* profile, onlooker_aligner** out);
void onlooker_aligner_destroy(onlooker_aligner* aligner);

/* From the pairing QR: the code's printed width. */
onlooker_status onlooker_aligner_set_qr_size(onlooker_aligner* aligner, float size_mm);

/* The code's rotation in the phone camera's frame, in the axes of
 * onlooker_qr_reading. The phone's to state, as it states `lever`. The
 * protocol does not carry it; without this call the aligner takes a code
 * drawn upright on a screen held upright, (0, 0, 0.7071, 0.7071). */
onlooker_status onlooker_aligner_set_qr_in_camera(onlooker_aligner* aligner, const float rotation[4]);

/* Feeds a decoded message from the phone: pose, pong (with the headset time
 * it arrived) and info (its lever, once it has both lever and intr). Other
 * types are ignored. */
onlooker_status onlooker_aligner_add_message(onlooker_aligner* aligner, const onlooker_message* message,
                                             double arrival);

typedef enum onlooker_qr_outcome {
    ONLOOKER_QR_QUEUED = 0,       /* will be matched */
    ONLOOKER_QR_WRONG_SIZE = 1,   /* width too far from the stated size: at the wrong distance */
    ONLOOKER_QR_HEAD_MOVING = 2,  /* the head turned or moved too fast */
    ONLOOKER_QR_NO_LEVER = 3      /* the phone has not sent its info yet */
} onlooker_qr_outcome;

/* One sighting of the pairing QR by the headset's tracker, whichever tracker
 * that is. The wrapper converts to the core's convention and to these axes
 * for a code: x to the code's right, y to its top, z out of its face towards
 * the reader. */
typedef struct onlooker_qr_reading {
    double time;              /* headset clock, when the reading reached the app */
    float centre[3];          /* centre of the code, headset space */
    float width;              /* metres, as the tracker measured it */
    float head_turn;          /* from onlooker_head_motion_update */
    float head_travel;
    int has_rotation;         /* 0: the tracker gives no rotation; the heading comes from positions alone */
    float rotation[4];        /* the code's rotation, headset space */
    int has_capture_time;     /* 0: the tracker does not say when; the fit searches for the delay */
    double capture_time;      /* headset clock, when the code was at this pose */
} onlooker_qr_reading;

/* `outcome` (optional) says what became of the reading. */
onlooker_status onlooker_aligner_add_qr(onlooker_aligner* aligner, const onlooker_qr_reading* reading,
                                        int* outcome);

/* Call once a frame with the headset's time: matches readings that have
 * waited 0.15 s, and runs the fit at each reading matched while pairing, or
 * a second after the last fit. */
onlooker_status onlooker_aligner_update(onlooker_aligner* aligner, double now);

/* The two halves of update, for a caller that sets the fit's rhythm itself,
 * such as the log replay. Use these or update, not both. */
onlooker_status onlooker_aligner_match(onlooker_aligner* aligner, double now);
onlooker_status onlooker_aligner_solve(onlooker_aligner* aligner, double now);

/* For tests without a QR or a wearer: a made-up alignment, locked at once.
 * The alignment takes a phone-space position p to headset space as
 * turn(heading) * (scale * p) + offset, a positive heading turning
 * anticlockwise seen from above. */
onlooker_status onlooker_aligner_force(onlooker_aligner* aligner, float heading_degrees, float scale,
                                       const float offset[3], double now);

typedef enum onlooker_heading_from {
    ONLOOKER_HEADING_NONE = 0,
    ONLOOKER_HEADING_POSITIONS = 1,
    ONLOOKER_HEADING_ORIENTATION = 2
} onlooker_heading_from;

typedef enum onlooker_event_kind {
    ONLOOKER_EVENT_FIT = 0,     /* a fit while pairing (or an offset-only refit) */
    ONLOOKER_EVENT_LOCK = 1,    /* pairing is over; the alignment is frozen */
    ONLOOKER_EVENT_CHECK = 2,   /* a sighting after pairing, scored */
    ONLOOKER_EVENT_REPAIR = 3   /* pairing again; the old alignment stays in use until locked */
} onlooker_event_kind;

typedef struct onlooker_event {
    int kind;                   /* onlooker_event_kind */
    double time;                /* headset clock; for a check, the reading's time */
    /* fit, lock */
    int points;                 /* readings the fit had */
    int used;                   /* of those, kept */
    float heading_degrees;      /* anticlockwise seen from above */
    float scale;
    float offset[3];            /* headset space */
    float error;                /* root mean square miss, metres */
    float span;                 /* sideways spread, metres */
    float doubt;                /* degrees */
    int from;                   /* onlooker_heading_from */
    float delay;                /* seconds readings without a capture time were taken as late */
    int epoch;
    int offset_only;
    float centre[3];            /* lock: the mean of the sightings */
    /* check */
    float check_error;          /* metres from where the alignment puts the screen */
    float distance;             /* metres from the pairing centre */
    int arrival;                /* 1 for the first reading after a while without the QR */
    float seen[3];
    float predicted[3];
} onlooker_event;

/* The oldest event not yet taken, or ONLOOKER_NO_RESULT. */
onlooker_status onlooker_aligner_next_event(onlooker_aligner* aligner, onlooker_event* out);

typedef struct onlooker_aligner_state {
    int aligned;                /* an alignment exists */
    int locked;                 /* pairing is over */
    int provisional;            /* offset refitted after a jump, heading carried over */
    int pairings;
    float heading_degrees;
    float scale;
    float offset[3];
    float error, span, doubt;
    int used;
    int from;
    float delay;
    int has_lever;
    int epoch;                  /* the phone's, -1 before the first pose */
    int jumps;                  /* epoch changes after the first */
    int clock_known;
    double clock_offset;        /* phone time minus headset time */
    double round_trip;
    /* pairing progress, as of the last fit */
    int points;
    float points_seconds;
    float recent_speed;
    double last_head_reject, last_speed_reject, last_qr;   /* headset clock */
    /* checks after pairing */
    int check_count;
    float last_check_error, arrival_error, check_distance;
    float pairing_centre[3];
} onlooker_aligner_state;

onlooker_status onlooker_aligner_get_state(const onlooker_aligner* aligner, onlooker_aligner_state* out);

/* ---- keeping a pairing (PROTOCOL.md, "Keeping a pairing") */

/* What the headset keeps so that it can come back after its app starts
 * again, without a scan. The alignment is in headset space, which is the
 * room anchor's frame: the wrapper keeps the anchor itself, beside this. */
typedef struct onlooker_pairing_record {
    onlooker_pair_info pair;    /* the phone's address, port, key, and the code's size */
    char world[ONLOOKER_ID_LENGTH + 1]; /* the phone's world id the alignment was made in */
    float heading_degrees;
    float scale;
    float offset[3];
    float centre[3];            /* where the pairing was, headset space */
} onlooker_pairing_record;

/* The aligner's locked alignment as a record for `pair`.
 * ONLOOKER_NO_RESULT if it is not locked, or the phone has sent no world
 * id: such an alignment cannot be used again. */
onlooker_status onlooker_aligner_get_record(const onlooker_aligner* aligner, const onlooker_pair_info* pair,
                                            onlooker_pairing_record* out);

/* The phone's world id the alignment in use was made in, nul-terminated:
 * what the headset's pings carry as `pw` (onlooker_headset_link_set_pairing).
 * Empty while there is no alignment, and after the phone has named another
 * world. Unlike the record, it is also there while pairing again, when the
 * old alignment is still in use. ONLOOKER_ERROR_BUFFER if it does not fit. */
onlooker_status onlooker_aligner_get_world(const onlooker_aligner* aligner, char* out, size_t capacity);

/* A record as text to keep in a file, nul-terminated, and back.
 * ONLOOKER_ERROR_FORMAT if the text is not a record of this version. */
onlooker_status onlooker_pairing_record_write(const onlooker_pairing_record* record, char* buffer,
                                              size_t capacity, size_t* written);
onlooker_status onlooker_pairing_record_read(const char* text, size_t size, onlooker_pairing_record* out);

/* Locks the aligner at a kept alignment, for the phone's world in the
 * record. If the phone's info then names another world, the aligner drops
 * the alignment and waits for a scan. */
onlooker_status onlooker_aligner_restore(onlooker_aligner* aligner, const onlooker_pairing_record* record,
                                         double now);

/* ------------------------------------------------------------ pictures */

/* Where to put the extra camera for one picture. It looks along -z. */
typedef struct onlooker_picture {
    double key_time;        /* phone clock: the phone's key image the picture is for */
    double pose_time;       /* phone clock: when the phone was at this pose; goes into the packet's header */
    float position[3];      /* headset space */
    float rotation[4];
} onlooker_picture;

/* Call once for each frame the headset is about to draw. Says whether that
 * frame should be drawn from the phone as well, and from where.
 *
 * `content_time` is the moment the frame's content stands for, in the
 * phone's clock: the headset's display time for the frame plus the link's
 * clock offset. Tracked things (hands, controllers, the head) are drawn
 * where the headset expects them at that moment, so that is the camera
 * image the picture belongs over. `frame_period` is the time from one of the
 * headset's frames to the next (1 / its refresh rate).
 *
 * The phone keeps a camera image every so often and marks those poses as
 * key. One picture is drawn for each key image, in the headset frame whose
 * moment is nearest to it: the first that comes within half a frame period.
 * `after` is the `key_time` of the picture drawn last (0 for none),
 * `least_gap` the least time between two pictures (1 / the most pictures a
 * second; 0 for no limit).
 *
 * The pose is the phone's newest, not carried forward: the phone knows
 * where it really was at the key image and turns the picture by the
 * difference (onlooker_picture_correction).
 *
 * ONLOOKER_NO_RESULT when this frame is not one to draw: no alignment yet,
 * fewer than two key poses, the phone not tracking or silent for half a
 * second, a later frame nearer the key image, or its picture drawn already. */
onlooker_status onlooker_aligner_picture(const onlooker_aligner* aligner, double content_time, double frame_period,
                                         double after, double least_gap, onlooker_picture* out);

/* Runs on the phone. A picture was drawn from the pose the phone had at
 * the header's `pose_time`, and is laid over a camera image taken a little
 * later, when the phone had turned. Gives the 3 by 3 matrix, row by row,
 * that takes a pixel of the picture as drawn to where it belongs in the
 * camera image: (u', v', w') = m * (u, v, 1), the pixel being
 * (u' / w', v' / w'). Pixels count from the top left, v down, in an image of
 * the size `intr` is for (fx, fy, cx, cy, width, height); for a picture of
 * another size, scale fx, fy, cx and cy by the same factor first.
 *
 * `drawn` and `image` are the phone camera's rotations at the two moments,
 * in phone space. Only the turn is undone; the few millimetres the lens
 * moved in between are not (DESIGN.md, "How one frame travels", has what
 * that leaves). ONLOOKER_ERROR_ARGUMENT if the lens or a rotation is not
 * usable, or the turn is a quarter turn or more. */
onlooker_status onlooker_picture_correction(const float intr[6], const float drawn[4], const float image[4],
                                            float out[9]);

#ifdef __cplusplus
}
#endif

#endif /* ONLOOKER_H */
