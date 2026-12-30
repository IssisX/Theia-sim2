#!/usr/bin/env bash
# Starts the AVD "theia" at the size of a Galaxy Z Fold 6, installs an APK, starts a run and saves it. Then come
#   update      starts with the APK "before.apk" next to the new one, installs the new one over it, and looks for the
#               settings and the saved run. Not among the parts that run without being asked for
#   closing     closes the app in every way and looks what is there afterward
#   impact      waits for a real impact, heats the phone, replays and branches
#   postures    half folded and cover layout
#   background  leaves the app and comes back
#   crash       lets it crash and reads the notes about it
#   restart     restarts the phone in the middle of a run
# Records screenshots and logs on the way and reports only what it has seen.
# Usage: emulator_smoke.sh APK OUTPUT_DIR [PART...], all of them without any
set -euo pipefail
apk=$1
out=$2
shift 2
parts=" ${*:-closing impact postures background crash restart} "
wants() { [[ $parts == *" $1 "* ]]; }
app=com.issisx.theiaimpact3d
activity=$app/com.issisx.theia.MainActivity
mkdir -p "$out"
export PATH="$ANDROID_HOME/emulator:$ANDROID_HOME/platform-tools:$PATH"

# "software" picks the emulator's own CPU Vulkan driver.
emulator -version | head -1
emulator -avd theia -no-window -no-audio -no-boot-anim -no-snapshot -gpu software -memory 4096 -cores 4 \
    > "$out/emulator.log" 2>&1 &
emulator=$!

seen=()
section() { echo "::group::$1"; cat; echo "::endgroup::"; }

finish() {
    echo "::notice title=Emulator::seen in$parts: $(printf '%s; ' "${seen[@]}")"
    grep -iE "vulkan|gpu|error|fatal|lavapipe|swiftshader" "$out/emulator.log" | head -60 | section "Emulator log" || true
    # adb waits forever when there is no device.
    timeout 30 adb logcat -d > "$out/logcat.txt" 2>/dev/null || true
    grep -E " (theia|AndroidRuntime|DEBUG|vulkan) *: " "$out/logcat.txt" | tail -150 | section "App log" || true
    if grep -A 5 "ANR in $app" "$out/logcat.txt" > "$out/anr.txt"; then
        section "Android found the app not responding" < "$out/anr.txt"
        timeout 30 adb root > /dev/null 2>&1 && sleep 3 || true
        timeout 30 adb shell "cat \$(grep -l 'Cmd line: $app' /data/anr/* | tail -1)" 2>/dev/null |
            sed -n '/^"main"/,/^$/p; /^"theia-render"/,/^$/p' | section "What it was doing" || true
    fi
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

# Reads what is on the screen into ui.xml. Fails while the screen keeps changing.
look() {
    adb shell "rm -f /sdcard/ui.xml; uiautomator dump /sdcard/ui.xml" > /dev/null 2>&1 || true
    adb shell cat /sdcard/ui.xml > "$out/ui.xml" 2>/dev/null || true
    # The whole emulator freezes at times, not only the app. Android then asks what to do.
    if frozen=$(grep -o '"[^"]*t responding"' "$out/ui.xml"); then
        echo "::warning title=Emulator::Android says $frozen" >&2
        adb shell input tap $(center Wait)
    fi
    grep -q "</hierarchy>" "$out/ui.xml"
}

# Prints the center of the control with this text, if the last look showed it.
center() {
    python3 - "$out/ui.xml" "$1" <<'PY'
import re, sys
label = re.escape(sys.argv[2])
m = re.search(rf'(?:text|content-desc)="{label}"[^>]*?bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', open(sys.argv[1]).read())
if m:
    x0, y0, x1, y1 = map(int, m.groups())
    print((x0 + x1) // 2, (y0 + y1) // 2)
PY
}

# Prints the seed that the last look showed: the app starts with 4527, and this script adds to it.
seed() { sed -n 's/.*text="\(4527[0-9]*\)".*/\1/p' "$out/ui.xml" | head -1; }

# Waits for the control with this text and prints its center.
locate() {
    for _ in $(seq 12); do
        look || true
        at=$(center "$1")
        [ -n "$at" ] && echo "$at" && return
        sleep 5
    done
    { echo "::error title=Emulator::no \"$1\" on the screen"; shot missing; } >&2
    return 1
}

# Waits until the app has nothing left to draw: for five seconds the engine uses no processor time.
rested() {
    pid=$(adb shell pidof "$app")
    thread=$(adb shell ps -T -p "$pid" | awk '/theia-render/ {print $3}')
    before=
    for _ in $(seq 36); do
        now=$(adb shell "cut -d' ' -f14,15 /proc/$pid/task/$thread/stat" || true)
        [ -n "$now" ] && [ "$now" = "$before" ] && seen+=("rests while nothing moves") && return
        before=$now
        sleep 5
    done
    echo "::warning title=Emulator::the engine is still at work after 3 minutes"
}

tap() {
    spot=$(locate "$1") || return
    adb shell input tap $spot
}

# Taps a control until it has worked, because the emulator drops some taps: until the control with the
# text $2 is on the screen, or without $2 until the tapped one is gone.
press() {
    local round spot
    for round in $(seq 4); do
        # The first tap can have worked while no look came through. So only what the last look showed is tapped again.
        if [ "$round" = 1 ]; then tap "$1" || return; else spot=$(center "$1"); [ -z "$spot" ] || adb shell input tap $spot; fi
        for _ in $(seq 6); do
            sleep 1
            look || continue
            if [ $# -gt 1 ]; then
                [ -n "$(center "$2")" ] && return
            else
                [ -z "$(center "$1")" ] && return
            fi
        done
    done
    { echo "::error title=Emulator::\"$1\" does nothing"; shot stuck; } >&2
    return 1
}

# The phone's own clock, for logged.
now() { adb shell "date '+%m-%d %H:%M:%S.000'"; }

# Waits for a line of the app's own log, for one from now on if $3 is given. Usage: logged PATTERN SECONDS [SINCE]
logged() { timeout "$2" adb logcat -s theia:I -m 1 ${3:+-T "$3"} -e "$1" 2>/dev/null | grep -E "$1"; }

# Taps a control until the app has noted $2. Twice at a time, as those ask for that would cost the run on screen.
# With "once" as $3 a single time, for when nothing would be lost: a second tap would land on the picture then
# and hide the controls.
twice() {
    local since again; since=$(now)
    [ "${3:-}" = once ] && again= || again="; sleep 0.5; input tap"
    for _ in $(seq 4); do
        spot=$(locate "$1") || return
        adb shell "input tap $spot${again:+$again $spot}"
        # Long, because this device is slow: another pair of taps would land on what comes up in the meantime.
        logged "$2" 60 "$since" > /dev/null && return
    done
    { echo "::error title=Emulator::\"$1\" does nothing"; shot stuck; } >&2
    return 1
}

# Presses Home until the app has really left the screen: right after other events the emulator drops the key.
go_home() {
    for _ in $(seq 10); do
        adb shell input keyevent KEYCODE_HOME
        sleep 2
        top=$(adb shell dumpsys activity activities | grep -E "ResumedActivity[:=]" || true)
        case $top in *"$app"*) ;; *) return ;; esac
    done
    { echo "::error title=Emulator::the app does not leave the screen"; shot stuck; } >&2
    return 1
}

# The one line of the notification while a run goes on out of sight, such as "3.2 h simulated. ...".
progress() { adb shell dumpsys notification --noredact | sed -n 's/.*android.text=String (\(.* simulated.*\))/\1/p' | head -1; }

# Waits until the notification shows something else than $1.
moves_on() {
    for _ in $(seq 60); do
        now=$(progress)
        [ -n "$now" ] && [ "$now" != "$1" ] && echo "$now" && return
        sleep 5
    done
    { echo "::error title=Emulator::the background run stands still at \"$1\""; shot stuck; } >&2
    return 1
}

# Waits until nothing of a closed app is left: no process, no notification, no service at work.
ended() {
    for _ in $(seq 12); do
        pid=$(adb shell pidof "$app" || true)
        [ -n "$pid" ] && engine=$(adb shell ps -T -p "$pid" | grep -c theia-render || true) || engine=0
        # Android puts the last service of any app that did not answer in front, and may keep a line about a
        # service that is neither started nor in a process.
        adb shell dumpsys activity services "$app" | sed '/Last ANR service:/,/^$/d' > "$out/services.txt" || true
        service=$(grep -cE "app=ProcessRecord|started=true|startRequested=true|Restarting service|Pending service" "$out/services.txt" || true)
        [ -z "$pid" ] && [ "$service" = 0 ] && [ -z "$(progress)" ] && seen+=("run ends $1") && return
        sleep 5
    done
    echo "::error title=Emulator::the run does not end $1 (process \"$pid\", engine $engine, service $service, notification \"$(progress)\")"
    section "Services" < "$out/services.txt"
    adb logcat -d -s ActivityManager ActivityTaskManager theia | grep -E "theia|issisx" | tail -40 | section "What Android did" || true
    adb logcat -d -b events | grep -E "wm_.*issisx" | tail -40 | section "What the app was told" || true
    shot not-ended
    exit 1
}

# Opens the line of the seed. Up to build 84, which an update may start from, the settings were behind a menu.
show_seed() {
    look || true
    if [ -n "$(center Menu)" ]; then
        press Menu
    elif [ -z "$(center "Random seed")" ]; then
        if [ -z "$(center Seed)" ]; then press More Seed; fi
        press Seed "Random seed"
    fi
}

# Leaves the page of the saved runs.
leave_runs() {
    look || true
    if [ -n "$(center "Close menu")" ]; then press "Close menu"; else press "Close Runs"; fi
}

# Starts the app and opens the saved run in place of the one that was left.
load() {
    adb shell am start -W -n "$activity" > /dev/null
    sleep 15
    press Runs Load
    twice Load 'Loading\(id=[1-9].*: OK'
    locate Resume > /dev/null
}

# The app's number among the recent apps, empty when it is not there.
task() { adb shell am stack list | sed -n "s|.*taskId=\([0-9]*\): $app/.*|\1|p" | head -1; }

# Opens the recent apps straight out of a run.
recent_apps() {
    press Resume
    sleep 10
    adb shell input keyevent KEYCODE_APP_SWITCH
    sleep 8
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

if wants update; then adb install "$(dirname "$apk")/before.apk"; else adb install "$apk"; fi
adb logcat -c
adb shell am start -W -n "$activity" | tee "$out/start.txt"
sleep 15
shot 1-staged
alive "15 s after opening"
seen+=("opened")
rested

# The seed is the one setting that is typed. What comes before the keyboard is up gets lost.
show_seed
for _ in 1 2 3; do
    tap "Random seed"
    sleep 4
    adb shell input keyevent KEYCODE_MOVE_END
    adb shell input text 7
    sleep 2
    shot 1-typing
    adb shell input keyevent KEYCODE_ENTER
    sleep 3
    look || true
    typed=$(seed)  # more than one 7 at the end when the first look came too early
    if [ -n "$typed" ] && [ "$typed" != 4527 ]; then seen+=("typing a seed"); break; fi
done
[ -n "$typed" ] || { locate "Random seed" > /dev/null; typed=$(seed); }
if wants update && { [ -z "$typed" ] || [ "$typed" = 4527 ]; }; then
    echo "::error title=Emulator::no other seed could be typed, so the update would prove nothing about settings"
    exit 1
fi
shot 1-settings
look || true
[ -z "$(center "Close menu")" ] || press "Close menu"

press START
# The first run asks once whether the app may show how far it is while out of sight.
if press Allow; then seen+=("asked for notifications"); fi
sleep 20
press Pause
look || true
[ -z "$(center Menu)" ] || press Menu
press Runs "Save run"
press "Save run" Saved
seen+=("saving")
leave_runs

cover() { adb shell wm size 484x1188; adb shell wm density 210; sleep 10; }

# --- The new build goes over the one before: settings, list and recording must still be there ---
if wants update; then
    version() { adb shell dumpsys package "$app" | sed -n 's/.*versionCode=\([0-9]*\).*/\1/p' | head -1; }
    before=$(version)
    go_home
    adb install -r "$apk"
    after=$(version)
    [ "$after" -gt "$before" ] || { echo "::error title=Emulator::version $after is not above $before"; exit 1; }
    adb shell am start -W -n "$activity" > /dev/null
    sleep 15
    alive "after the update"
    show_seed
    locate "Random seed" > /dev/null
    shot 1-updated
    [ "$(seed)" = "$typed" ] || { echo "::error title=Emulator::the seed was $typed, and after the update it is $(seed)"; exit 1; }
    press Runs Load
    twice Load 'Loading\(id=[1-9].*: OK' once  # the app has just started, there is no run to lose
    locate Resume > /dev/null
    sleep 5
    shot 1-updated-run
    since=$(now)
    press Resume
    # It must go on, not only be shown.
    logged " at [0-9.]+ h: " 90 "$since" > /dev/null || { echo "::error title=Emulator::the saved run does not go on after the update"; exit 1; }
    press Pause
    alive "with a run saved before the update"
    seen+=("update from version $before to $after keeps the settings and the saved run, which goes on")
fi

# --- Closing the app ends the run, and it is there afterward, as is the saved one ---
if wants closing; then
    cover
    press Resume
    go_home
    moves_on "" > /dev/null
    adb shell am stack remove "$(task)"
    ended "when the app is closed from the home screen"

    adb shell am start -W -n "$activity" > /dev/null
    if opened=$(logged "Opened a run" 60); then echo "::notice title=Run from before::${opened##*: }"; else exit 1; fi
    locate Resume > /dev/null
    sleep 5
    shot 2-there-again
    seen+=("a run that was never saved is there again at the next start")
    load
    sleep 5
    shot 2-loaded
    alive "after loading"
    seen+=("loading the saved run after a restart")

    recent_apps
    shot 2-recent-apps
    # The launcher takes a card away by key as well as by touch. On this slow device it may take neither.
    adb shell input keyevent KEYCODE_DEL
    sleep 5
    for ms in 150 300; do
        [ -n "$(task)" ] || break
        look || true
        card=$(center "Theia Impact 3D")
        x=${card%% *}
        adb shell input swipe "${x:-242}" 700 "${x:-242}" 40 $ms
        sleep 5
    done
    if [ -z "$(task)" ]; then
        ended "when the app is swiped away"
        load
        recent_apps
    else
        echo "::warning title=Emulator::the recent apps take no swipe"
    fi
    shot 2-before-removal
    # What the launcher asks Android for in the end. Android holds back most of what follows while the recent apps are open.
    adb shell am stack remove "$(task)"
    ended "when it is taken out of the recent apps"
    shot 2-removed

    load
    # Android may end an app that is out of sight and does nothing. A paused run must be back all the same.
    press Resume
    sleep 5
    press Pause
    since=$(now)
    go_home
    logged "Kept for the next start, ALL: OK" 60 "$since" > /dev/null
    for _ in $(seq 10); do
        adb shell am kill "$app"
        sleep 3
        [ -n "$(adb shell pidof "$app" || true)" ] || break
    done
    [ -z "$(adb shell pidof "$app" || true)" ] || echo "::warning title=Emulator::Android did not end the app"
    adb shell am start -W -n "$activity" > /dev/null
    locate Resume > /dev/null
    sleep 5
    shot 2-back-after-the-end
    seen+=("a paused run is back after Android ended the app")
fi

# --- The impact. The CPU driver takes minutes for what a phone does in seconds ---
if wants impact; then
    adb shell wm size 928x1080
    adb shell wm density 210
    sleep 10

    press Resume
    if logged "Impact at" 780; then
        seen+=("impact")
        sleep 15
        shot 3-impact
    else
        echo "::warning title=Emulator::no impact within 13 minutes"
        shot 3-no-impact
    fi
    alive "around the impact"

    adb shell dumpsys thermalservice | head -60 | section "Heat before" || true
    adb shell cmd thermalservice override-status 3
    sleep 12
    shot 3-hot
    adb shell cmd thermalservice reset
    alive "while hot"
    press Pause

    press Look Velocity
    tap Velocity
    tap Top
    sleep 3
    shot 4-velocity-top
    tap Thermal
    tap Auto
    press "Close Look"
    tap Timeline
    sleep 6
    shot 5-replay
    alive "after replaying and changing the view"
    seen+=("pause, view mode, camera and timeline taps")

    twice "Branch from here" "Branched at"
    sleep 20
    seen+=("branching from the replay")
    shot 6-branched
    alive "after branching"
    press Pause
fi

# --- Half folded, and closed ---
if wants postures; then
    # Android takes the place of the hinge from this setting. It is an upright line in the middle of the
    # standing screen, at the screen's own size, and lies flat across it after the turn.
    adb shell wm size reset
    adb shell wm density reset
    read -r width height < <(adb shell wm size | sed -n 's/.*: \([0-9]*\)x\([0-9]*\).*/\1 \2/p' | head -1)
    echo "Hinge setting so far: $(adb shell settings get global display_features)"
    adb shell "settings put global display_features 'fold-[$((width / 2)),0,$((width / 2)),$height]-half-opened'"
    half=$(posture HALF_OPENED)
    [ -z "$half" ] || adb shell cmd device_state state "$half"
    adb shell settings put system user_rotation 1
    if logged "layout: Tabletop" 40; then seen+=("tabletop layout"); else echo "::warning title=Emulator::no tabletop layout"; fi
    sleep 10
    shot 7-tabletop
    alive "half folded"
    [ -z "$half" ] || adb shell cmd device_state state reset
    adb shell settings delete global display_features
    adb shell settings put system user_rotation 0

    cover
    shot 8-cover
    alive "on the cover screen"
    logged "layout: Cover" 5 && seen+=("cover layout")
fi

# --- A run goes on while the app is out of sight ---
if wants background; then
    press Resume
    go_home
    first=$(moves_on "")
    second=$(moves_on "$first")
    echo "::notice title=Background run::$first, then $second"
    adb shell cmd statusbar expand-notifications
    sleep 3
    shot 9-background
    adb shell dumpsys power | grep -F theia:run | section "Kept awake by" || true
    seen+=("run goes on at the home screen")
    adb shell cmd statusbar collapse

    # Same with the screen off.
    adb shell input keyevent KEYCODE_SLEEP
    dark=$(progress)
    later=$(moves_on "$dark")
    echo "::notice title=Background run, screen off::$dark, then $later"
    seen+=("run goes on with the screen off")
    adb shell input keyevent KEYCODE_WAKEUP
    adb shell wm dismiss-keyguard

    # Android may take the window apart meanwhile; the run and its picture must still be there.
    adb shell settings put global always_finish_activities 1
    adb shell am start -W -n "$activity" > /dev/null
    sleep 10
    [ -z "$(progress)" ] || { echo "::error title=Emulator::the notification stays while the app is on screen"; exit 1; }
    shot 10-back
    alive "after coming back to the run"
    go_home
    first=$(moves_on "")
    moves_on "$first"
    adb shell am start -W -n "$activity" > /dev/null
    sleep 10
    shot 11-new-window
    alive "with a new window"
    locate Pause > /dev/null
    adb shell settings put global always_finish_activities 0
    seen+=("same run in a new window")

    go_home
    moves_on "" > /dev/null
    adb shell cmd statusbar expand-notifications
    sleep 3
    tap Stop
    sleep 5
    [ -z "$(progress)" ] || { echo "::error title=Emulator::Stop does not end the background run"; shot not-stopped; exit 1; }
    adb shell cmd statusbar collapse
    adb shell am start -W -n "$activity" > /dev/null
    locate Resume > /dev/null
    seen+=("Stop in the notification pauses the run")
fi

# --- After a crash the next start must find out where it happened, and the report must reach the clipboard ---
if wants crash; then
    adb shell wm size 928x1080
    sleep 5
    press Resume
    sleep 5
    press Pause
    go_home
    adb shell am start -W -n "$activity" > /dev/null
    adb root > /dev/null
    sleep 5
    adb shell kill -SEGV "$(adb shell pidof "$app")"
    sleep 10
    adb shell am start -W -n "$activity" > /dev/null
    if logged "SIGSEGV .* in " 30; then seen+=("a crash is noted"); else echo "::warning title=Emulator::the crash is not in the notes"; fi
    press Data "Disk, in Moons"
    # It is at the very end of the page.
    adb shell input swipe 120 700 120 200 300
    sleep 2
    adb shell input swipe 120 700 120 200 300
    tap "Copy report"
    logged "Report copied" 30
    seen+=("report copied")
    shot 12-report

    adb shell cat "/data/data/$app/no_backup/notes.txt" | tail -200 | section "The app's own notes" || true
    look || true
    if [ -n "$(center Resume)" ]; then seen+=("the paused run is there again after the crash"); else echo "::warning title=Emulator::the run is gone after the crash"; fi
    press "Close Data"
fi

# --- The phone restarts in the middle of a run ---
if wants restart; then
    look || true
    if [ -n "$(center START)" ]; then press START; else press Resume; fi
    sleep 20
    go_home
    moves_on "" > /dev/null
    adb logcat -d > "$out/logcat-before-restart.txt"
    booted() { [ "$(timeout 10 adb shell getprop sys.boot_completed 2> /dev/null || true)" = 1 ]; }
    adb shell svc power reboot || true  # it takes the connection along
    for _ in $(seq 60); do booted || break; sleep 2; done
    for _ in $(seq 100); do ! booted || break; sleep 3; done
    booted || { echo "::warning title=Emulator::the phone does not come up again"; exit 0; }
    adb shell input keyevent KEYCODE_WAKEUP
    adb shell wm dismiss-keyguard
    sleep 20
    adb shell am start -W -n "$activity" > /dev/null
    if opened=$(logged "Opened a run" 90); then
        seen+=("the run is there again after a restart of the phone: ${opened##*: }")
    else
        echo "::warning title=Emulator::the run is not back after a restart of the phone"
    fi
    shot 13-restarted
    adb root > /dev/null || true  # only for the notes, and a phone that has just come up may refuse
    sleep 5
    adb shell cat "/data/data/$app/no_backup/notes.txt" | tail -40 | section "The app's own notes after the restart" || true
fi
