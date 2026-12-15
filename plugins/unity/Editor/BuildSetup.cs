// What the package needs from the app's project settings, set before every
// Android build, so that installing the package stays the whole integration.
//
// QR codes need the Spatial Data permission (USE_SCENE) and the room anchor
// needs USE_ANCHOR_API. Meta's own build step writes and removes those in
// the manifest according to its project settings (OVRManifestPreprocessor:
// an entry whose feature is off is taken out). So the package does not add
// them itself, which would fight that step; it turns the features on in
// Meta's settings and lets Meta's step write them (DESIGN.md, "In someone else's app").
// The network permission, which Meta's step does not manage, comes from the
// package's own manifest (Runtime/Plugins/Android/Onlooker.androidlib).

using UnityEditor;
using UnityEditor.Build;
using UnityEditor.Build.Reporting;
using UnityEngine;

namespace Onlooker.Editor
{
    internal sealed class BuildSetup : IPreprocessBuildWithReport
    {
        // Before Meta's own build steps, which read these settings.
        public int callbackOrder => -1000;

        public void OnPreprocessBuild(BuildReport report)
        {
            if (report.summary.platform != BuildTarget.Android) return;
            Apply();
        }

        [InitializeOnLoadMethod]
        static void OnLoad()
        {
            // Once the editor has settled, so Meta's settings asset exists.
            EditorApplication.delayCall += () =>
            {
                if (EditorUserBuildSettings.activeBuildTarget == BuildTarget.Android) Apply();
            };
        }

        static void Apply()
        {
            var config = OVRProjectConfig.CachedProjectConfig;
            if (config == null) return;
            bool changed = false;
            if (config.anchorSupport != OVRProjectConfig.AnchorSupport.Enabled)
            {
                config.anchorSupport = OVRProjectConfig.AnchorSupport.Enabled;
                changed = true;
            }
            if (config.sceneSupport == OVRProjectConfig.FeatureSupport.None)
            {
                config.sceneSupport = OVRProjectConfig.FeatureSupport.Supported;
                changed = true;
            }
            if (!changed) return;
            OVRProjectConfig.CommitProjectConfig(config);
            Debug.Log("Onlooker: turned on Anchor support and Scene support in Meta's project settings " +
                      "(Meta > Tools > Project Config). The pairing QR code needs them.");
        }
    }
}
