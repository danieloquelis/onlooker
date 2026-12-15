// The hands the headset draws for the wearer, left out of the picture for
// the phone when the phone asks (PROTOCOL.md, `noh`). The phone's camera
// already shows the real hands, and the drawn ones never sit quite on them
// (DESIGN.md, "Depth").
//
// Only the phone's view loses them: they are switched off as its camera
// starts to draw and back on when it has drawn, so the wearer's eyes, drawn
// in the same frame, have them as before. The app's objects are not moved to
// another layer and nothing of the app's is changed for longer than that.
//
// Which things are drawn hands is Meta's to say, not the core's. They are
// looked for by the names of Meta's components, so the package needs neither
// SDK to be there: an app without the Interaction SDK simply has no
// HandVisual. Hands an app draws its own way are not known and stay.
//
// Main thread.

using System;
using System.Collections.Generic;
using UnityEngine;
using UnityEngine.Rendering;

namespace Onlooker
{
    internal sealed class DrawnHands : IDisposable
    {
        // Meta's components that draw a hand, by full type name. From Meta's
        // page "Hand Visual" (developers.meta.com/vr/documentation/unity/
        // unity-isdk-hand-visual, read 2026-12-15) and the SDKs in the test
        // project: the Interaction SDK's HandVisual; the core SDK's hand
        // prefab, whose mesh is drawn by OVRMeshRenderer (OVRMesh has hands
        // only) and whose bones by OVRSkeletonRenderer. What each draws is
        // on its own object or below it.
        static readonly string[] Kinds = { "Oculus.Interaction.HandVisual", "OVRMeshRenderer", "OVRSkeletonRenderer" };

        // Hands can come with a scene loaded later: looked for again this
        // often while they are left out. Chosen, not measured.
        const float LookAgainSeconds = 2f;

        readonly Camera view;
        readonly List<Type> kinds = new List<Type>();
        readonly HashSet<Renderer> found = new HashSet<Renderer>();
        readonly List<Renderer> off = new List<Renderer>();
        bool leftOut, resolved;
        float lookAt;
        int said = -1;

        public DrawnHands(Camera view) { this.view = view; }

        // Whether the pictures go without the drawn hands. The phone asks
        // (its `info`), and may change its mind.
        public void LeaveOut(bool on)
        {
            if (on == leftOut) return;
            leftOut = on;
            // One pipeline calls one pair, the other the other.
            Camera.onPreCull -= Before;
            Camera.onPostRender -= After;
            RenderPipelineManager.beginCameraRendering -= Before;
            RenderPipelineManager.endCameraRendering -= After;
            Show();
            if (on)
            {
                Camera.onPreCull += Before;
                Camera.onPostRender += After;
                RenderPipelineManager.beginCameraRendering += Before;
                RenderPipelineManager.endCameraRendering += After;
                lookAt = 0f;
                said = -1;
                Look();
            }
            else
            {
                found.Clear();
                Log.Info("drawn hands in the picture again");
            }
        }

        // Call before the view draws: finds the hands there are now, at most
        // every LookAgainSeconds.
        public void Look()
        {
            if (!leftOut || Time.unscaledTime < lookAt) return;
            lookAt = Time.unscaledTime + LookAgainSeconds;
            if (!resolved)
            {
                resolved = true;
                foreach (var assembly in AppDomain.CurrentDomain.GetAssemblies())
                    foreach (string name in Kinds)
                    {
                        var type = assembly.GetType(name, false);
                        if (type != null && typeof(Component).IsAssignableFrom(type)) kinds.Add(type);
                    }
            }
            found.Clear();
            int components = 0;
            foreach (var kind in kinds)
                foreach (var thing in UnityEngine.Object.FindObjectsByType(kind, FindObjectsInactive.Include, FindObjectsSortMode.None))
                {
                    components++;
                    foreach (var renderer in ((Component)thing).GetComponentsInChildren<Renderer>(true)) found.Add(renderer);
                }
            if (found.Count == said) return;
            said = found.Count;
            Log.Info($"drawn hands left out of the picture: {found.Count} drawn things under {components} of Meta's hand components " +
                     $"({kinds.Count} of {Kinds.Length} kinds in this app)");
        }

        void Before(ScriptableRenderContext context, Camera camera) => Before(camera);
        void After(ScriptableRenderContext context, Camera camera) => After(camera);

        void Before(Camera camera)
        {
            if (camera != view || off.Count > 0) return;
            foreach (var renderer in found)
            {
                // Gone with its scene, or already kept from drawing by the app.
                if (renderer == null || renderer.forceRenderingOff) continue;
                renderer.forceRenderingOff = true;
                off.Add(renderer);
            }
        }

        void After(Camera camera)
        {
            if (camera == view) Show();
        }

        void Show()
        {
            foreach (var renderer in off)
                if (renderer != null) renderer.forceRenderingOff = false;
            off.Clear();
        }

        public void Dispose() => LeaveOut(false);
    }
}
