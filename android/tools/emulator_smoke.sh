#!/usr/bin/env bash
# Starts the AVD "theia", installs an APK, opens the app and records what happened.
# Usage: emulator_smoke.sh APK OUTPUT_DIR
set -euo pipefail
apk=$1
out=$2
app=com.issisx.theia
mkdir -p "$out"
export PATH="$ANDROID_HOME/emulator:$ANDROID_HOME/platform-tools:$PATH"

# "software" picks the emulator's Lavapipe Vulkan driver.
emulator -avd theia -no-window -no-audio -no-boot-anim -no-snapshot -gpu software -memory 4096 -cores 4 \
    > "$out/emulator.log" 2>&1 &
finish() {
    adb logcat -d > "$out/logcat.txt" 2>/dev/null || true
    adb emu kill > /dev/null 2>&1 || true
}
trap finish EXIT

timeout 600 adb wait-for-device
timeout 600 adb shell 'while [ "$(getprop sys.boot_completed)" != 1 ]; do sleep 2; done'
adb shell input keyevent KEYCODE_WAKEUP
adb shell wm dismiss-keyguard

adb shell cmd gpu vkjson > "$out/vulkan.json" || true
adb shell pm list features | grep vulkan > "$out/features.txt" || true
version=$(sed -n 's/.*android.hardware.vulkan.version=\([0-9]*\).*/\1/p' "$out/features.txt")
if [ -n "$version" ]; then
    echo "::notice title=Emulator Vulkan::$((version >> 22)).$(((version >> 12) & 1023))"
else
    echo "::warning title=Emulator Vulkan::not reported"
fi

adb install -r "$apk"
adb logcat -c
adb shell am start -W -n "$app/.MainActivity" | tee "$out/start.txt"
for i in 1 2 3; do
    sleep 10
    adb exec-out screencap -p > "$out/screen-$i.png"
done

if ! adb shell pidof "$app" > "$out/pid.txt"; then
    crash=$(adb logcat -d -b crash | tail -40 | sed 's/%/%25/g' | awk '{printf "%s%%0A", $0}')
    echo "::error title=The app is not running after 30 s::$crash"
    exit 1
fi
echo "::notice title=Emulator::the app is still running after 30 s"
