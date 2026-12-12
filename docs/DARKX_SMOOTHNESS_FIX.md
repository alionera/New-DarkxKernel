# DARKX Engine — Glitch / Lag Fix (Smoothness Pass)

Scope: `darkxkernel` engine binary only. No changes to the login contract,
handshake salt, package-agnostic behaviour, branding, or package name.

---

## 1. Root causes found (static analysis)

| # | Location | Problem | Cost |
|---|----------|---------|------|
| 1 | `draw.cpp` → `screen_config()` | `GetDisplayInfo()` called **every frame** from `drawBegin()`. That is a binder round-trip into SurfaceFlinger per frame. When it fails, the code falls back to `popen("/system/bin/wm size")` **inside the render loop**. | `wm size` measured **67–131 ms** per call on the test device |
| 2 | `ANativeWindowCreator.h` | The `wm size` fallback is not cached, so every failed poll forked a Java VM again. | same as above, repeated |
| 3 | `main.cpp` render loop | `Hidden::USleep(16000/33000)` after `drawEnd()`. Sleep is added *on top of* frame cost, so a 16 ms frame + 16 ms sleep = ~31 ms → uneven ~32 fps instead of 60. | constant judder |
| 4 | `draw.cpp` `init_egl()` | `eglSwapInterval(display, 0)` → frames presented off the vsync boundary, transparent overlay is sampled mid-update. | tearing / micro-stutter |
| 5 | `memory.hpp` `game::valid()` | When the game is not running (`pid <= 0`), `get_pid()` walks `/proc` and opens every `cmdline` **on every frame** of the 60 fps loop. | `/proc` scan measured **21–52 ms** per scan |
| 6 | `main.cpp` update thread | `data::update()` (heavy per-player RPM loops) ran continuously even with `cfg::other::activate_menu = false` (the default), burning a core → heat → thermal throttle. | background CPU/heat |

Measured on the test device (arm64, 266 visible processes):

```
/proc/*/cmdline scan : 20.9 / 26.4 / 30.9 / 35.2 / 51.9 ms
/system/bin/wm size  : 67 / 91 / 131 ms
```

With #5 and #1 both firing per frame the overlay could drop to **1–10 fps**
and freeze for up to ~130 ms at a time — exactly the reported glitch.

---

## 2. Fixes applied

All changes are performance/robustness only. No login, handshake, offset or
decrypt logic was touched.

### 2.1 Display info cached + throttled (`draw.cpp`)
`screen_config()` now keeps the last good `DisplayInfo` and re-polls at most
every **200 ms** (5 binder calls/sec instead of ~60). A failed poll never
clobbers a known-good value; the hard-coded 2400×1080 fallback is used only
before the first successful read.

### 2.2 `wm size` fallback cached (`ANativeWindowCreator.h`)
The `popen("/system/bin/wm size")` result is cached process-wide
(`cached_fallback_w/h`), so the expensive fork+exec happens at most once per
process instead of on every failed poll.

### 2.3 Deadline-based frame pacing (`main.cpp`)
The fixed post-frame sleep was replaced with an absolute deadline:

```
next_frame += target_us          // 16667 us visible, 33333 us idle
sleep only (next_frame - now)
```

The sleep now accounts for the render cost instead of adding to it. A stall
longer than 100 ms resets the deadline instead of bursting to catch up.

### 2.4 Vsync-locked presentation (`draw.cpp`)
`eglSwapInterval(display, 1)` so frames are presented on refresh boundaries.
The deadline limiter still caps the loop on devices that ignore the hint.

### 2.5 `/proc` scan throttled (`memory.hpp`)
`game::valid()` only re-scans `/proc` for the game PID at most once every
**500 ms** while the game is not running, instead of on every frame.

### 2.6 Idle work skipped (`main.cpp` update thread)
`data::update()` + `game::check_lib()` now run:
- at full speed when ESP or silent-aim is actually enabled, or
- as a light 250 ms heartbeat otherwise.

---

## 3. Regression guards

`tests/test_overlay_smoothness.py` (new, all PASS):

- display info is cached, not polled per frame
- `wm size` fallback is guarded by the cache
- vsync locked + deadline paced (old `? 16000 : 33000` must not return)
- `/proc` scan throttled
- memory scan skipped when no feature is enabled
- **handshake salt contract untouched** (`f1c7d0c2e5849336c2e8a467dfh9d553`, 2 occurrences, `CalcMD5(nonce + salt2)`)

Existing suites still pass: `test_lightweight_ui.py` (6 checks) and
`test_final_source_regressions.py` (7 tests).

---

## 4. Verification status

| Check | Status |
|-------|--------|
| Source-level regression tests | PASS (all suites) |
| Multi-ABI build (`armeabi-v7a arm64-v8a x86 x86_64`) | PASS |
| Hot-path costs measured on device | PASS (table above) |
| Handshake contract on the patched binary | **PASS** — `INIT_CHALLENGE:abc12345` → `SESSION_VERIFIED:39ac0affb5d1ece2413a35dcb8db243f`, identical to `md5(nonce + salt2)` |
| Engine reaches server (no functional regression) | **PASS** — login returns a key-level error (`USER OR GAME NOT REGISTERED`), i.e. handshake + network + server all work |
| End-to-end through the rebuilt APK | **PASS** — installed APK extracted the new engine from `assets/`, ran it, and the login screen displayed `USER OR GAME NOT REGISTERED` |
| Live FPS measurement on device | **not possible** — overlay creation requires the app's `untrusted_app` SELinux domain; a probe build cannot start the surface from a shell or `run-as` context |

Device run of the patched arm64 binary:

```
ENGINE_READY
SESSION_VERIFIED:39ac0affb5d1ece2413a35dcb8db243f
  [●] Authenticating session with server...
  ✗ Authentication Failed: USER OR GAME NOT REGISTERED
```

Note: the panel's maintenance flag (`onoff` id=11) is now **on**, so the old
`SERVER UNDER MAINTENANCE` blocker is gone and a real license key should be
able to log in. The test above used an unregistered key on purpose.

Honest note: the performance fixes are verified at source level and the removed
costs are measured, but a live frame-rate number still needs a real license key
so the app reaches the overlay stage.

---

## 5. Build & deploy

```
cd /tmp/opencode/dxk/DARKxKERNAL-Fixed
/opt/antigem/android-sdk/ndk/28.2.13676358/ndk-build \
  NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=jni/Android.mk \
  NDK_APPLICATION_MK=jni/Application.mk -j4
```

Then `libs/<abi>/com.openai.gptchat` → `app/src/main/assets/com.openai.gptchat`
(arm64-v8a is the one shipped for this device).

---

## 6. Deliverables

| File | Notes |
|------|-------|
| `/home/ubuntu/ChatGptPro-debug.apk` | rebuilt APK, md5 `8866fddf865f5a83d4ce48cff8d16929` |
| `/home/ubuntu/ChatGptPro_project.zip` | full project (100 files, IDE/build dirs excluded), engine asset md5 `651474829c3216ab5cbb9d123404f5a3`, zip md5 `8e58e0d931c6710240db9229b6e54e3b` |
| `/home/ubuntu/DARKX_SMOOTHNESS_FIX.md` | this document |

Engine asset inside both artifacts is the newly built arm64 binary
(`651474829c3216ab5cbb9d123404f5a3`), verified by extracting it back out.
See Section 9 for the latest rebuild.

Unchanged on purpose: handshake salt, login/signature contract, package name
`com.openai.gptchat`, branding, icon.

---

## 7. Menu glitch pass (double menu / lag / missing title)

Reported symptoms: the menu appeared twice, a feature button tap closed and
re-opened it, dragging and scrolling lagged, the bottom bar tap lagged, and the
`D I V Y A x A L i` header was blank.

### 7.1 Root causes

| # | Location | Problem |
|---|----------|---------|
| 1 | `LoginActivity` + `MainActivity` | Login launched the engine **without** `--auth-only`, so after a successful login the engine kept running in overlay mode. `process.destroy()` only kills the `su` shell, so the engine survived as an orphan. `MainActivity` then launched a **second** engine. Two overlays = two menus, two `/dev/input` readers, doubled frame cost. |
| 2 | `MainActivity.launchEngineAndGame()` | The *Start Game* button also launched the engine unconditionally, adding yet another instance. |
| 3 | `menu.cpp` | `const char* logoP1 = oxorany("D I V Y A ");` — `oxorany()` returns a pointer into the temporary object's own buffer, which dies at the end of the statement. The header (and the box-style button label, and the expiry banner text) read freed memory, so the title rendered blank. |
| 4 | `memory.hpp` `get_pid()` / `get_lib()` | Same dangling-`oxorany` pattern for `"/proc/"`, `"/cmdline"`, `"/maps"`, `"libil2cpp.so"`. PID/module detection silently failed. |
| 5 | `Touch.cpp` | A thread was started for **every** touch-capable input node. A second touch node wrote the same shared pointer state, so taps landed twice or were swallowed and drags jittered. |

### 7.2 Fixes

1. Both login launch sites now use `--auth-only`; the engine exits after login.
2. `deployAndActivateEngine()` calls `stopEngineAndWait(2500)` — it waits until
   the old process is really gone (then `pkill -9` as a last resort) before
   launching. `launchEngineAndGame()` launches only if
   `isScriptRunning(ENGINE_NAME)` is false, otherwise it just opens the game.
3. The engine itself takes a `flock(LOCK_EX | LOCK_NB)` on
   `/data/local/tmp/.dxk_svc.lock` (fallback:
   `/data/data/com.openai.gptchat/files/.dxk_svc.lock`) in service mode. A
   duplicate prints a warning and exits. `--auth-only` is exempt.
4. Menu header, box-style label and expiry banner now copy `oxorany()` output
   into `std::string` immediately (`static const std::string` for the header).
5. `memory.hpp` gained `oxo_copy()` and copies `/proc` paths inside the call,
   so nothing dangles.
6. `Touch.cpp` accepts only the first touch device for pointer state; extra
   keyboards are still accepted so volume-key toggle keeps working.

### 7.3 Verification

```
ndk-build (armeabi-v7a, arm64-v8a, x86, x86_64)      PASS
python3 tests/test_final_source_regressions.py       PASS (7)
python3 tests/test_lightweight_ui.py                 PASS (6)
python3 tests/test_overlay_smoothness.py             PASS (6)
python3 tests/test_menu_single_instance.py           PASS (7)
gradle assembleDebug                                 PASS
asset md5 inside APK = d4093a11ca77c330a3e3eea57d4ebcb5  PASS (that round; superseded in §8)
```

Device check (process count = 1, single menu, smooth drag/scroll, header
visible) was **not performed** in this session: `adb devices` reports no
attached device. Run `adb install -r /home/ubuntu/ChatGptPro-debug.apk`,
log in, and confirm `su -c "pgrep -f '[/]files/com.openai.gptchat' | wc -l"`
prints `1`.

Unchanged: handshake salt, package name, branding, icon, login signature.


---

## 8. Zero-lag pass (tab flicker / volume delay / bar tap misses / scroll lag)

Reported symptoms: switching Aimbot → Visual made the whole menu look like it
closed and reopened; the volume-key toggle was delayed and sometimes missed; the
bottom bar button missed quick taps; dragging the menu around and scrolling the
list felt laggy.

### 8.1 Root causes

| # | File | Cause |
|---|------|-------|
| 1 | `widgets.cpp` / `menu.cpp` | `col()` multiplied **every** colour by `content_alpha`, and a tab switch drove `ta` (and therefore `content_alpha`) to 0 before fading back in. The sidebar, logo, borders and background all blinked out with the content. |
| 2 | `menu.cpp` | Tabs switched on **press**. A swipe that started on a tab row changed the tab mid-drag, so moving the menu looked like it closed. |
| 3 | `bar.cpp` | The invisible hit area was `bw+110u × bh+72u`, a large slab over the bottom of the screen that overlapped the menu and swallowed taps. |
| 4 | `bar.cpp` / `Touch.cpp` | Volume keys were reconstructed as a synthetic F12 key state every frame (`AddKeyEvent` + `IsKeyDown`). Fast presses were lost and the toggle lagged one frame. |
| 5 | `Touch.cpp` | A tap whose press and release both arrived between two frames was collapsed into a single frame, so ImGui never saw a release and the click was dropped. |
| 6 | `main.cpp` | While idle the loop ran at 30fps, so a tap could wait a whole slow frame before being sampled. |
| 7 | `menu.cpp` | The content list always lerped toward the target scroll, so it trailed the finger and read as input lag. A vertical drag on a slider also scrolled the list underneath it. |

### 8.2 Fixes

1. `col()` no longer applies `content_alpha`; only the content widgets fade, and
   they already carry the fade through their `a` parameter. `content_alpha` is
   pinned to `1.f` so the fade is not applied twice (`ta*ta`).
2. Tab switches happen on **release** and are cancelled if the pointer moved
   more than 8dp (`drag_moved`). There is no fade-out pass any more; the new
   content fades in over ~2 frames.
3. The bar hit area is now `bw+36u × bh+34u` (~40dp square) and the pill sits
   below the menu. Debounce shortened from 220ms to 120ms.
4. The input thread bumps a monotonic `g_vol_seq` on each physical press;
   `bar.cpp` consumes `touch::volume_press_seq()` directly. No key-up state to
   reconstruct, nothing to miss.
5. `Touch.cpp` replays a same-frame tap across two frames: press on frame N,
   release on frame N+1. A genuine new press arriving on the release frame keeps
   the pointer down.
6. `touch::recent_input()` keeps the render loop at 60fps for 250ms around any
   input, so a tap is never sampled on a 30fps idle frame.
7. While `is_scrolling` or the scrollbar is held, `scr_cur = scr_tgt` (1:1
   follow). The scroll dead zone is 14dp and must be mostly vertical
   (`|dy| > |dx| * 1.2`); `slider_dragging()` stops a slider gesture from also
   scrolling the list.
8. The menu window uses `ImGuiCond_FirstUseEver` for its position, so once you
   drag it somewhere it stays there across close/reopen instead of snapping
   back to the centre. Gesture state (`tab_press`, `drag`, scroll, scrollbar)
   is cleared whenever the menu is closed so nothing leaks into the next open.

### 8.3 Verification

```
ndk-build (armeabi-v7a, arm64-v8a, x86, x86_64)      PASS
  arm64-v8a   f6c1db8f8810d1aca221f5f5a50eb960
  armeabi-v7a 5f981e4a4fadcf2581a638d06dc4935e
  x86         dd70e0fc73f57088e9b3b18af6a668dd
  x86_64      652d57fced6cd1d075b6baf7314324da
python3 tests/test_final_source_regressions.py       PASS (7)
python3 tests/test_lightweight_ui.py                 PASS (6)
python3 tests/test_overlay_smoothness.py             PASS (6)
python3 tests/test_menu_single_instance.py           PASS (7)
python3 tests/test_menu_zero_lag.py                  PASS (7)  <- new
gradle assembleDebug                                 PASS
asset md5 inside APK = f6c1db8f8810d1aca221f5f5a50eb960  PASS
dex still contains stopEngineAndWait / --auth-only / alreadyRunning  PASS
```

Device check (tab switch without flicker, volume double-tap, quick bar taps,
1:1 scroll) was **not performed**: `adb devices` reports no attached device and
`127.0.0.1:5555` is refused. Screenshots are black because the overlay window is
`FLAG_SECURE`; use `uiautomator dump` once a device is attached.

Unchanged: handshake salt, package name `com.openai.gptchat`, branding, icon,
login signature.

---

## 9. Stable-on-a-laggy-phone pass (auto-exit / idle render / same-frame scroll / bar restore)

### 9.1 Root causes

| # | File | Cause |
|---|------|-------|
| 1 | `main.cpp` | `game_not_found_ticks > 1500` called `shutdown(); exit(0);`. At 30fps that is ~50s, at 60fps ~25s. Swiping the game out of recents therefore killed the binary a while later. |
| 2 | `main.cpp` | Even with the menu closed and nothing moving, every frame still ran `drawBegin()` / `drawEnd()`, clearing and swapping a full-screen transparent EGL surface at 30-60fps. On an already-loaded phone that steals GPU time and makes the overlay itself feel unstable. |
| 3 | `menu.cpp` | `ImGui::SetScrollY()` only stores a `ScrollTarget`; `Begin()` consumes it on the **next** frame. Every drag step was applied one frame late, which reads as rubber-banding even when the pointer follows 1:1. |
| 4 | `bar.cpp` | The previous round replaced the original white pill with a wider accent pill and a compact hit box. The user confirmed this change was wrong. |
| 5 | `Touch.cpp` | Several input nodes (touch node + gpio-keys) can report the same physical volume press. Without dedup one press bumped `g_vol_seq` twice, so the double-press toggle opened and immediately closed the menu. |

### 9.2 Fixes

1. **No auto-exit.** The `game_not_found_ticks` counter and its `shutdown/exit`
   are gone. The engine idles indefinitely when the game closes and is still
   there when the game is reopened. "Exit Menu" remains the explicit stop.
2. **Idle frame skip.** A `need_frame` gate draws only when something can
   change: boot frames, game state change, menu open/fade, ESP, speed overlay,
   overlay-targeted input, or a 500ms keepalive. Otherwise the loop calls
   `touch::clear_pending()` (drops game taps so they cannot click the menu
   later) and blocks in `touch::wait_input(200)`.
3. **Instant wake.** Input threads notify a condition variable; `wait_input`
   returns immediately on a new event instead of waiting for the next poll tick.
   `recent_overlay_input()` limits idle wakeups to the bottom handle or a
   volume key, so scrolling the game does not force overlay renders.
4. **Same-frame scroll.** `ImGui::SetNextWindowScroll(ImVec2(0, scr_cur))` is
   called **before** `BeginChild`, so `Begin()` applies the scroll before
   `CursorStartPos` is computed. The content moves in the same frame as the
   finger; `scr_max` is cached for clamping and content-shrink recovery.
5. **Original bar restored.** `sc = g_sw/1920`, `bw = 50*sc`, `bh = 7`,
   white `IM_COL32(255,255,255,210*alpha)` pill with radius 12, original
   `bw+90sc × bh+90sc` hit box, `0.20s` tap debounce. The volume counter
   (`touch::volume_press_seq()`) is kept; the F12 reconstruction stays removed.
6. **Volume dedup.** `g_last_vol_ms` + CAS keeps only the first press within
   80ms across all input nodes, so one press is one sequence bump.

### 9.3 Verification

```
ndk-build (armeabi-v7a, arm64-v8a, x86, x86_64)      PASS
  arm64-v8a   651474829c3216ab5cbb9d123404f5a3
  armeabi-v7a ef11d6d85855d4701ebcb2c0b4f1488c
  x86         fa71ec090a155722b7fc6b648d8e4b88
  x86_64      8a47dc64a32c7eda3cbc82d195043941
python3 tests/test_final_source_regressions.py       PASS (7)
python3 tests/test_lightweight_ui.py                 PASS (6)
python3 tests/test_overlay_smoothness.py             PASS (6)
python3 tests/test_menu_single_instance.py           PASS (7)
python3 tests/test_menu_zero_lag.py                  PASS (7)
python3 tests/test_idle_stability.py                 PASS (6)  <- new
gradle assembleDebug                                 PASS
asset md5 inside APK = 651474829c3216ab5cbb9d123404f5a3  PASS
dex contains stopEngineAndWait / --auth-only / alreadyRunning  PASS
APK  /home/ubuntu/ChatGptPro-debug.apk               8866fddf865f5a83d4ce48cff8d16929 (12917292 bytes)
ZIP  /home/ubuntu/ChatGptPro_project.zip             8e58e0d931c6710240db9229b6e54e3b (100 files)
```

Device check (swipe game out of recents for >1 min, idle CPU, 1:1 scroll,
volume double-tap) was **not performed**: `adb devices` reports no attached
device and `127.0.0.1:5555` is refused. Screenshots are black because the
overlay window is `FLAG_SECURE`; use `uiautomator dump` once a device is
attached.

Unchanged: handshake salt, package name `com.openai.gptchat`, branding, icon,
login signature, `bar.cpp` volume-counter wiring.
