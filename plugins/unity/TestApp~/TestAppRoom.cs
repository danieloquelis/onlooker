// The mixed reality test scene's own logic, as an app developer would write
// it: nothing here knows Onlooker exists. Used by the scene TestAppMixed.cs
// makes. It puts the panels in front of the wearer, then, once MRUK has the
// room, lays invisible colliders on its surfaces and drops the things in a
// group on the table nearest the wearer (the floor in front when the scan
// has no table). Without a room (no scan, or spatial data refused) a table
// of its own stands in front of the wearer.

using System.Collections;
using System.Collections.Generic;
using System.Linq;
using Meta.XR.MRUtilityKit;
using UnityEngine;

public class TestAppRoom : MonoBehaviour
{
    public EffectMesh surfaces;
    public GameObject[] things;
    public int[] counts;
    public Transform panels;
    public GameObject fallbackTable;
    public AudioClip appear;

    /// MRUK asks for spatial data and loads the room at start; past this
    /// many seconds without a room, the scene uses its own table. Chosen, not
    /// measured: long enough for the permission dialog to be answered.
    const float RoomWait = 20f;
    /// Things start this far (m) above the surface and fall onto it. Chosen.
    const float DropHeight = 0.12f;
    /// Distance (m) between neighbours in the group. Chosen: room for a hand.
    const float Spacing = 0.13f;
    /// Panels: this far (m) in front of the eyes, this far (m) below them.
    const float PanelDistance = 0.8f, PanelDrop = 0.05f;

    Transform head;
    MRUKRoom room;
    bool fallback;
    readonly List<GameObject> dropped = new List<GameObject>();
    AudioSource source;

    struct Surface { public Vector3 center, right, forward; public Vector2 half; }

    IEnumerator Start()
    {
        source = gameObject.AddComponent<AudioSource>();
        source.playOnAwake = false;
        source.spatialBlend = 1f;
        source.minDistance = 0.5f;

        var rig = FindFirstObjectByType<OVRCameraRig>();
        head = rig != null ? rig.centerEyeAnchor : null;
        // The head's first frames read zero until tracking starts.
        for (int i = 0; i < 600 && (head == null || head.position == Vector3.zero); i++) yield return null;
        PlaceInFront(panels, PanelDistance, -PanelDrop);

        MRUK.Instance.RegisterSceneLoadedCallback(OnRoomLoaded);
        yield return new WaitForSeconds(RoomWait);
        if (room == null && !fallback)
        {
            Debug.Log("TESTAPP room none: using the scene's own table");
            fallback = true;
            PlaceInFront(fallbackTable.transform, 0.7f, 0f, onFloor: true);
            fallbackTable.SetActive(true);
            Physics.SyncTransforms();
            Drop();
        }
    }

    void OnRoomLoaded()
    {
        room = MRUK.Instance.GetCurrentRoom();
        if (room == null) return;
        surfaces.CreateMesh(room);
        Physics.SyncTransforms();
        int tables = room.Anchors.Count(a => a.HasAnyLabel(MRUKAnchor.SceneLabels.TABLE));
        Debug.Log($"TESTAPP room anchors={room.Anchors.Count} tables={tables}");
        Drop();
    }

    /// The dialog's primary button: a toggle in Meta's UI set, so every
    /// press changes its value, either way.
    public void Pressed(bool _) => Drop();

    /// Drops every thing again, in a group on the surface.
    public void Drop()
    {
        if (room == null && !fallback) return;
        foreach (var o in dropped) if (o != null) Destroy(o);
        dropped.Clear();

        var s = fallback ? FallbackTop() : NearestTable() ?? FloorInFront();
        var spots = Spots(s, counts.Sum());
        int n = 0;
        for (int k = 0; k < things.Length; k++)
            for (int i = 0; i < counts[k]; i++, n++)
            {
                var p = spots[n] + Vector3.up * (DropHeight + 0.03f * (n % 3));
                var o = Instantiate(things[k], p, Quaternion.Euler(0f, Random.Range(0f, 360f), 0f));
                foreach (var body in o.GetComponentsInChildren<Rigidbody>())
                {
                    body.isKinematic = false;
                    body.useGravity = true;
                }
                dropped.Add(o);
            }
        if (appear != null)
        {
            source.transform.position = s.center;
            source.PlayOneShot(appear, 0.7f);
        }
        Debug.Log($"TESTAPP dropped {n} on {(fallback ? "the scene's table" : "the room")} at {s.center}, " +
                  $"surface {s.half.x * 2f:F2} x {s.half.y * 2f:F2} m");
    }

    /// Grid points around the surface's middle, nearest first, a little
    /// jitter so the group does not look laid out by a machine.
    static List<Vector3> Spots(Surface s, int count)
    {
        int side = Mathf.CeilToInt(Mathf.Sqrt(count)) + 1;
        var spots = new List<Vector3>();
        for (int x = -side; x <= side; x++)
            for (int z = -side; z <= side; z++)
            {
                spots.Add(s.center + s.right * (x * Spacing) + s.forward * (z * Spacing));
            }
        return spots
            .OrderBy(p => (p - s.center).sqrMagnitude)
            .Take(count)
            .Select(p => p + s.right * Random.Range(-0.02f, 0.02f) + s.forward * Random.Range(-0.02f, 0.02f))
            .ToList();
    }

    /// The top of the room's table nearest the wearer, from its scanned
    /// plane (MRUK keeps a plane in its anchor's local x and y).
    Surface? NearestTable()
    {
        MRUKAnchor best = null;
        float bestDistance = float.MaxValue;
        foreach (var a in room.Anchors)
        {
            if (!a.HasAnyLabel(MRUKAnchor.SceneLabels.TABLE) || !a.PlaneRect.HasValue) continue;
            var d = Vector3.ProjectOnPlane(a.transform.position - head.position, Vector3.up).sqrMagnitude;
            if (d < bestDistance) { bestDistance = d; best = a; }
        }
        if (best == null) return null;
        var r = best.PlaneRect.Value;
        return new Surface
        {
            center = best.transform.TransformPoint(r.center),
            right = best.transform.right,
            forward = best.transform.up,
            half = r.size / 2f,
        };
    }

    Surface FloorInFront()
    {
        var forward = Flat(head.forward);
        var p = head.position + forward * 0.7f;
        p.y = room.FloorAnchor != null ? room.FloorAnchor.transform.position.y : 0f;
        return new Surface { center = p, right = Vector3.Cross(Vector3.up, forward), forward = forward, half = new Vector2(0.4f, 0.4f) };
    }

    Surface FallbackTop()
    {
        var t = fallbackTable.transform;
        var b = fallbackTable.GetComponentInChildren<Collider>().bounds;
        return new Surface { center = new Vector3(b.center.x, b.max.y, b.center.z), right = t.right, forward = t.forward, half = new Vector2(0.45f, 0.27f) };
    }

    void PlaceInFront(Transform t, float distance, float drop, bool onFloor = false)
    {
        if (head == null) return;
        var forward = Flat(head.forward);
        var p = head.position + forward * distance + Vector3.up * drop;
        if (onFloor) p.y = 0f;
        t.SetPositionAndRotation(p, Quaternion.LookRotation(forward));
    }

    static Vector3 Flat(Vector3 v)
    {
        var f = Vector3.ProjectOnPlane(v, Vector3.up).normalized;
        return f == Vector3.zero ? Vector3.forward : f;
    }
}
