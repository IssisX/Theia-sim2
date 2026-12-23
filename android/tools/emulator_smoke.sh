#!/usr/bin/env bash
# Starts the AVD "theia" at the size of a Galaxy Z Fold 6, installs an APK, runs an impact and
# goes through unfolded, tabletop and cover layout. Records screenshots and logs on the way.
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
emulator=$!

section() { echo "::group::$1"; cat; echo "::endgroup::"; }

finish() {
    grep -iE "vulkan|gpu|error|fatal|lavapipe|swiftshader" "$out/emulator.log" | head -60 | section "Emulator log" || true
    # adb waits forever when there is no device.
    timeout 30 adb logcat -d > "$out/logcat.txt" 2>/dev/null || true
    grep -E " (theia|AndroidRuntime|DEBUG|vulkan) *: " "$out/logcat.txt" | tail -150 | section "App log" || true
    timeout 10 adb emu kill > /dev/null 2>&1 || true
}
trap finish EXIT

# Artifacts cannot be downloaded everywhere, so the log carries a small copy:
# take the text between the markers through "base64 -d" to get a JPEG.
shot() {
    adb exec-out screencap -p > "$out/$1.png"
    convert "$out/$1.png" -resize 1100x1100 -quality 75 "$out/$1.jpg" || return 0
    { echo "BEGIN $1.jpg"; base64 -w 4000 "$out/$1.jpg"; echo "END $1.jpg"; } | section "Screenshot $1"
}

alive() {
    adb shell pidof "$app" > /dev/null && return
    crash=$(adb logcat -d -b crash | tail -40 | sed 's/%/%25/g' | awk '{printf "%s%%0A", $0}')
    echo "::error title=The app stopped: $1::$crash"
    exit 1
}

# Taps the control with this text. The dump fails while the screen keeps changing, so it is retried.
tap() {
    for _ in $(seq 12); do
        adb shell "rm -f /sdcard/ui.xml; uiautomator dump /sdcard/ui.xml" > /dev/null 2>&1 || true
        adb shell cat /sdcard/ui.xml > "$out/ui.xml" 2>/dev/null || true
        at=$(python3 - "$out/ui.xml" "$1" <<'PY'
import re, sys
label = re.escape(sys.argv[2])
m = re.search(rf'(?:text|content-desc)="{label}"[^>]*?bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', open(sys.argv[1]).read())
if m:
    x0, y0, x1, y1 = map(int, m.groups())
    print((x0 + x1) // 2, (y0 + y1) // 2)
PY
)
        [ -n "$at" ] && adb shell input tap $at && return
        sleep 5
    done
    echo "::error title=Emulator::no \"$1\" on the screen"
    shot missing
    exit 1
}

# Number of the device state with this name, empty when the AVD has none.
posture() { adb shell cmd device_state print-states | sed -n "s/.*identifier=\([0-9]*\), name='$1'.*/\1/p" | head -1; }

timeout 180 adb wait-for-device || { kill -0 $emulator && echo "no device after 3 minutes" || echo "the emulator stopped"; exit 1; }
timeout 300 adb shell 'while [ "$(getprop sys.boot_completed)" != 1 ]; do sleep 2; done'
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
adb shell cmd device_state print-states | section "Postures" || true

# The Fold 6 has 1856 x 2160 pixels unfolded and 968 x 2376 on the cover, both at 420 dpi.
# Half of that keeps the layout and leaves the CPU driver a quarter of the pixels.
adb shell wm size 928x1080
adb shell wm density 210
adb shell settings put system accelerometer_rotation 0

adb install -r "$apk"
adb logcat -c
adb shell am start -W -n "$app/.MainActivity" | tee "$out/start.txt"
sleep 15
shot 1-staged
alive "15 s after opening"

tap START
for second in 20 60 120; do
    sleep $((second - ${before:-0}))
    before=$second
    shot "2-running-$second"
    alive "$second s after START"
done

half=$(posture HALF_OPENED)
if [ -n "$half" ]; then
    adb shell cmd device_state state "$half"
    adb shell settings put system user_rotation 1  # turns the hinge horizontal
    sleep 8
    shot 3-tabletop
    adb shell cmd device_state state reset
    adb shell settings put system user_rotation 0
    alive "half folded"
fi

adb shell wm size 484x1188
sleep 8
shot 4-cover
alive "on the cover screen"

adb shell input keyevent KEYCODE_HOME
sleep 3
adb shell am start -W -n "$app/.MainActivity" > /dev/null
sleep 5
shot 5-back
alive "after leaving and coming back"
echo "::notice title=Emulator::ran an impact, changed posture and size, left and came back without stopping"
