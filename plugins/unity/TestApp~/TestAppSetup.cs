// The test app for step 4: what an app developer would have, and nothing of
// Onlooker's. Copied into a project made by Meta's own setup tool (see
// plugins/unity/README.md, "Testing"); the package is added to that project
// by its manifest alone.
//
//   Unity -batchmode -projectPath <project> -executeMethod TestAppSetup.Build
//
// The scene is an OVRCameraRig with passthrough, as Meta's mixed reality
// samples have, a light, and a few objects to film. TestAppLoad.cs, copied
// into Assets/ beside this, is the bench's load. The package must find
// all it needs without anything here knowing it exists.

using System.IO;
using UnityEditor;
using UnityEditor.Build;
using UnityEditor.SceneManagement;
using UnityEngine;

public static class TestAppSetup
{
    const string ScenePath = "Assets/TestApp.unity";

    [MenuItem("Test App/Build")]
    public static void Build()
    {
        Prepare();
        Directory.CreateDirectory("Builds");
        var report = BuildPipeline.BuildPlayer(new BuildPlayerOptions
        {
            scenes = new[] { ScenePath },
            locationPathName = "Builds/testapp.apk",
            target = BuildTarget.Android,
            options = BuildOptions.Development,
        });
        Debug.Log($"TESTAPP_BUILD result={report.summary.result} size={report.summary.totalSize} errors={report.summary.totalErrors}");
        if (Application.isBatchMode)
            EditorApplication.Exit(report.summary.result == UnityEditor.Build.Reporting.BuildResult.Succeeded ? 0 : 1);
    }

    static void Prepare()
    {
        PlayerSettings.companyName = "Onlooker";
        PlayerSettings.productName = "Onlooker Test App";
        PlayerSettings.SetApplicationIdentifier(NamedBuildTarget.Android, "dev.onlooker.testapp");
        PlayerSettings.SetScriptingBackend(NamedBuildTarget.Android, ScriptingImplementation.IL2CPP);
        PlayerSettings.Android.targetArchitectures = AndroidArchitecture.ARM64;

        // The app's own choice: mixed reality, so the wearer sees the room.
        var config = OVRProjectConfig.CachedProjectConfig;
        config.insightPassthroughSupport = OVRProjectConfig.FeatureSupport.Required;
        OVRProjectConfig.CommitProjectConfig(config);

        var scene = EditorSceneManager.NewScene(NewSceneSetup.EmptyScene, NewSceneMode.Single);
        var rig = (GameObject)PrefabUtility.InstantiatePrefab(
            AssetDatabase.LoadAssetAtPath<GameObject>("Packages/com.meta.xr.sdk.core/Prefabs/OVRCameraRig.prefab"));
        var manager = rig.GetComponent<OVRManager>();
        manager.trackingOriginType = OVRManager.TrackingOrigin.FloorLevel;
        manager.isInsightPassthroughEnabled = true;
        foreach (var cam in rig.GetComponentsInChildren<Camera>(true))
        {
            cam.clearFlags = CameraClearFlags.SolidColor;
            cam.backgroundColor = new Color(0f, 0f, 0f, 0f);
        }
        rig.AddComponent<OVRPassthroughLayer>();

        var light = new GameObject("Light").AddComponent<Light>();
        light.type = LightType.Directional;
        light.transform.rotation = Quaternion.Euler(50f, -30f, 0f);

        // Things to film: a ring of cubes at table height round the start
        // point, each a different colour, and a ball above them.
        // An unlit shader of the pipeline the project really uses. Meta's
        // project template installs URP but assigns no pipeline asset, so it
        // renders with Unity's built-in pipeline, where URP's shaders draw
        // magenta (found 2026-12-08). Unlit, not Lit, also because URP's Lit
        // costs about 20 minutes of variant preparation on every build. The
        // package draws whatever the app draws, so either pipeline is a test.
        bool urp = UnityEngine.Rendering.GraphicsSettings.defaultRenderPipeline != null;
        var lit = Shader.Find(urp ? "Universal Render Pipeline/Unlit" : "Unlit/Color");
        string tag = urp ? "Urp" : "Builtin";
        Debug.Log($"TESTAPP_PIPELINE {(urp ? "URP" : "built-in")}");
        for (int i = 0; i < 8; i++)
        {
            float a = i * Mathf.PI / 4f;
            var cube = GameObject.CreatePrimitive(PrimitiveType.Cube);
            cube.name = $"Cube {i}";
            cube.transform.position = new Vector3(Mathf.Sin(a) * 1.2f, 1.0f, Mathf.Cos(a) * 1.2f);
            cube.transform.localScale = Vector3.one * 0.15f;
            cube.GetComponent<Renderer>().sharedMaterial = Material(lit, Color.HSVToRGB(i / 8f, 0.8f, 1f), $"{tag}Cube{i}");
        }
        var ball = GameObject.CreatePrimitive(PrimitiveType.Sphere);
        ball.name = "Ball";
        ball.transform.position = new Vector3(0f, 1.6f, 1.2f);
        ball.transform.localScale = Vector3.one * 0.25f;
        ball.GetComponent<Renderer>().sharedMaterial = Material(lit, Color.white, $"{tag}Ball");

        // The bench's load, off unless asked for (TestAppLoad.cs). Lit, as
        // spike 5's was: the bench is about cost.
        var load = new GameObject("Bench Load").AddComponent<TestAppLoad>();
        load.lit = Material(Shader.Find(urp ? "Universal Render Pipeline/Lit" : "Standard"), new Color(0.8f, 0.8f, 0.8f), $"{tag}Load");

        EditorSceneManager.SaveScene(scene, ScenePath);
        EditorBuildSettings.scenes = new[] { new EditorBuildSettingsScene(ScenePath, true) };
        AssetDatabase.SaveAssets();
    }

    static Material Material(Shader shader, Color colour, string name)
    {
        string path = $"Assets/{name}.mat";
        var m = AssetDatabase.LoadAssetAtPath<Material>(path);
        if (m != null) return m;
        m = new Material(shader);
        m.color = colour;
        if (m.HasProperty("_BaseColor")) m.SetColor("_BaseColor", colour);
        AssetDatabase.CreateAsset(m, path);
        return m;
    }
}
