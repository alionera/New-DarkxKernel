#!/usr/bin/env python3
"""Source-level guards for the overlay smoothness fixes.

These lock in the hot-path performance contracts that caused visible stutter:
no per-frame SurfaceFlinger polling, no shell-out inside the render loop,
deadline-based frame pacing, vsync-locked presentation, throttled /proc scans
and no wasted memory scanning while no feature is enabled.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="replace")


def test_display_info_is_cached_not_polled_per_frame() -> None:
    draw = read("jni/includes/draw/Android_draw/draw.cpp")
    start = draw.index("void screen_config()")
    body = draw[start:draw.index("\n}\n", start)]
    assert "std::chrono::steady_clock::now()" in body
    assert "duration_cast<std::chrono::milliseconds>" in body
    assert "have_good" in body
    assert "< 200" in body
    # A transient failure must not clobber the last known geometry.
    assert "if (!have_good)" in body


def test_wm_size_fallback_is_cached() -> None:
    header = read("jni/includes/native_surface/ANativeWindowCreator.h")
    assert "cached_fallback_w" in header
    assert "cached_fallback_h" in header
    # popen must be guarded by the cache check, not run on every failure.
    popen_at = header.index('popen("/system/bin/wm size"')
    guard_at = header.index("if (cached_fallback_w <= 0 || cached_fallback_h <= 0)")
    assert guard_at < popen_at


def test_vsync_locked_and_deadline_paced() -> None:
    draw = read("jni/includes/draw/Android_draw/draw.cpp")
    assert "eglSwapInterval(display, 1)" in draw
    assert "eglSwapInterval(display, 0)" not in draw

    main = read("jni/src/main.cpp")
    assert "next_frame += std::chrono::microseconds(16667)" in main
    # Old fixed post-frame sleep made the loop render cost + sleep.
    assert "? 16000 : 33000" not in main


def test_pid_scan_is_throttled() -> None:
    memory = read("jni/src/other/memory.hpp")
    assert "last_pid_scan" in memory
    assert "if (std::chrono::duration_cast<std::chrono::milliseconds>(scan_now - last_pid_scan).count() < 500)" in memory


def test_memory_scan_skipped_when_no_feature_is_enabled() -> None:
    main = read("jni/src/main.cpp")
    assert "const bool esp_active = cfg::other::activate_menu && cfg::esp::enable;" in main
    assert "const bool aim_active = cfg::aim::silent || cfg::aim::show_aimline;" in main
    assert "const bool heavy = esp_active || aim_active;" in main
    assert ">= 250;" in main


def test_handshake_salt_contract_untouched() -> None:
    main = read("jni/src/main.cpp")
    assert main.count('oxorany("f1c7d0c2e5849336c2e8a467dfh9d553")') == 2
    assert "Tools::CalcMD5(nonce + salt2)" in main


if __name__ == "__main__":
    import sys

    failed = []
    for name, fn in sorted(list(globals().items())):
        if name.startswith("test_") and callable(fn):
            try:
                fn()
                print(f"PASS {name}")
            except AssertionError as exc:
                failed.append((name, str(exc)))
                print(f"FAIL {name}: {exc}")
    if failed:
        sys.exit(1)
