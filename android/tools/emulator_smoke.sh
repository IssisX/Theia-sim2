#!/usr/bin/env bash
# Starts the AVD "theia", installs an APK, opens the app, presses START and records what happened.
# Usage: emulator_smoke.sh APK OUTPUT_DIR
set -euo pipefail
apk=$1
out=$2
app=com.issisx.theia
mkdir -p "$out"
export PATH="$ANDROID_HOME/emulator:$ANDROID_HOME/platform-tools:$PATH"

# "software" picks the emulator's own CPU Vulkan driver.
emulator -version | head -1
emulator -avd theia -no-window -no-audio -no-boot-anim -no-snapshot -gpu software -memory 4096 -cores 4 \
    > "$out/emulator.log" 2>&1 &
emulator_pid=$!

# Without a device most adb commands wait forever.
adb() { timeout 60 "$ANDROID_HOME/platform-tools/adb" "$@"; }

section() { echo "::group::$1"; cat; echo "::endgroup::"; }

finish() {
    grep -iE "vulkan|gpu|error|fatal|lavapipe|swiftshader" "$out/emulator.log" | head -60 | section "Emulator log" || true
    adb logcat -d > "$out/logcat.txt" 2>/dev/null || true
    adb logcat -d -s theia:V AndroidRuntime:E DEBUG:F vulkan:V 2>/dev/null | tail -150 | section "App log" || true
    adb emu kill > /dev/null 2>&1 || true
}
trap finish EXIT

# Artifacts cannot be downloaded everywhere, so the log carries a small copy:
# take the text between the markers through "base64 -d" to get a JPEG.
shot() {
    adb exec-out screencap -p > "$out/$1.png"
    convert "$out/$1.png" -resize 1000x1000 -quality 75 "$out/$1.jpg" || return 0
    { echo "BEGIN $1.jpg"; base64 -w 4000 "$out/$1.jpg"; echo "END $1.jpg"; } | section "Screenshot $1"
}

alive() {
    adb shell pidof "$app" > /dev/null && return
    crash=$(adb logcat -d -b crash | tail -40 | sed 's/%/%25/g' | awk '{printf "%s%%0A", $0}')
    echo "::error title=The app stopped: $1::$crash"
    exit 1
}

for _ in $(seq 150); do
    kill -0 "$emulator_pid" || { echo "::error title=Emulator::it exited while starting"; exit 1; }
    [ "$(adb shell getprop sys.boot_completed 2>/dev/null)" = 1 ] && break
    sleep 2
done
[ "$(adb shell getprop sys.boot_completed)" = 1 ] || { echo "::error title=Emulator::Android did not boot in 5 minutes"; exit 1; }
adb shell input keyevent KEYCODE_WAKEUP
adb shell wm dismiss-keyguard

adb shell cmd gpu vkjson > "$out/vulkan.json" || true
grep -E '"(deviceName|driverInfo|driverName|apiVersion)"' "$out/vulkan.json" | sort -u | section "Vulkan" || true
version=$(adb shell pm list features | sed -n 's/.*android.hardware.vulkan.version=\([0-9]*\).*/\1/p')
if [ -n "$version" ]; then
    echo "::notice title=Emulator Vulkan::$((version >> 22)).$(((version >> 12) & 1023))"
else
    echo "::warning title=Emulator Vulkan::not reported"
fi

adb install -r "$apk"
adb logcat -c
adb shell am start -W -n "$app/.MainActivity" | tee "$out/start.txt"
sleep 15
shot staged
alive "15 s after opening"

adb shell uiautomator dump /sdcard/ui.xml > /dev/null 2>&1 || true
adb shell cat /sdcard/ui.xml > "$out/ui.xml" 2>/dev/null || true
at=$(python3 - "$out/ui.xml" <<'PY'
import re, sys
m = re.search(r'(?:text|content-desc)="START"[^>]*?bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', open(sys.argv[1]).read())
if m:
    x0, y0, x1, y1 = map(int, m.groups())
    print((x0 + x1) // 2, (y0 + y1) // 2)
PY
)
if [ -n "$at" ]; then
    adb shell input tap $at
    sleep 45
    shot running
    alive "45 s after START"
    adb shell cmd device_state print-states | tee "$out/states.txt" || true
    for posture in HALF CLOSED; do
        id=$(grep "$posture" "$out/states.txt" | grep -oE 'identifier=[0-9]+' | head -1 | cut -d= -f2) || true
        [ -n "$id" ] || continue
        adb shell cmd device_state state "$id" || continue
        adb shell input keyevent KEYCODE_WAKEUP
        sleep 6
        shot "$posture"
        alive "after folding to $posture"
    done
    echo "::notice title=Emulator::the app opened, START was pressed, and it was still running 45 s later"
else
    echo "::warning title=Emulator::the app opened and stayed open, but no START button was found on the screen"
fi
