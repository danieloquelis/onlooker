// The core's C API (core/include/onlooker/onlooker.h), the part the headset
// uses. Layouts mirror the header field for field; keep them in step.
//
// Everything here is in the core's convention (right-handed, y up, OpenXR's).
// Space.cs converts to and from Unity's.

using System;
using System.Runtime.InteropServices;

namespace Onlooker
{
    internal enum Status
    {
        Ok = 0,
        NoResult = 1,
        ErrorArgument = -1,
        ErrorFormat = -2,
        ErrorBuffer = -3,
        ErrorInternal = -4,
        ErrorUnsupported = -5,
        ErrorNetwork = -6,
    }

    internal enum MessageType { Hello = 1, Ping = 2, Info = 3, Pong = 4, Pose = 5, Bye = 6 }

    internal enum EventKind { Fit = 0, Lock = 1, Check = 2, Repair = 3 }

    internal enum QrOutcome { Queued = 0, WrongSize = 1, HeadMoving = 2, NoLever = 3 }

    internal enum Codec { H264 = 0, Hevc = 1 }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct PairInfo
    {
        public fixed byte host[64];
        public int port;
        public fixed byte key[32];
        public float size_mm;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct Message
    {
        public int type;
        public int reset;
        public int id;
        public double ts;
        public double pt;
        public fixed float position[3];
        public fixed float rotation[4];
        public int state;
        public int epoch;
        public int key;
        public fixed byte model[64];
        public float qr_mm;
        public int has_lever;
        public fixed float lever[3];
        public int has_intr;
        public fixed float intr[6];
        public int sound;
        public int has_pairing;
        public int pairing;
        public int pairings;
        public int depth;
        public int no_hands;
        public int version;
        public fixed byte world[17];   // ONLOOKER_ID_LENGTH + 1
        public int forget;
        public int has_drawing;
        public int drawing;
        public int session;
        public int wearer;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct HeadsetLinkState
    {
        public int has_details;
        public int video_open;
        public int clock_known;
        public double clock_offset;
        public double round_trip;
        public ulong hellos, pings, pongs, infos, poses;
        public ulong messages_dropped;
        public ulong bad_messages;
        public ulong video_connections, video_sent, video_bytes;
        public ulong video_dropped;
        public int takes_sound;
        public ulong sound_sent, sound_dropped;
        public int takes_depth;
        public int no_hands;
        public int lost;
        public int phone_sessions;
        public fixed byte world[17];
        public int bye;
        public int bye_forget;
        public ulong unopened;
        public ulong old_version;
        public int takes_wearer;
        public ulong wearer_sent, wearer_dropped;
    }

    // onlooker_wearer: where the wearer's head is for one picture, in the
    // frame of the phone's camera (the core's axes), metres.
    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct Wearer
    {
        public double timestamp;
        public fixed float head[3];
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct PairingRecord
    {
        public PairInfo pair;
        public fixed byte world[17];
        public float heading_degrees;
        public float scale;
        public fixed float offset[3];
        public fixed float centre[3];
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct EncoderSettings
    {
        public int codec;
        public int width;
        public int height;
        public int fps;
        public int bitrate;
        public int distances;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct EncoderInfo
    {
        public fixed byte name[128];
        public int full_settings;
        public int color_format;
        public int luma_stride;
        public int luma_rows;
        public ulong submitted;
        public ulong dropped;
        public ulong encoded;
        public ulong key_frames;
        public ulong bytes;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct TrackerProfile
    {
        public double max_width_error;
        public double max_head_turn;
        public double max_head_travel;
        public double delay_first;
        public double delay_step;
        public int delay_count;
        public int delay_start;
        public double max_tilt;
        public double max_scatter;
        public double orientation_doubt;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct QrReading
    {
        public double time;
        public fixed float centre[3];
        public float width;
        public float head_turn;
        public float head_travel;
        public int has_rotation;
        public fixed float rotation[4];
        public int has_capture_time;
        public double capture_time;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct AlignerEvent
    {
        public int kind;
        public double time;
        public int points;
        public int used;
        public float heading_degrees;
        public float scale;
        public fixed float offset[3];
        public float error;
        public float span;
        public float doubt;
        public int from;
        public float delay;
        public int epoch;
        public int offset_only;
        public fixed float centre[3];
        public float check_error;
        public float distance;
        public int arrival;
        public fixed float seen[3];
        public fixed float predicted[3];
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct AlignerState
    {
        public int aligned;
        public int locked;
        public int provisional;
        public int pairings;
        public float heading_degrees;
        public float scale;
        public fixed float offset[3];
        public float error, span, doubt;
        public int used;
        public int from;
        public float delay;
        public int has_lever;
        public int epoch;
        public int jumps;
        public int clock_known;
        public double clock_offset;
        public double round_trip;
        public int points;
        public float points_seconds;
        public float recent_speed;
        public double last_head_reject, last_speed_reject, last_qr;
        public int check_count;
        public float last_check_error, arrival_error, check_distance;
        public fixed float pairing_centre[3];
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct Picture
    {
        public double key_time;
        public double pose_time;
        public fixed float position[3];
        public fixed float rotation[4];
    }

    internal static unsafe class Native
    {
        const string Lib = "onlooker";
        /// ONLOOKER_ID_LENGTH: a world id as text, without the nul.
        public const int IdLength = 16;

        [DllImport(Lib)] public static extern IntPtr onlooker_version();

        [DllImport(Lib)] public static extern Status onlooker_pair_url_parse(byte* url, PairInfo* info);

        // Messages, encoded again for the take log.
        [DllImport(Lib)] public static extern Status onlooker_encode_pose(double pt, float* position, float* rotation, int state, int epoch, int key, byte* buffer, UIntPtr capacity, UIntPtr* written);
        [DllImport(Lib)] public static extern Status onlooker_encode_pong(int id, double ts, double pt, byte* buffer, UIntPtr capacity, UIntPtr* written);
        [DllImport(Lib)] public static extern Status onlooker_encode_info(byte* model, float qrMm, float* leverMm, float* intr, int sound, int depth, int noHands, int wearer, byte* world, double pt, byte* buffer, UIntPtr capacity, UIntPtr* written);

        [DllImport(Lib)] public static extern UIntPtr onlooker_packed_frame_size(int width, int height);
        // Depth: a distance as the level that carries it.
        [DllImport(Lib)] public static extern float onlooker_depth_range();
        [DllImport(Lib)] public static extern float onlooker_depth_level(float metres);

        // The headset's link. `cipher`: an onlooker_cipher, or zero for the
        // core's own, which is what the package uses.
        [DllImport(Lib)] public static extern Status onlooker_headset_link_create(PairInfo* pair, int videoPort, double now, IntPtr cipher, IntPtr* link, byte* message, UIntPtr capacity);
        [DllImport(Lib)] public static extern void onlooker_headset_link_destroy(IntPtr link);
        [DllImport(Lib)] public static extern Status onlooker_headset_link_next_message(IntPtr link, double now, Message* message, double* arrival);
        [DllImport(Lib)] public static extern Status onlooker_headset_link_send_video(IntPtr link, byte* packet, UIntPtr size);
        [DllImport(Lib)] public static extern Status onlooker_headset_link_send_sound(IntPtr link, double now, double sampleTime, int rate, int channels, float* samples, UIntPtr frames);
        [DllImport(Lib)] public static extern Status onlooker_headset_link_set_sound_delay(IntPtr link, double seconds);
        [DllImport(Lib)] public static extern Status onlooker_headset_link_send_wearer(IntPtr link, Wearer* wearer);
        [DllImport(Lib)] public static extern Status onlooker_headset_link_get_state(IntPtr link, HeadsetLinkState* state);
        // `world`: nul-terminated, IdLength characters at most; null for none.
        [DllImport(Lib)] public static extern Status onlooker_headset_link_set_pairing(IntPtr link, int pairing, int pairings, byte* world);
        [DllImport(Lib)] public static extern Status onlooker_headset_link_set_drawing(IntPtr link, int drawing);
        [DllImport(Lib)] public static extern Status onlooker_headset_link_create_resumed(PairInfo* pair, int videoPort, double now, IntPtr cipher, IntPtr* link, byte* message, UIntPtr capacity);
        [DllImport(Lib)] public static extern Status onlooker_headset_link_send_bye(IntPtr link, int forget);

        // The encoder.
        [DllImport(Lib)] public static extern Status onlooker_encoder_create(EncoderSettings* settings, IntPtr* encoder, byte* message, UIntPtr capacity);
        [DllImport(Lib)] public static extern void onlooker_encoder_destroy(IntPtr encoder);
        [DllImport(Lib)] public static extern Status onlooker_encoder_submit(IntPtr encoder, byte* frame, UIntPtr size, double timestamp, double poseTime);
        [DllImport(Lib)] public static extern Status onlooker_encoder_next_packet(IntPtr encoder, double wait, byte** packet, UIntPtr* size);
        [DllImport(Lib)] public static extern Status onlooker_encoder_get_info(IntPtr encoder, EncoderInfo* info);

        // Head motion.
        [DllImport(Lib)] public static extern Status onlooker_head_motion_create(IntPtr* motion);
        [DllImport(Lib)] public static extern void onlooker_head_motion_destroy(IntPtr motion);
        [DllImport(Lib)] public static extern Status onlooker_head_motion_update(IntPtr motion, double time, float* position, float* rotation, float* turnSpeed, float* travelSpeed);

        // The aligner.
        [DllImport(Lib)] public static extern Status onlooker_tracker_profile_quest3(TrackerProfile* profile);
        [DllImport(Lib)] public static extern Status onlooker_aligner_create(TrackerProfile* profile, IntPtr* aligner);
        [DllImport(Lib)] public static extern void onlooker_aligner_destroy(IntPtr aligner);
        [DllImport(Lib)] public static extern Status onlooker_aligner_set_qr_size(IntPtr aligner, float sizeMm);
        [DllImport(Lib)] public static extern Status onlooker_aligner_add_message(IntPtr aligner, Message* message, double arrival);
        [DllImport(Lib)] public static extern Status onlooker_aligner_add_qr(IntPtr aligner, QrReading* reading, int* outcome);
        [DllImport(Lib)] public static extern Status onlooker_aligner_update(IntPtr aligner, double now);
        [DllImport(Lib)] public static extern Status onlooker_aligner_force(IntPtr aligner, float headingDegrees, float scale, float* offset, double now);
        [DllImport(Lib)] public static extern Status onlooker_aligner_next_event(IntPtr aligner, AlignerEvent* ev);
        [DllImport(Lib)] public static extern Status onlooker_aligner_get_state(IntPtr aligner, AlignerState* state);
        [DllImport(Lib)] public static extern Status onlooker_aligner_get_record(IntPtr aligner, PairInfo* pair, PairingRecord* record);
        [DllImport(Lib)] public static extern Status onlooker_aligner_get_world(IntPtr aligner, byte* world, UIntPtr capacity);
        [DllImport(Lib)] public static extern Status onlooker_aligner_restore(IntPtr aligner, PairingRecord* record, double now);
        [DllImport(Lib)] public static extern Status onlooker_pairing_record_write(PairingRecord* record, byte* buffer, UIntPtr capacity, UIntPtr* written);
        [DllImport(Lib)] public static extern Status onlooker_pairing_record_read(byte* text, UIntPtr size, PairingRecord* record);
        [DllImport(Lib)] public static extern Status onlooker_aligner_picture(IntPtr aligner, double contentTime, double framePeriod, double after, double leastGap, Picture* picture);

        public static string Text(byte* bytes, int capacity)
        {
            int n = 0;
            while (n < capacity && bytes[n] != 0) n++;
            return System.Text.Encoding.UTF8.GetString(bytes, n);
        }
    }
}
