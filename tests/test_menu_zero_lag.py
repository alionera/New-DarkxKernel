#!/usr/bin/env python3
"""Guards for the "menu feels laggy / closes and reopens" fix round.

Root causes locked in here:
  1. A tab switch faded `ta` to 0 AND col() multiplied every chrome colour by
     content_alpha, so the whole menu (sidebar, logo, border) blinked out and
     back in on every tab change. The menu now switches on release and only
     fades the new content in.
  2. The bar's handle geometry/hit box is restored to the original design;
     the compact slab from the previous round was a regression.
  3. Volume keys were reconstructed as a synthetic F12 key state every frame,
     which lost fast presses and added a frame of latency. The input thread now
     bumps a monotonic counter that the UI consumes directly.
  4. A tap whose press+release landed inside one frame was collapsed into a
     single frame, so ImGui never saw a release and the click was dropped.
  5. The idle render loop now blocks on input instead of re-rendering a static
     transparent surface every 16-33ms.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="replace")


def test_col_no_longer_applies_content_alpha() -> None:
    widgets = read("jni/src/ui/widgets/widgets.cpp")
    start = widgets.index("ImU32 col(const ImVec4& c, float a)")
    body = widgets[start:widgets.index("\n    }", start)]
    assert "a * content_alpha" not in body, "col() must not dim chrome during a tab fade"
    assert "ImClamp(a, 0.f, 1.f)" in body


def test_tab_switch_never_fades_out() -> None:
    menu = read("jni/src/ui/menu.cpp")
    assert "tsw" not in menu, "the fade-to-zero tab transition must stay removed"
    assert "ta = lrp(ta, 1.f" in menu
    # Switch happens on release so a swipe that starts on a tab cannot switch.
    assert "tab_press = i;" in menu
    assert "ImGui::IsMouseReleased(0)" in menu
    assert "drag_moved" in menu
    # content_alpha is pinned to 1 so the fade is not applied twice.
    assert "content_alpha = 1.f;" in menu


def test_bar_uses_original_handle_geometry() -> None:
    bar = read("jni/src/ui/bar.cpp")
    # The compact slab was a regression: the user wants the original handle
    # back, so the original white pill and hit box are locked in here.
    assert "float sc = g_sw / 1920.f;" in bar
    assert "float bw = 50.f * sc;" in bar
    assert "float bh = 7.f;" in bar
    assert "bw + 90.f * sc" in bar
    assert "bh + 90.f * sc" in bar
    assert "45.f * sc" in bar
    assert "ct - lt >= 0.20f" in bar
    assert "IM_COL32(255, 255, 255, alpha_val), 12.f" in bar
    assert "bw + 36.f * u" not in bar


def test_bar_uses_volume_press_counter() -> None:
    bar = read("jni/src/ui/bar.cpp")
    assert "touch::volume_press_seq()" in bar
    assert "ImGuiKey_F12" not in bar, "volume keys must not be rebuilt as F12 state"


def test_touch_exposes_volume_counter_and_recent_input() -> None:
    touch = read("jni/includes/draw/Android_touch/Touch.cpp")
    header = read("jni/includes/internal/Android_touch/Touch.hpp")
    assert "uint32_t volume_press_seq();" in header
    assert "bool recent_input();" in header
    assert "uint32_t volume_press_seq()" in touch
    assert "bool recent_input()" in touch
    assert "g_vol_seq.fetch_add(1" in touch


def test_short_tap_is_replayed_across_two_frames() -> None:
    touch = read("jni/includes/draw/Android_touch/Touch.cpp")
    assert "g_tap_replay_press" in touch
    assert "l_down && l_up && !down" in touch


def test_idle_loop_sleeps_and_wakes_on_input() -> None:
    main = read("jni/src/main.cpp")
    # Idle frames are skipped entirely instead of swapping a transparent
    # full-screen surface; the loop blocks on input and wakes immediately.
    assert "need_frame" in main
    assert "touch::recent_overlay_input(g_sw, g_sh)" in main
    assert "touch::wait_input(200)" in main
    assert "touch::clear_pending()" in main
    assert "16667" in main


if __name__ == "__main__":
    failed = []
    for name, fn in sorted(list(globals().items())):
        if name.startswith("test_") and callable(fn):
            try:
                fn()
                print(f"PASS {name}")
            except AssertionError as exc:
                failed.append(name)
                print(f"FAIL {name}: {exc}")
    raise SystemExit(1 if failed else 0)
