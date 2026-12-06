/*
 * Onlooker core: the C API.
 *
 * One C++17 library behind every Onlooker plugin and app. This header is all
 * a wrapper sees. The rules:
 *
 * - Plain C. Opaque handles. Every function returns a status; nothing throws
 *   across the boundary.
 * - No callbacks. The wrapper polls (onlooker_aligner_next_event).
 * - A handle is used from one thread at a time.
 * - Times are doubles in seconds. Positions are three floats in metres,
 *   rotations four floats (x, y, z, w). Each function says whose convention.
 *
 * The two conventions:
 * - Phone: ARKit's. Right-handed, y up, the camera looking along -z.
 * - Headset: Unity's. Left-handed, y up, the camera looking along +z.
 *   Headset positions are relative to the room anchor.
 * The control decoder converts phone values to the headset's convention, so
 * no wrapper can forget it (docs/PROTOCOL.md, "Coordinates").
 *
 * The wire format is docs/PROTOCOL.md, version 0.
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
    ONLOOKER_ERROR_INTERNAL = -4     /* out of memory, or a bug */
} onlooker_status;

/* The protocol version this library speaks. */
#define ONLOOKER_PROTOCOL_VERSION 0
/* Ports on the phone (PROTOCOL.md, "Roles"). */
#define ONLOOKER_CONTROL_PORT 47800
#define ONLOOKER_VIDEO_PORT 47801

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
    ONLOOKER_MESSAGE_POSE = 5     /* phone to headset */
} onlooker_message_type;

/* One decoded control message. Only the fields of its type are set; the rest
 * are zero. Phone positions and rotations are in the HEADSET's convention. */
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
    float lever[3];      /* info: lens to QR centre, metres (sent in mm) */
    int has_intr;        /* info */
    float intr[6];       /* info: fx, fy, cx, cy, width, height in pixels */
} onlooker_message;

/* Decodes one datagram. ONLOOKER_NO_RESULT for a well-formed message of an
 * unknown type (to be ignored), ONLOOKER_ERROR_FORMAT for anything else that
 * is not a valid message. Unknown fields are ignored. */
onlooker_status onlooker_message_decode(const char* data, size_t size, onlooker_message* out);

/* Encoders. Each writes one datagram, nul-terminated, into `buffer`.
 * `written` (optional) gets its length without the nul, or on
 * ONLOOKER_ERROR_BUFFER the size needed. */

/* Headset to phone. */
onlooker_status onlooker_encode_hello(int reset, char* buffer, size_t capacity, size_t* written);
onlooker_status onlooker_encode_ping(int id, double ts, char* buffer, size_t capacity, size_t* written);

/* Phone to headset. Values in the PHONE's convention; `lever_mm` in
 * millimetres; `intr` may be null before the first camera frame. */
onlooker_status onlooker_encode_info(const char* model, float qr_mm, const float lever_mm[3],
                                     const float intr[6], double pt, char* buffer, size_t capacity,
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
    double timestamp;        /* the pt of the key pose it was rendered from */
} onlooker_video_header;

/* The 24 bytes in front of every packet on the video channel. */
onlooker_status onlooker_video_header_write(const onlooker_video_header* header,
                                            uint8_t out[ONLOOKER_VIDEO_HEADER_SIZE]);
/* ONLOOKER_ERROR_FORMAT on a wrong magic, kind or codec, or a payload over
 * ONLOOKER_VIDEO_MAX_PAYLOAD: the reader then closes the connection. */
onlooker_status onlooker_video_header_read(const uint8_t in[ONLOOKER_VIDEO_HEADER_SIZE],
                                           onlooker_video_header* out);

/* --------------------------------------------------------- head motion */

/* How fast the headset has been moving lately. Feed it once a frame and pass
 * its speeds with each QR reading. */
typedef struct onlooker_head_motion onlooker_head_motion;

onlooker_status onlooker_head_motion_create(onlooker_head_motion** out);
void onlooker_head_motion_destroy(onlooker_head_motion* motion);
/* Headset clock, headset convention. Gives the fastest turn (degrees a
 * second) and travel (metres a second) over the last half second. Either
 * output may be null. */
onlooker_status onlooker_head_motion_update(onlooker_head_motion* motion, double time,
                                            const float position[3], const float rotation[4],
                                            float* turn_speed, float* travel_speed);

/* ------------------------------------------------- pairing and alignment */

/* Runs on the headset. Matches QR readings to the phone's poses, finds the
 * alignment, decides when pairing is over, scores later sightings and starts
 * pairing again when the QR is shown on purpose. docs/DESIGN.md, "Alignment". */
typedef struct onlooker_aligner onlooker_aligner;

onlooker_status onlooker_aligner_create(onlooker_aligner** out);
void onlooker_aligner_destroy(onlooker_aligner* aligner);

/* From the pairing QR: the code's printed width. */
onlooker_status onlooker_aligner_set_qr_size(onlooker_aligner* aligner, float size_mm);

/* Feeds a decoded message from the phone: pose, pong (with the headset time
 * it arrived) and info (its lever, once it has both lever and intr). Other
 * types are ignored. */
onlooker_status onlooker_aligner_add_message(onlooker_aligner* aligner, const onlooker_message* message,
                                             double arrival);

typedef enum onlooker_qr_outcome {
    ONLOOKER_QR_QUEUED = 0,       /* will be matched */
    ONLOOKER_QR_WRONG_SIZE = 1,   /* width off by more than 3%: at the wrong distance */
    ONLOOKER_QR_HEAD_MOVING = 2,  /* the head turned or moved too fast */
    ONLOOKER_QR_NO_LEVER = 3      /* the phone has not sent its info yet */
} onlooker_qr_outcome;

typedef struct onlooker_qr_reading {
    double time;          /* headset clock, when the reading was seen */
    float centre[3];      /* headset convention, relative to the room anchor */
    float rotation[4];    /* as MR Utility Kit gives a QR code's axes */
    float width;          /* metres */
    float head_turn;      /* from onlooker_head_motion_update */
    float head_travel;
} onlooker_qr_reading;

/* One sighting of the pairing QR. `outcome` (optional) says what became of it. */
onlooker_status onlooker_aligner_add_qr(onlooker_aligner* aligner, const onlooker_qr_reading* reading,
                                        int* outcome);

/* Call once a frame with the headset's time: matches readings that have
 * waited 0.15 s and runs the fit once a second. */
onlooker_status onlooker_aligner_update(onlooker_aligner* aligner, double now);

/* The two halves of update, for a caller that sets the fit's rhythm itself,
 * such as the log replay. Use these or update, not both. */
onlooker_status onlooker_aligner_match(onlooker_aligner* aligner, double now);
onlooker_status onlooker_aligner_solve(onlooker_aligner* aligner, double now);

/* For tests without a QR or a wearer: a made-up alignment, locked at once. */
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
    float heading_degrees;
    float scale;
    float offset[3];
    float error;                /* root mean square miss, metres */
    float span;                 /* sideways spread, metres */
    float doubt;                /* degrees */
    int from;                   /* onlooker_heading_from */
    float delay;                /* seconds the readings were taken as late */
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

/* The newest key pose later than phone time `after`, in headset coordinates:
 * where to put the extra camera. ONLOOKER_NO_RESULT if there is none or no
 * alignment yet. */
onlooker_status onlooker_aligner_key_pose(const onlooker_aligner* aligner, double after, double* time,
                                          float position[3], float rotation[4]);

#ifdef __cplusplus
}
#endif

#endif /* ONLOOKER_H */
