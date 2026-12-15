using UnityEngine;

namespace Onlooker
{
    // Every line the package writes starts with "Onlooker:", so
    // `adb logcat -s Unity | grep Onlooker:` shows the package alone.
    internal static class Log
    {
        public static void Info(string text) => Debug.Log("Onlooker: " + text);
        public static void Warning(string text) => Debug.LogWarning("Onlooker: " + text);
        public static void Error(string text) => Debug.LogError("Onlooker: " + text);
    }
}
