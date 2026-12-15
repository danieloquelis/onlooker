// The test app for step 4: what an app developer would have, and nothing of
// Onlooker's. Copied into a project made by Meta's own setup tool (see
// plugins/unity/README.md, "Testing"); the package is added to that project
// by its manifest alone.
//
//   Unity -batchmode -projectPath <project> -executeMethod TestAppSetup.Build
//
// Build keeps the project's render pipeline. BuildBuiltin takes the pipeline
// asset away, as Meta's project template has it; BuildUrp makes the app a URP
// app with the settings that might upset the package: HDR on, post-processing
// on the wearer's camera, and a renderer feature of the app's own drawing
// over the whole picture (DESIGN.md, "Not proven", item 6).
//
// The scene is an OVRCameraRig with passthrough, as Meta's mixed reality
// samples have, a light, a few objects to film, and two holes that show
// passthrough, one of each kind Meta documents (item 7). TestAppLoad.cs,
// TestAppHole.shader, TestAppTint.shader and TestAppVeil.shader, copied into
// Assets/ beside this, are the bench's load, the tutorial's hole, the
// renderer feature's shader and a see-through sheet that writes depth. The package must find all it needs without anything here knowing
// it exists.

using System.IO;
using UnityEditor;
using UnityEditor.Build;
using UnityEditor.SceneManagement;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;

public static class TestAppSetup
{
    const string ScenePath = "Assets/TestApp.unity";

    [MenuItem("Test App/Build")]
    public static void Build() => BuildWith(null);

    [MenuItem("Test App/Build (built-in pipeline)")]
    public static void BuildBuiltin() => BuildWith(false);

    [MenuItem("Test App/Build (URP)")]
    public static void BuildUrp() => BuildWith(true);

    static void BuildWith(bool? urp)
    {
        if (urp == true) UseUrp();
        else if (urp == false) SetPipeline(null);
        Prepare();
        BuildScene(ScenePath);
    }

    // The app with one scene; exits batch mode with the result.
    internal static void BuildScene(string scenePath)
    {
        Directory.CreateDirectory("Builds");
        var report = BuildPipeline.BuildPlayer(new BuildPlayerOptions
        {
            scenes = new[] { scenePath },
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
        PlayerSetup();
        var scene = EditorSceneManager.NewScene(NewSceneSetup.EmptyScene, NewSceneMode.Single);
        var rig = CameraRig();
        bool urp = GraphicsSettings.defaultRenderPipeline != null;

        if (urp)
        {
            // Post-processing on the wearer's camera, and a global volume
            // with bloom and tone mapping for it to apply.
            foreach (var cam in rig.GetComponentsInChildren<Camera>(true))
                cam.GetUniversalAdditionalCameraData().renderPostProcessing = true;
            var volume = new GameObject("Post-processing").AddComponent<Volume>();
            volume.isGlobal = true;
            volume.sharedProfile = PostProfile();
        }

        var light = new GameObject("Light").AddComponent<Light>();
        light.type = LightType.Directional;
        light.transform.rotation = Quaternion.Euler(50f, -30f, 0f);

        // Things to film: a ring of cubes at table height round the start
        // point, each a different colour, and a ball above them. They are
        // made round the origin, under one object that TestAppLoad moves to
        // the floor under the wearer's head at start: on a desk, the
        // headset's origin can be anywhere.
        // An unlit shader of the pipeline the project really uses. Meta's
        // project template installs URP but assigns no pipeline asset, so it
        // renders with Unity's built-in pipeline, where URP's shaders draw
        // magenta (found 2026-12-08). Unlit, not Lit, also because URP's Lit
        // costs about 20 minutes of variant preparation on every build. The
        // package draws whatever the app draws, so either pipeline is a test.
        var lit = Shader.Find(urp ? "Universal Render Pipeline/Unlit" : "Unlit/Color");
        string tag = urp ? "Urp" : "Builtin";
        Debug.Log($"TESTAPP_PIPELINE {(urp ? "URP" : "built-in")}");
        var content = new GameObject("Content").transform;
        for (int i = 0; i < 8; i++)
        {
            float a = i * Mathf.PI / 4f;
            var cube = GameObject.CreatePrimitive(PrimitiveType.Cube);
            cube.name = $"Cube {i}";
            cube.transform.SetParent(content);
            cube.transform.position = new Vector3(Mathf.Sin(a) * 1.2f, 1.0f, Mathf.Cos(a) * 1.2f);
            cube.transform.localScale = Vector3.one * 0.15f;
            cube.GetComponent<Renderer>().sharedMaterial = Material(lit, Color.HSVToRGB(i / 8f, 0.8f, 1f), $"{tag}Cube{i}");
        }
        var ball = GameObject.CreatePrimitive(PrimitiveType.Sphere);
        ball.name = "Ball";
        ball.transform.SetParent(content);
        ball.transform.position = new Vector3(0f, 1.6f, 1.2f);
        ball.transform.localScale = Vector3.one * 0.25f;
        ball.GetComponent<Renderer>().sharedMaterial = Material(lit, Color.white, $"{tag}Ball");

        // Two holes that show passthrough, each over the top half of a side
        // cube. The stand-in phone's view is at the cubes' height, so the
        // holes' lower faces are edge on to it, and half of each cube's
        // height should be missing from the picture. Boxes, not quads, so
        // they work whichever side of the ring the view is on. Cube 2: the tutorial's
        // shader, opaque, drawn with the cubes. Cube 6: Meta's own material
        // from its Passthrough Window building block, drawn after everything
        // (queue 5000), multiplying what is there by its alpha.
        Hole(content, "Hole (tutorial)", new Vector3(1.2f, 1.1f, 0f),
             Material(Shader.Find("TestApp/PassthroughHole"), Color.black, "Hole"));
        Hole(content, "Hole (Meta's building block)", new Vector3(-1.2f, 1.1f, 0f),
             AssetDatabase.LoadAssetAtPath<Material>(
                 "Packages/com.meta.xr.sdk.core/Editor/BuildingBlocks/BlockData/PassthroughWindow/Materials/SelectivePassthrough.mat"));

        // A see-through sheet that writes depth, as Meta's drawn hands do
        // (TestAppVeil.shader), 0.4 m in front of the stand-in phone's view
        // and before the nearest cube, which is 0.73 m from it. A picture's
        // distances are the solid content's alone, so the sheet must be in
        // the picture and not in its distances (DESIGN.md, "Depth").
        // The stand-in's view is at (0, 1, 2) here, looking at the centre: the
        // wire's z is the other way round from Unity's.
        var sheet = GameObject.CreatePrimitive(PrimitiveType.Cube);
        sheet.name = "Veil";
        sheet.transform.SetParent(content);
        Object.DestroyImmediate(sheet.GetComponent<Collider>());
        sheet.transform.position = new Vector3(0f, 1.0f, 1.6f);
        sheet.transform.localScale = new Vector3(0.25f, 0.25f, 0.01f);
        var veil = Material(Shader.Find("TestApp/Veil"), Color.white, "Veil");
        sheet.GetComponent<Renderer>().sharedMaterial = veil;
        Debug.Log($"TESTAPP veil: {veil.shader.name}, queue {veil.renderQueue}, at {sheet.transform.position}");

        // The bench's load, off unless asked for (TestAppLoad.cs). Lit, as
        // spike 5's was: the bench is about cost. On URP, Simple Lit: URP's
        // Lit adds some 25 minutes to every build (DEVELOPING.md).
        var load = new GameObject("Bench Load").AddComponent<TestAppLoad>();
        load.content = content;
        load.lit = Material(Shader.Find(urp ? "Universal Render Pipeline/Simple Lit" : "Standard"), new Color(0.8f, 0.8f, 0.8f), urp ? "UrpLoadSimple" : "BuiltinLoad");

        EditorSceneManager.SaveScene(scene, ScenePath);
        EditorBuildSettings.scenes = new[] { new EditorBuildSettingsScene(ScenePath, true) };
        AssetDatabase.SaveAssets();
    }

    // The app's identity and build settings, and its own choice of mixed
    // reality: the wearer sees the room. The mixed reality scene also uses
    // hands and the room's scan (TestAppMixed.cs); the others leave both
    // off, as they were before it, so the bench is unchanged.
    internal static void PlayerSetup(bool handsAndRoom = false)
    {
        PlayerSettings.companyName = "Onlooker";
        PlayerSettings.productName = "Onlooker Test App";
        PlayerSettings.SetApplicationIdentifier(NamedBuildTarget.Android, "dev.onlooker.testapp");
        PlayerSettings.SetScriptingBackend(NamedBuildTarget.Android, ScriptingImplementation.IL2CPP);
        PlayerSettings.Android.targetArchitectures = AndroidArchitecture.ARM64;
        var config = OVRProjectConfig.CachedProjectConfig;
        config.insightPassthroughSupport = OVRProjectConfig.FeatureSupport.Required;
        config.handTrackingSupport = handsAndRoom
            ? OVRProjectConfig.HandTrackingSupport.ControllersAndHands
            : OVRProjectConfig.HandTrackingSupport.ControllersOnly;
        config.sceneSupport = handsAndRoom ? OVRProjectConfig.FeatureSupport.Required : OVRProjectConfig.FeatureSupport.None;
        OVRProjectConfig.CommitProjectConfig(config);
    }

    // Meta's camera rig, on the floor, with passthrough behind a clear picture.
    internal static GameObject CameraRig()
    {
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
        return rig;
    }

    static void Hole(Transform content, string name, Vector3 position, Material material)
    {
        if (material == null) throw new System.Exception($"no material for {name}");
        var hole = GameObject.CreatePrimitive(PrimitiveType.Cube);
        hole.name = name;
        hole.transform.SetParent(content);
        Object.DestroyImmediate(hole.GetComponent<Collider>());
        hole.transform.position = position;
        hole.transform.localScale = new Vector3(0.3f, 0.2f, 0.3f);
        hole.GetComponent<Renderer>().sharedMaterial = material;
        Debug.Log($"TESTAPP hole {name}: {material.shader.name}, queue {material.renderQueue}");
    }

    // A URP pipeline asset of the app's own, assigned everywhere: HDR on, 4x
    // MSAA, and one renderer with a full-screen pass that tints the picture
    // (TestAppTint.shader), as an app's colour effect would. The tint keeps
    // alpha, as any effect in a mixed reality app must, or the wearer would
    // lose passthrough. It shows whether the phone's view runs the app's
    // renderer features: if it does, the picture comes out tinted too.
    static void UseUrp()
    {
        const string rendererPath = "Assets/TestUrpRenderer.asset", assetPath = "Assets/TestUrp.asset";
        var asset = AssetDatabase.LoadAssetAtPath<UniversalRenderPipelineAsset>(assetPath);
        if (asset == null)
        {
            var renderer = ScriptableObject.CreateInstance<UniversalRendererData>();
            renderer.postProcessData = AssetDatabase.LoadAssetAtPath<PostProcessData>(
                "Packages/com.unity.render-pipelines.universal/Runtime/Data/PostProcessData.asset");
            AssetDatabase.CreateAsset(renderer, rendererPath);
            var tint = ScriptableObject.CreateInstance<FullScreenPassRendererFeature>();
            tint.name = "Tint";
            tint.injectionPoint = FullScreenPassRendererFeature.InjectionPoint.BeforeRenderingPostProcessing;
            tint.fetchColorBuffer = true;
            tint.passMaterial = Material(Shader.Find("TestApp/Tint"), Color.white, "UrpTint");
            AssetDatabase.AddObjectToAsset(tint, renderer);
            renderer.rendererFeatures.Add(tint);
            // The renderer keeps a list of its features' file ids beside the
            // features; the editor's inspector fills it, so fill it here.
            AssetDatabase.SaveAssets();
            AssetDatabase.TryGetGUIDAndLocalFileIdentifier(tint, out string _, out long id);
            var map = typeof(ScriptableRendererData).GetField("m_RendererFeatureMap",
                System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance);
            ((System.Collections.Generic.List<long>)map.GetValue(renderer)).Add(id);
            EditorUtility.SetDirty(renderer);

            asset = UniversalRenderPipelineAsset.Create(renderer);
            asset.supportsHDR = true;
            asset.msaaSampleCount = 4;
            AssetDatabase.CreateAsset(asset, assetPath);
            AssetDatabase.SaveAssets();
        }
        SetPipeline(asset);
    }

    internal static void SetPipeline(RenderPipelineAsset asset)
    {
        GraphicsSettings.defaultRenderPipeline = asset;
        int current = QualitySettings.GetQualityLevel();
        for (int i = 0; i < QualitySettings.names.Length; i++)
        {
            QualitySettings.SetQualityLevel(i, false);
            QualitySettings.renderPipeline = asset;
        }
        QualitySettings.SetQualityLevel(current, false);
        AssetDatabase.SaveAssets();
    }

    static VolumeProfile PostProfile()
    {
        const string path = "Assets/TestPost.asset";
        var profile = AssetDatabase.LoadAssetAtPath<VolumeProfile>(path);
        if (profile != null) return profile;
        profile = ScriptableObject.CreateInstance<VolumeProfile>();
        AssetDatabase.CreateAsset(profile, path);
        var bloom = profile.Add<Bloom>(true);
        bloom.intensity.Override(2f);
        bloom.threshold.Override(0.8f);
        var tone = profile.Add<Tonemapping>(true);
        tone.mode.Override(TonemappingMode.ACES);
        foreach (var c in profile.components) AssetDatabase.AddObjectToAsset(c, profile);
        AssetDatabase.SaveAssets();
        return profile;
    }

    internal static Material Material(Shader shader, Color colour, string name)
    {
        string path = $"Assets/{name}.mat";
        var m = AssetDatabase.LoadAssetAtPath<Material>(path);
        if (m != null) return m;
        m = new Material(shader);
        if (m.HasProperty("_Color")) m.color = colour;
        if (m.HasProperty("_BaseColor")) m.SetColor("_BaseColor", colour);
        AssetDatabase.CreateAsset(m, path);
        return m;
    }
}
