// Where the test app's content is, written once a second beside the take
// log, as onlooker/content-<time>.jsonl. Each line gives every cube and the
// ball in the frame of the package's room anchor, in Unity's axes (the core's
// are the same with z flipped), and the head in that frame too. A take's
// video can then be checked against it: where a cube should be in the phone's
// picture, and where it is.
// Lines are written only while the room anchor exists, so only once a phone
// has paired. Starts itself; nothing in the scene refers to it.
// It finds the anchor by the name the package gives its object.

using System.Globalization;
using System.IO;
using System.Text;
using UnityEngine;

public class TestAppWhere : MonoBehaviour
{
    Transform room, content;
    StreamWriter file;
    float next;

    [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.AfterSceneLoad)]
    static void Begin()
    {
        var go = new GameObject("Test App Where");
        DontDestroyOnLoad(go);
        go.AddComponent<TestAppWhere>();
    }

    void Update()
    {
        if (Time.unscaledTime < next) return;
        next = Time.unscaledTime + 1f;
        if (content == null) content = GameObject.Find("Content")?.transform;
        if (room == null)
            foreach (var a in Resources.FindObjectsOfTypeAll<OVRSpatialAnchor>())
                if (a.name == "Onlooker Room") room = a.transform;
        if (room == null || content == null || Camera.main == null) return;
        if (file == null)
        {
            string dir = Path.Combine(Application.persistentDataPath, "onlooker");
            Directory.CreateDirectory(dir);
            string path = Path.Combine(dir, $"content-{System.DateTime.Now:yyyyMMdd-HHmmss}.jsonl");
            file = new StreamWriter(path) { AutoFlush = true };
            Debug.Log($"TESTAPP content positions: {path}");
        }
        var line = new StringBuilder("{\"t\":");
        line.Append(Time.realtimeSinceStartupAsDouble.ToString("F3", CultureInfo.InvariantCulture));
        Add(line, "head", room.InverseTransformPoint(Camera.main.transform.position));
        foreach (Transform child in content)
            if (child.name.StartsWith("Cube") || child.name == "Ball")
                Add(line, child.name, room.InverseTransformPoint(child.position));
        file.WriteLine(line.Append('}'));
    }

    static void Add(StringBuilder line, string name, Vector3 p) =>
        line.Append(string.Format(CultureInfo.InvariantCulture, ",\"{0}\":[{1:F4},{2:F4},{3:F4}]", name, p.x, p.y, p.z));

    void OnDestroy() => file?.Dispose();
}
