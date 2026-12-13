// The mixed reality test scene: what a real app on the headset would have,
// made only of Meta's own parts, and nothing of Onlooker's. It is for the take
// together (PLAN.md, step 6): hands drawn over the wearer's hands, things to
// pick up that fall onto the real tables, panels with buttons, rays.
//
//   Unity -batchmode -projectPath <project> -executeMethod TestAppMixed.Build
//
// From Meta's packages (verified against Meta's documentation, 2026-12-13):
// Interaction SDK's comprehensive rig (hands, controllers, poke, ray, grab,
// distance grab), its sample props (chess piece, key, doll, each with hand
// poses), its UI set (a dialog on a backplate), its sample sounds, and MRUK (the room's scan, invisible
// colliders on its surfaces, the tables). MRUK asks for spatial data at
// start; the wearer answers. TestAppRoom.cs and TestAppSounds.cs, copied
// into Assets/ beside this, are the scene's own logic.
//
// Built on Unity's built-in pipeline: Meta's sample props use its Standard
// shader. Locomotion is switched off: moving the rig would move the content
// away from the room.

using System.Collections.Generic;
using System.IO;
using System.Linq;
using Meta.XR.MRUtilityKit;
using Oculus.Interaction;
using Oculus.Interaction.Grab;
using Oculus.Interaction.HandGrab;
using Oculus.Interaction.Input;
using UnityEditor;
using UnityEditor.Events;
using UnityEditor.SceneManagement;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.UI;

public static class TestAppMixed
{
    const string ScenePath = "Assets/TestAppMixed.unity";
    const string Folder = "Assets/TestAppMixed";
    const string Isdk = "Packages/com.meta.xr.sdk.interaction";
    const string IsdkOvr = "Packages/com.meta.xr.sdk.interaction.ovr";
    const string Mruk = "Packages/com.meta.xr.mrutilitykit";
    const string Props = Isdk + "/Runtime/Sample/Objects/Props";
    const string UiSet = Isdk + "/Runtime/Sample/Objects/UISet/Prefabs";
    const string Templates = Isdk + "/Editor/QuickActions/Templates";
    const string Audio = Isdk + "/Runtime/Sample/Audio/Content/Interaction_";

    /// How many of each thing to drop on the table: cubes of each colour,
    /// and each prop.
    const int EachCube = 2, EachProp = 1;
    /// Cube edge, metres. Chosen: a size a hand closes round.
    const float CubeSize = 0.07f;
    static readonly (string name, Color color)[] CubeColours =
    {
        ("Coral", new Color(1f, 0.45f, 0.35f)),
        ("Teal", new Color(0.2f, 0.75f, 0.7f)),
        ("Violet", new Color(0.55f, 0.45f, 0.95f)),
    };

    [MenuItem("Test App/Build (mixed reality scene)")]
    public static void Build()
    {
        TestAppSetup.SetPipeline(null);
        Prepare();
        TestAppSetup.BuildScene(ScenePath);
    }

    static void Prepare()
    {
        TestAppSetup.PlayerSetup(handsAndRoom: true);
        TextMeshProResources();
        Directory.CreateDirectory(Folder);
        var scene = EditorSceneManager.NewScene(NewSceneSetup.EmptyScene, NewSceneMode.Single);

        var rig = TestAppSetup.CameraRig();
        var interactions = Instantiate(IsdkOvr + "/Runtime/Prefabs/OVRComprehensiveInteractionRig.prefab", rig.transform);
        // Locomotion is spread over the rig; the Locomotor is what moves it.
        int off = 0;
        foreach (var t in interactions.GetComponentsInChildren<Transform>(true))
            if (t.name == "Locomotor")
            {
                t.gameObject.SetActive(false);
                off++;
            }
        if (off == 0) throw new System.Exception("no Locomotor in the interaction rig");
        Debug.Log($"TESTAPP_MIXED locomotion off ({off})");

        // The rig finds tracking space through these. Meta's Quick Action
        // sets them; left empty, hands are never placed in the world (a
        // thousand errors a second on the headset, 2026-12-13).
        var ovrRig = rig.GetComponent<OVRCameraRig>();
        var refs = interactions.GetComponentsInChildren<OVRCameraRigRef>(true);
        if (refs.Length == 0) throw new System.Exception("no OVRCameraRigRef in the interaction rig");
        foreach (var r in refs) r.InjectInteractionOVRCameraRig(ovrRig);
        Debug.Log($"TESTAPP_MIXED camera rig given to {refs.Length} rig references");

        // Unity UI reaches Interaction SDK's pointers through this module.
        var events = new GameObject("EventSystem", typeof(EventSystem), typeof(PointableCanvasModule));

        // A soft key light and a sky-to-ground fill, so the things read as
        // solid in the room's light rather than as flat colour.
        var light = new GameObject("Light").AddComponent<Light>();
        light.type = LightType.Directional;
        light.color = new Color(1f, 0.96f, 0.9f);
        light.intensity = 1f;
        light.transform.rotation = Quaternion.Euler(40f, -35f, 0f);
        RenderSettings.ambientMode = UnityEngine.Rendering.AmbientMode.Trilight;
        RenderSettings.ambientSkyColor = new Color(0.75f, 0.78f, 0.85f);
        RenderSettings.ambientEquatorColor = new Color(0.5f, 0.5f, 0.52f);
        RenderSettings.ambientGroundColor = new Color(0.3f, 0.28f, 0.26f);

        // The room: MRUK loads the scan (and asks for spatial data), and an
        // effect mesh lays invisible colliders on every surface something
        // could land on. Both wait for TestAppRoom, which starts them in order.
        // From the device only. MRUK's prefab keeps Meta's sample rooms for a
        // headset without a scan; their materials use MRUKLit, which borrows
        // URP Lit's passes, and that alone made Unity prepare some 108
        // billion shader variants: over an hour of build (2026-12-13). This
        // scene has its own table for a room without a scan.
        var mruk = Instantiate(Mruk + "/Core/Tools/MRUK.prefab", null).GetComponent<MRUK>();
        mruk.SceneSettings.DataSource = MRUK.SceneDataSource.Device;
        mruk.SceneSettings.RoomPrefabs = new GameObject[0];
        mruk.SceneSettings.SceneJsons = new TextAsset[0];
        var surfaces = Instantiate(Mruk + "/Core/Tools/EffectMesh.prefab", null).GetComponent<EffectMesh>();
        surfaces.SpawnOnStart = MRUK.RoomFilter.None;
        surfaces.Colliders = true;
        surfaces.Labels = MRUKAnchor.SceneLabels.FLOOR | MRUKAnchor.SceneLabels.WALL_FACE | MRUKAnchor.SceneLabels.TABLE
            | MRUKAnchor.SceneLabels.COUCH | MRUKAnchor.SceneLabels.STORAGE | MRUKAnchor.SceneLabels.BED
            | MRUKAnchor.SceneLabels.OTHER | MRUKAnchor.SceneLabels.INVISIBLE_WALL_FACE;
        var so = new SerializedObject(surfaces);
        so.FindProperty("hideMesh").boolValue = true;
        so.ApplyModifiedPropertiesWithoutUndo();

        // The things to pick up, each saved as a prefab TestAppRoom drops.
        var things = new List<(GameObject prefab, int count)>();
        foreach (var (name, color) in CubeColours)
            things.Add((Save(GrabbableCube(name, color), $"Cube {name}"), EachCube));
        foreach (var prop in new[] { "ChessPiece", "Key", "Doll" })
            things.Add((Save(WithDistanceGrab(Instantiate($"{Props}/{prop}/{prop}.prefab", null)), prop), EachProp));

        // A table of the scene's own, for a room with no scan; its origin on
        // the floor.
        var table = GameObject.CreatePrimitive(PrimitiveType.Cube);
        table.name = "Fallback Table";
        table.transform.localScale = new Vector3(0.9f, 0.74f, 0.55f);
        var top = new GameObject("Table");
        table.transform.SetParent(top.transform, false);
        table.transform.localPosition = new Vector3(0f, 0.37f, 0f);
        table.GetComponent<Renderer>().sharedMaterial =
            TestAppSetup.Material(Shader.Find("Standard"), new Color(0.55f, 0.45f, 0.35f), "MixedTable");
        top.SetActive(false);

        var panels = Panels(out var dropButton);
        var panelSounds = panels.gameObject.AddComponent<TestAppSounds>();
        panelSounds.hover = Clips("BasicRay_Hover");
        panelSounds.press = Clips("BasicRay_Press");

        var room = new GameObject("Room").AddComponent<TestAppRoom>();
        room.surfaces = surfaces;
        room.things = things.Select(t => t.prefab).ToArray();
        room.counts = things.Select(t => t.count).ToArray();
        room.panels = panels;
        room.fallbackTable = top;
        room.appear = Clips("Object_Reappear_01")[0];
        UnityEventTools.AddPersistentListener(dropButton.onValueChanged, room.Pressed);

        PlainMaterials(scene);
        EditorSceneManager.SaveScene(scene, ScenePath);
        AssetDatabase.SaveAssets();
        CheckNoUrpLit(scene);
        Debug.Log($"TESTAPP_MIXED scene saved: {things.Count} kinds of things, events {events.name}");
    }

    // Meta's panels use TextMeshPro, which needs its settings and font in
    // the project. Without them every text throws on the headset
    // (2026-12-13). AssetDatabase.ImportPackage waits for an editor update
    // that a batch run never gives it, so they are imported once from the
    // command line (docs/DEVELOPING.md) and the project keeps them.
    const string TmpSettings = "Assets/TextMesh Pro/Resources/TMP Settings.asset";

    static void TextMeshProResources()
    {
        if (!File.Exists(TmpSettings))
            throw new System.Exception("TextMeshPro's resources are missing: import them once, as docs/DEVELOPING.md says");
        Debug.Log("TESTAPP_MIXED TextMeshPro resources in place");
    }

    // Shaders that use URP Lit's passes. With URP installed (Onlooker's
    // package needs it; Meta's template has it), one material on any of
    // them makes Unity prepare tens of billions of URP Lit variants: an hour
    // or more of build, on the built-in pipeline too (2026-12-13). Meta's
    // controller models use Meta/Lit; MRUK's sample rooms use MRUKLit.
    static readonly string[] BorrowsUrpLit =
        { "Universal Render Pipeline/Lit", "Meta/Lit", "Meta/Lit Transparent", "Meta/MRUK/MixedReality/MRUKLit" };

    // Standard copies, same texture and colour, for the scene's materials on
    // those shaders.
    static void PlainMaterials(UnityEngine.SceneManagement.Scene scene)
    {
        var plain = new Dictionary<Material, Material>();
        foreach (var root in scene.GetRootGameObjects())
            foreach (var r in root.GetComponentsInChildren<Renderer>(true))
            {
                var mats = r.sharedMaterials;
                bool changed = false;
                for (int i = 0; i < mats.Length; i++)
                {
                    var m = mats[i];
                    if (m == null || System.Array.IndexOf(BorrowsUrpLit, m.shader.name) < 0) continue;
                    if (!plain.TryGetValue(m, out var p))
                    {
                        p = new Material(Shader.Find("Standard")) { mainTexture = m.mainTexture };
                        p.color = m.HasProperty("_BaseColor") ? m.GetColor("_BaseColor") : Color.white;
                        AssetDatabase.CreateAsset(p, $"{Folder}/Plain {m.name}.mat");
                        plain[m] = p;
                    }
                    mats[i] = p;
                    changed = true;
                }
                if (changed) r.sharedMaterials = mats;
            }
        Debug.Log($"TESTAPP_MIXED plain copies of {plain.Count} materials: {string.Join(", ", plain.Keys.Select(m => m.name))}");
    }

    // Stops before the long part of the build if anything the scene's
    // objects use (spawned prefabs too) is on one of them. By the objects'
    // own references, as the build goes: a model file links materials that
    // no renderer uses, and the build leaves those out.
    static void CheckNoUrpLit(UnityEngine.SceneManagement.Scene scene)
    {
        foreach (var o in EditorUtility.CollectDependencies(scene.GetRootGameObjects()))
        {
            string shader = o is Material m ? m.shader.name : o is Shader sh ? sh.name : null;
            if (shader != null && System.Array.IndexOf(BorrowsUrpLit, shader) >= 0)
                throw new System.Exception($"{o.name} ({AssetDatabase.GetAssetPath(o)}) is on {shader}: the build would compile URP Lit");
        }
        Debug.Log("TESTAPP_MIXED nothing in the scene reaches URP Lit");
    }

    // A cube with physics that hands and controllers grab, near or by ray:
    // what Interaction SDK's grab and distance grab Quick Actions add.
    static GameObject GrabbableCube(string name, Color color)
    {
        var cube = GameObject.CreatePrimitive(PrimitiveType.Cube);
        cube.name = $"Cube {name}";
        cube.transform.localScale = Vector3.one * CubeSize;
        var material = TestAppSetup.Material(Shader.Find("Standard"), color, $"MixedCube{name}");
        material.SetFloat("_Glossiness", 0.55f);
        cube.GetComponent<Renderer>().sharedMaterial = material;
        var body = cube.AddComponent<Rigidbody>();
        body.mass = 0.2f;
        var grabbable = cube.AddComponent<Grabbable>();
        grabbable.InjectOptionalRigidbody(body);

        var near = Template("Template_HandGrabInteraction.prefab", cube.transform);
        var hand = near.GetComponent<HandGrabInteractable>();
        hand.InjectRigidbody(body);
        hand.InjectSupportedGrabTypes(GrabTypeFlags.Pinch | GrabTypeFlags.Palm);
        hand.InjectOptionalPointableElement(grabbable);
        var grab = near.GetComponent<GrabInteractable>();
        grab.InjectRigidbody(body);
        grab.InjectOptionalPointableElement(grabbable);
        return WithDistanceGrab(cube);
    }

    // Grabbing from afar with the ray, the object flying to the hand.
    static GameObject WithDistanceGrab(GameObject thing)
    {
        var body = thing.GetComponentInChildren<Rigidbody>();
        var grabbable = thing.GetComponentInChildren<Grabbable>();
        if (body == null || grabbable == null) throw new System.Exception($"{thing.name}: no rigidbody or grabbable");
        // Meta's samples keep their props still until grabbed; these fall.
        body.isKinematic = false;
        body.useGravity = true;
        var far = Template("Template_DistanceGrabInteraction_InteractableToHand.prefab", grabbable.transform);
        var hand = far.GetComponentInChildren<DistanceHandGrabInteractable>();
        hand.InjectRigidbody(body);
        hand.InjectSupportedGrabTypes(GrabTypeFlags.Pinch | GrabTypeFlags.Palm);
        hand.InjectOptionalPointableElement(grabbable);
        var grab = far.GetComponentInChildren<DistanceGrabInteractable>();
        grab.InjectRigidbody(body);
        grab.InjectOptionalPointableElement(grabbable);
        var snap = far.GetComponent<SnapInteractor>();
        if (snap != null) Object.DestroyImmediate(snap);

        // The ray's reticle draws over the thing's own mesh. Meta's Quick
        // Action fills these; left empty, each ray hit threw (2026-12-13).
        var filter = thing.GetComponentInChildren<MeshFilter>();
        var renderer = thing.GetComponentInChildren<MeshRenderer>();
        if (filter == null || renderer == null) throw new System.Exception($"{thing.name}: no mesh for the reticle");
        foreach (var r in far.GetComponentsInChildren<MonoBehaviour>(true))
        {
            var field = r.GetType().Name switch { "ReticleDataMesh" => "_filter", "ReticleDataIcon" => "_renderer", _ => null };
            if (field == null) continue;
            var so = new SerializedObject(r);
            so.FindProperty(field).objectReferenceValue = field == "_filter" ? filter : renderer;
            so.ApplyModifiedPropertiesWithoutUndo();
        }

        var sounds = body.gameObject.AddComponent<TestAppSounds>();
        sounds.pointable = grabbable;
        sounds.grab = Clips("BasicGrab_Grab_0");
        sounds.release = Clips("BasicGrab_Release_0");
        sounds.impact = Clips("Object_Impact_");
        return thing;
    }

    // Interaction SDK's sample clips whose names start so.
    static AudioClip[] Clips(string start)
    {
        var folder = Path.GetDirectoryName(Audio);
        var clips = AssetDatabase.FindAssets("t:AudioClip", new[] { folder })
            .Select(AssetDatabase.GUIDToAssetPath)
            .Where(p => Path.GetFileName(p).StartsWith("Interaction_" + start))
            .Select(AssetDatabase.LoadAssetAtPath<AudioClip>)
            .ToArray();
        if (clips.Length == 0) throw new System.Exception($"no sound named {start}");
        return clips;
    }

    // One panel: Meta's dialog on a backplate; its primary button drops the
    // things again. (A content panel and a grid menu beside it were too
    // much in the shot, on the wearer's word, 2026-12-13.)
    static Transform Panels(out Toggle dropButton)
    {
        var root = new GameObject("Panels").transform;
        var backplate = Instantiate(UiSet + "/Backplate/EmptyUIBackplateWithCanvas.prefab", root);
        var canvas = backplate.GetComponentInChildren<Canvas>().transform;
        var dialog = Instantiate(UiSet + "/Dialog/Dialog2Button_IconAndText.prefab", canvas);
        var dialogRect = (RectTransform)dialog.transform;
        dialogRect.anchoredPosition3D = Vector3.zero;
        dialogRect.localRotation = Quaternion.identity;
        dialogRect.localScale = Vector3.one;
        // The dialog sizes itself to its content; lay it out before reading
        // its size (it read zero without, 2026-12-13).
        Canvas.ForceUpdateCanvases();
        LayoutRebuilder.ForceRebuildLayoutImmediate(dialogRect);
        var size = dialogRect.rect.size;
        if (size.x < 100f || size.y < 100f) size = new Vector2(400f, 260f);
        size += new Vector2(40f, 40f);
        Debug.Log($"TESTAPP_MIXED dialog size {size}");
        foreach (var r in backplate.GetComponentsInChildren<RectTransform>(true))
            if (r.name == "CanvasRoot" || r.name == "UIBackplate") r.sizeDelta = size;
        // Meta's UI set makes its dialog buttons of toggles: each press
        // flips the value. The primary one drops the things.
        dropButton = null;
        foreach (var t in dialog.GetComponentsInChildren<Toggle>(true))
            if (dropButton == null || t.name.StartsWith("Primary")) dropButton = t;
        if (dropButton == null) throw new System.Exception("the dialog has no button");
        Debug.Log($"TESTAPP_MIXED drop button: {dropButton.name}");

        backplate.transform.localPosition = Vector3.zero;
        return root;
    }

    // Unpacked: a change a script makes to a prefab instance is saved only
    // when recorded as an override, and the first builds lost them all (the
    // MRUK settings among them). Unpacked, the scene holds plain objects.
    static GameObject Instantiate(string path, Transform parent)
    {
        var asset = AssetDatabase.LoadAssetAtPath<GameObject>(path);
        if (asset == null) throw new System.Exception($"not found: {path}");
        var go = (GameObject)PrefabUtility.InstantiatePrefab(asset, parent);
        PrefabUtility.UnpackPrefabInstance(go, PrefabUnpackMode.Completely, InteractionMode.AutomatedAction);
        return go;
    }

    // Quick Action templates live in an Editor folder: unpacked like
    // everything else, so the build keeps the objects.
    static GameObject Template(string file, Transform parent)
    {
        var go = Instantiate($"{Templates}/{file}", parent);
        go.transform.localPosition = Vector3.zero;
        go.transform.localRotation = Quaternion.identity;
        go.transform.localScale = Vector3.one;
        return go;
    }

    static GameObject Save(GameObject go, string name)
    {
        var prefab = PrefabUtility.SaveAsPrefabAsset(go, $"{Folder}/{name}.prefab");
        Object.DestroyImmediate(go);
        return prefab;
    }
}
