# Theia for Android

Native giant-impact simulator: Kotlin and Compose on top of C++20 and Vulkan 1.3.
Needs Android 13 or newer and a GPU with Vulkan 1.3. Made for the Galaxy Z Fold 6.

Steps marked **not tried** follow the tools' documentation but have not been run for this project.

## Get the APK

Every push that touches `android/` builds the app:
[Android workflow runs](https://github.com/IssisX/Theia-sim2/actions/workflows/android.yml).

### Phone, browser only (not tried)

1. Sign in to GitHub in the browser and open the newest green run from the link above.
2. Under **Artifacts**, tap `theia-debug-apk`. It downloads as a zip.
3. In **My Files**, open the zip, extract it, and tap `app-debug.apk`.
4. Allow My Files to install unknown apps when Android asks.

If Samsung **Auto Blocker** stops the install, turn it off under Settings > Security and privacy,
install, and turn it on again.

### Phone, in Termux with `gh` (not tried)

```sh
pkg install gh
termux-setup-storage
gh auth login
run=$(gh run list -R IssisX/Theia-sim2 -w android.yml -s success -L 1 --json databaseId -q '.[0].databaseId')
gh run download "$run" -R IssisX/Theia-sim2 -n theia-debug-apk -D ~/storage/downloads/theia
termux-open ~/storage/downloads/theia/app-debug.apk
```

`gh run download` does not overwrite: delete `~/storage/downloads/theia` before the next one.

### Over ADB (not tried)

From a computer, with USB debugging on:

```sh
adb install -r app-debug.apk
```

From Termux on the phone itself, over wireless debugging:

1. `pkg install android-tools`
2. Settings > Developer options > Wireless debugging: turn it on.
3. Tap **Pair device with pairing code** and keep that dialog visible next to Termux (split screen).
4. `adb pair localhost:PAIRING_PORT`, then type the code. The port is the one in the dialog.
5. `adb connect localhost:PORT`. This port is the one on the main Wireless debugging page, not the pairing port.
6. `adb install -r ~/storage/downloads/theia/app-debug.apk`

### "App not installed" or `INSTALL_FAILED_UPDATE_INCOMPATIBLE`

Debug APKs are signed with a key that Gradle creates on each machine, and every workflow run is a new
machine. Android only updates an app when the signature matches, so uninstall the old Theia first:

```sh
adb uninstall com.issisx.theia
```

or long-press the icon and choose Uninstall. **This deletes the saved runs and settings on the phone.**

The `theia-release-unsigned-apk` artifact cannot be installed until someone signs it. No signing key
belongs in this repository.

## Build on a computer

Needs JDK 17 or newer (the workflow uses 21) and the Android SDK with these packages:

```sh
sdkmanager "platforms;android-36" "ndk;30.0.16248370" "cmake;3.31.5"
cd android
./gradlew assembleDebug        # app/build/outputs/apk/debug/app-debug.apk
./gradlew testDebugUnitTest lintDebug
```

`ANDROID_HOME` must point to the SDK, or `local.properties` must contain `sdk.dir=/path/to/sdk`.
The workflow runs these Gradle tasks on Linux.

The physics, data code and GPU solver also run without Android, on any Vulkan 1.3 driver. On Ubuntu 24.04:

```sh
sudo apt install mesa-vulkan-drivers vulkan-validationlayers libvulkan-dev glslc cmake ninja-build g++
cmake -S android/native-tests -B build/native -G Ninja
cmake --build build/native
ctest --test-dir build/native --output-on-failure
```

## Build in Termux on the phone (not tried)

Google's NDK has no tools that run on an ARM phone. This uses the community rebuild
[lzhiyong/termux-ndk](https://github.com/lzhiyong/termux-ndk), which is the same NDK version, 30.0.16248370, with
ARM tools including `glslc`. It is not an official Google release. Use Termux from
[F-Droid](https://f-droid.org/packages/com.termux/), and plan for several GB of free space.

```sh
pkg update
pkg install git openjdk-21 aapt2 cmake ninja wget unzip xz-utils
export ANDROID_HOME=$HOME/Android/Sdk
export JAVA_HOME=$PREFIX/lib/jvm/java-21-openjdk
mkdir -p $ANDROID_HOME/cmdline-tools $ANDROID_HOME/ndk
```

SDK: download "Command line tools only" for Linux from
<https://developer.android.com/studio#command-line-tools-only>, then:

```sh
unzip ~/storage/downloads/commandlinetools-linux-*.zip -d $ANDROID_HOME/cmdline-tools
mv $ANDROID_HOME/cmdline-tools/cmdline-tools $ANDROID_HOME/cmdline-tools/latest
termux-fix-shebang $ANDROID_HOME/cmdline-tools/latest/bin/*
$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager "platforms;android-36" "build-tools;35.0.0"
```

NDK:

```sh
wget https://github.com/lzhiyong/termux-ndk/releases/download/android-ndk/android-ndk-r30-aarch64.tar.xz
echo "b72c72f94583c5b4e717c82b383fe9daae60fd9fa76f50cc4e51ccc1c2d4c336  android-ndk-r30-aarch64.tar.xz" | sha256sum -c
tar xf android-ndk-r30-aarch64.tar.xz
mv android-ndk-r30 $ANDROID_HOME/ndk/30.0.16248370
```

The checksum is of the file as downloaded on 2026-12-23. The project may replace that file later.

Build:

```sh
mkdir -p ~/.gradle
echo "android.aapt2FromMavenOverride=$PREFIX/bin/aapt2" >> ~/.gradle/gradle.properties
git clone https://github.com/IssisX/Theia-sim2 && cd Theia-sim2/android
printf 'sdk.dir=%s\ncmake.dir=%s\n' "$ANDROID_HOME" "$PREFIX" > local.properties
./gradlew assembleDebug --no-daemon
termux-open app/build/outputs/apk/debug/app-debug.apk
```

If Android kills Termux with "signal 9", keep Termux in the foreground and retry with
`--no-parallel -Dorg.gradle.jvmargs=-Xmx2g`.
