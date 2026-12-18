// Between Unity and the core. The core works in one convention, OpenXR's:
// right-handed, y up (docs/DESIGN.md, "Conventions"). Unity is left-handed,
// y up. Flipping z takes one to the other, both ways:
//
//   position  (x, y, z)     ->  (x, y, -z)
//   rotation  (x, y, z, w)  ->  (-x, -y, z, w)
//
// "Headset space" for the core is the room anchor's frame: everything the
// core is given or gives back is relative to it, so recentring the headset
// does not move the alignment.

using UnityEngine;

namespace Onlooker
{
    internal static unsafe class Space
    {
        public static Vector3 Flip(Vector3 p) => new Vector3(p.x, p.y, -p.z);
        public static Quaternion Flip(Quaternion q) => new Quaternion(-q.x, -q.y, q.z, q.w);

        // MR Utility Kit gives a code x to the left as its reader sees it, y to
        // its top, z out of its face. The core wants x to the code's right: half
        // a turn about the code's top. Proven by the replay of the recorded
        // sessions, which makes exactly these steps (DESIGN.md, "The Quest
        // adapter").
        static readonly Quaternion MrukToCore = new Quaternion(0f, 1f, 0f, 0f);

        public static void ToCore(Transform room, Vector3 world, float* out3)
        {
            var p = Flip(room.InverseTransformPoint(world));
            out3[0] = p.x; out3[1] = p.y; out3[2] = p.z;
        }

        public static void ToCore(Transform room, Quaternion world, float* out4)
        {
            var q = Flip(Quaternion.Inverse(room.rotation) * world);
            out4[0] = q.x; out4[1] = q.y; out4[2] = q.z; out4[3] = q.w;
        }

        // A QR code's rotation from MR Utility Kit, in the core's convention and
        // the core's axes for a code.
        public static void QrToCore(Transform room, Quaternion world, float* out4)
        {
            var q = Flip(Quaternion.Inverse(room.rotation) * world) * MrukToCore;
            out4[0] = q.x; out4[1] = q.y; out4[2] = q.z; out4[3] = q.w;
        }

        // A pose from the core, in Unity's world. A camera the core places
        // looking along -z looks along +z here, as Unity's cameras do.
        public static Vector3 PositionFromCore(Transform room, float* p3) =>
            room.TransformPoint(Flip(new Vector3(p3[0], p3[1], p3[2])));

        public static Quaternion RotationFromCore(Transform room, float* q4) =>
            room.rotation * Flip(new Quaternion(q4[0], q4[1], q4[2], q4[3]));
    }
}
