// Moving the test app's content with the controllers. Starts itself; nothing
// in the scene refers to it.
// - Squeeze a controller's grip or trigger within GrabReach of a cube or the
//   ball: it follows the controller until the squeeze ends.
// - Press A or X: all the content moves so that its middle is under the
//   head, turned the way the head looks, and as high as suits a head at
//   that height: the ball at the head's height, the cubes 0.6 m lower.
// Each grab, release and move is logged as a TESTAPP line.

using UnityEngine;

public class TestAppGrab : MonoBehaviour
{
    // How near a controller must be to a thing's middle to take it, metres.
    // Chosen: the cubes are 0.15 m across.
    const float GrabReach = 0.2f;
    // The content is laid out for a head this far above its floor, metres:
    // the ball's height in the scene.
    const float HeadHeight = 1.6f;
    // How far a grip or trigger must be squeezed to count, 0 to 1. Chosen.
    const float Squeeze = 0.5f;

    static readonly OVRInput.Controller[] Controllers = { OVRInput.Controller.LTouch, OVRInput.Controller.RTouch };
    readonly Transform[] held = new Transform[2];
    readonly Vector3[] heldAt = new Vector3[2];
    readonly Quaternion[] heldTurn = new Quaternion[2];
    Transform content, space;

    [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.AfterSceneLoad)]
    static void Begin()
    {
        var go = new GameObject("Test App Grab");
        DontDestroyOnLoad(go);
        go.AddComponent<TestAppGrab>();
    }

    void Update()
    {
        if (content == null) content = GameObject.Find("Content")?.transform;
        if (space == null) space = FindFirstObjectByType<OVRCameraRig>()?.trackingSpace;
        if (content == null || space == null || Camera.main == null) return;

        if (OVRInput.GetDown(OVRInput.Button.One, OVRInput.Controller.RTouch) ||
            OVRInput.GetDown(OVRInput.Button.One, OVRInput.Controller.LTouch))
        {
            var head = Camera.main.transform;
            var ahead = Vector3.ProjectOnPlane(head.forward, Vector3.up);
            // By the head's height, not the floor's: the headset's floor can be wrong.
            content.SetPositionAndRotation(new Vector3(head.position.x, head.position.y - HeadHeight, head.position.z),
                ahead.sqrMagnitude > 1e-4f ? Quaternion.LookRotation(ahead, Vector3.up) : content.rotation);
            Debug.Log($"TESTAPP content moved under the head at ({head.position.x:F2}, {head.position.z:F2}), head {head.position.y:F2} m up");
        }

        for (int i = 0; i < Controllers.Length; i++)
        {
            var c = Controllers[i];
            if (!OVRInput.IsControllerConnected(c)) { held[i] = null; continue; }
            var at = space.TransformPoint(OVRInput.GetLocalControllerPosition(c));
            var turn = space.rotation * OVRInput.GetLocalControllerRotation(c);
            bool squeezed = OVRInput.Get(OVRInput.Axis1D.PrimaryHandTrigger, c) > Squeeze ||
                            OVRInput.Get(OVRInput.Axis1D.PrimaryIndexTrigger, c) > Squeeze;
            if (!squeezed)
            {
                if (held[i] != null) Debug.Log($"TESTAPP let go of {held[i].name}");
                held[i] = null;
                continue;
            }
            if (held[i] == null)
            {
                Transform nearest = null;
                float best = GrabReach;
                foreach (Transform thing in content)
                {
                    if (thing == held[1 - i]) continue;
                    float d = Vector3.Distance(thing.position, at);
                    if (d < best) { best = d; nearest = thing; }
                }
                if (nearest == null) continue;
                held[i] = nearest;
                // Where the thing is, as the controller sees it: kept while held.
                heldAt[i] = Quaternion.Inverse(turn) * (nearest.position - at);
                heldTurn[i] = Quaternion.Inverse(turn) * nearest.rotation;
                Debug.Log($"TESTAPP took {nearest.name}");
            }
            held[i].SetPositionAndRotation(at + turn * heldAt[i], turn * heldTurn[i]);
        }
    }
}
