#!/bin/sh
# One bench run of the test app against the stand-in phone, nobody in the
# headset. Keeps the headset's log for bench.py.
#
#   run_bench.sh <headset serial> <this computer's address> <out folder> <load> [hz] [seconds]
#
# <load> is the number of lit spheres the test app draws (0 for the plain
# scene, 1000 for spike 5's heavy one). [hz] is the display's refresh rate,
# 72 if left out. Run from the repository root, after
# core/build has the stand-ins. The wear sensor must be overridden first, and
# restored after (docs/DEVELOPING.md).
set -e
serial=$1; host=$2; out=$3; load=$4; hz=${5:-72}; seconds=${6:-130}
app=dev.onlooker.testapp
mkdir -p "$out"
adb -s "$serial" shell am force-stop $app
adb -s "$serial" logcat -c
core/build/onlooker_fake_phone --seconds "$seconds" > "$out/phone.txt" 2>&1 &
phone=$!
adb -s "$serial" logcat -v time > "$out/logcat.txt" 2>&1 &
logcat=$!
adb -s "$serial" shell am start -n $app/com.unity3d.player.UnityPlayerGameActivity \
    --es onlooker_debug "$host" --es onlooker_bench on --es testapp_load "$load" --es testapp_hz "$hz" > /dev/null
wait $phone || true
kill $logcat
adb -s "$serial" shell am force-stop $app
