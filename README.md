# DARKxKERNAL-Fixed — Engine Source

Native overlay engine (C++ / ImGui / EGL) used by the `com.openai.gptchat`
Android loader.

## Layout

```
jni/                 native sources + Android.mk + Application.mk
jni/src/main.cpp     entry point, render/input loop, heartbeat
jni/src/ui/          menu, bar, theme, widgets
jni/src/game/        ESP, aim, entity cache, offsets
jni/includes/        draw + touch (EGL input), internal headers
libs/<abi>/          prebuilt engine binaries (4 ABIs)
tests/               static regression guards (python3, no deps)
compile.sh           convenience ndk-build wrapper
```

## Build

```bash
NDK=/path/to/android-ndk-r28
$NDK/ndk-build NDK_PROJECT_PATH=. \
  APP_BUILD_SCRIPT=jni/Android.mk \
  NDK_APPLICATION_MK=jni/Application.mk -j4
```

Output: `libs/<abi>/com.openai.gptchat`.

Use `-j4`, not `-j8`: the OpenSSL/curl amalgamation is memory hungry and
`-j8` gets OOM-killed on a small build box.

## Tests

```bash
for t in tests/test_*.py; do python3 "$t" || exit 1; done
```

The tests are static source guards, not device tests. They lock in the fixes
for: auto-exit removal, idle frame skip, same-frame scroll, volume dedup,
original bar geometry, original ESP glow/line-style parity, single instance,
and the login/handshake contract.

## ABI notes

| ABI | Shipped in APK | Notes |
|-----|----------------|-------|
| arm64-v8a | yes | all modern phones; Free Fire MAX is arm64-only |
| armeabi-v7a | yes | 32-bit fallback for older ARM devices |
| x86 | no | emulator build, kept here for reference |
| x86_64 | no | emulator build, kept here for reference |

The Android loader picks the matching asset at runtime from
`Build.SUPPORTED_ABIS` (`ShellUtils.engineAssetPath()`).

## Behaviour notes

- The engine no longer exits when the game disappears from recents. It idles
  until "Exit Menu" is pressed.
- Idle frames are skipped entirely; the loop blocks on input and wakes on a
  real touch/volume event.
- The license heartbeat is unchanged from the original build: three failed
  heartbeats (~6 min) while logged in still trigger the original wipe/exit.
