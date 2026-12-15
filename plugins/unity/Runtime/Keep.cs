// What the headset keeps of a pairing, so that the app can come back after
// it is killed without a new scan (PROTOCOL.md, "Keeping a pairing"): the
// core's pairing record, as text, and the id of the saved room anchor the
// record's alignment is relative to. One file in the app's own storage.
//
// Spike 6 (spikes/FINDINGS.md): the saved anchor came back within 0.55 cm
// and 0.43 degrees in 5 of 5 restarts, while the app's own tracking space
// moved 83 cm. Without the anchor the record means nothing.

using System;
using System.Collections.Generic;
using System.IO;
using UnityEngine;

namespace Onlooker
{
    internal static class Keep
    {
        static string FilePath => Path.Combine(Application.persistentDataPath, "onlooker-pairing.txt");

        // First line the anchor's id, then the record.
        public static void Save(Guid anchor, string record)
        {
            try
            {
                string path = FilePath, temporary = path + ".new";
                File.WriteAllText(temporary, anchor.ToString("D") + "\n" + record);
                if (File.Exists(path)) File.Delete(path);
                File.Move(temporary, path);
            }
            catch (Exception e)
            {
                Log.Warning("could not keep the pairing: " + e.Message);
            }
        }

        public static bool TryLoad(out Guid anchor, out string record)
        {
            anchor = Guid.Empty;
            record = null;
            try
            {
                if (!File.Exists(FilePath)) return false;
                string text = File.ReadAllText(FilePath);
                int newline = text.IndexOf('\n');
                if (newline < 0 || !Guid.TryParse(text.Substring(0, newline), out anchor)) return false;
                record = text.Substring(newline + 1);
                return record.Length > 0;
            }
            catch (Exception e)
            {
                Log.Warning("could not read the kept pairing: " + e.Message);
                return false;
            }
        }

        // The anchor calls wait, and the session's code is unsafe, where C#
        // cannot wait: they are here. The answers come on Unity's thread.
        public static async void SaveAnchor(OVRSpatialAnchor anchor, Action<bool, string> done)
        {
            var result = await anchor.SaveAnchorAsync();
            done(result.Success, result.Status.ToString());
        }

        public static async void LoadAnchor(Guid id, Action<bool, OVRSpatialAnchor.UnboundAnchor> done)
        {
            var found = new List<OVRSpatialAnchor.UnboundAnchor>();
            var result = await OVRSpatialAnchor.LoadUnboundAnchorsAsync(new[] { id }, found);
            bool placed = result.Success && found.Count > 0 && await found[0].LocalizeAsync();
            done(placed, placed ? found[0] : default);
        }

        public static async void EraseAnchor(Guid id)
        {
            var result = await OVRSpatialAnchor.EraseAnchorsAsync(null, new[] { id });
            if (!result.Success) Log.Warning($"the old room anchor was not erased ({result.Status})");
        }

        public static void Delete()
        {
            try
            {
                if (File.Exists(FilePath)) File.Delete(FilePath);
            }
            catch (Exception e)
            {
                Log.Warning("could not drop the kept pairing: " + e.Message);
            }
        }
    }
}
