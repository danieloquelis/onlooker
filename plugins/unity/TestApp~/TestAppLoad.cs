// The test app's load for the bench: a wall of lit spheres 2.5 m in front of
// the wearer, which both the wearer's view and the phone's view draw. The
// same load as spike 5's bench (1,000 spheres, 40 to a row, 0.12 m apart).
// Off unless the app is started with
//   am start ... --es testapp_load 1000
// Also the display's refresh rate, 72 Hz unless started with
//   am start ... --es testapp_hz 90
// set as Meta's page says (OVRPlugin.systemDisplayFrequency; "Set Display
// Refresh Rates", checked 2026-12-12).
// And it moves the test app's content to the floor under the wearer's head
// at start, so the ring of cubes is round the start point wherever the
// headset's origin is.
// This is the app's content, not Onlooker's: the package knows nothing of it.

using UnityEngine;

public class TestAppLoad : MonoBehaviour
{
    public Material lit;
    public Transform content;
    GameObject wall;

    void Update()
    {
        if (wall != null || Camera.main == null) return;
        // The head's pose is all zeros until tracking gives the first one.
        var head = Camera.main.transform.position;
        if (head == Vector3.zero) return;
        int count = Option("testapp_load");
        enabled = false;
        Debug.Log($"TESTAPP content under the head at ({head.x:F2}, {head.z:F2}), frame {Time.frameCount}");
        if (content != null) content.position = new Vector3(head.x, 0f, head.z);
        SetRate(Option("testapp_hz"));
        if (count <= 0) return;
        const int cols = 40;
        const float step = 0.12f;
        int rows = Mathf.CeilToInt(count / (float)cols);
        wall = new GameObject("Load");
        wall.transform.SetParent(Camera.main.transform, false);
        wall.transform.localPosition = new Vector3(0f, 0f, 2.5f);
        for (int i = 0; i < count; i++)
        {
            var s = GameObject.CreatePrimitive(PrimitiveType.Sphere);
            Destroy(s.GetComponent<Collider>());
            s.transform.SetParent(wall.transform, false);
            s.transform.localPosition = new Vector3((i % cols - (cols - 1) * 0.5f) * step, (i / cols - (rows - 1) * 0.5f) * step, 0f);
            s.transform.localScale = Vector3.one * 0.1f;
            s.GetComponent<Renderer>().sharedMaterial = lit;
        }
        Debug.Log($"TESTAPP load {count} lit spheres, shader {lit.shader.name}");
    }

    static void SetRate(int hz)
    {
        if (hz <= 0) return;
        OVRManager.DisplayRefreshRateChanged += (from, to) => Debug.Log($"TESTAPP rate changed from {from} to {to}");
        OVRPlugin.systemDisplayFrequency = hz;
        Debug.Log($"TESTAPP rate asked={hz} now={OVRPlugin.systemDisplayFrequency} " +
                  $"available={string.Join(",", OVRPlugin.systemDisplayFrequenciesAvailable)}");
    }

    static int Option(string key)
    {
#if UNITY_ANDROID && !UNITY_EDITOR
        using var player = new AndroidJavaClass("com.unity3d.player.UnityPlayer");
        using var activity = player.GetStatic<AndroidJavaObject>("currentActivity");
        using var intent = activity.Call<AndroidJavaObject>("getIntent");
        string value = intent.Call<string>("getStringExtra", key);
        if (int.TryParse(value, out int n)) return n;
#endif
        return 0;
    }
}
