#!/usr/bin/env python3
"""Guards for the "stable on a laggy phone" round.

Root causes locked in here:
  1. The engine exited by itself ~25-50 s after the game left recents
     (`game_not_found_ticks > 1500` -> shutdown + exit). The overlay now idles
     forever and only "Exit Menu" stops it.
  2. While idle the loop still cleared + swapped a full-screen transparent EGL
     surface 30-60 times a second. It now skips the frame entirely and blocks
     in touch::wait_input() until a real event arrives.
  3. Scroll lagged one frame because SetScrollY() only stores a ScrollTarget
     that Begin() consumes on the NEXT frame. The child now gets
     SetNextWindowScroll() before BeginChild(), so the content moves in the
     same frame as the finger.
  4. Several input nodes can report the same volume press; without dedup one
     press bumped the sequence twice and the double-press toggle opened and
     closed the menu instantly.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="replace")


def test_engine_never_auto_exits_when_game_closes() -> None:
    main = read("jni/src/main.cpp")
    assert "game_not_found_ticks" not in main, "auto-exit tick counter must stay removed"
    assert "shutdown();\n                exit(0);" not in main
    assert "explicit way to stop it" in main


def test_idle_frames_are_skipped_entirely() -> None:
    main = read("jni/src/main.cpp")
    assert "const bool need_frame" in main
    assert "if (need_frame) {" in main
    assert "touch::wait_input(200)" in main
    assert "touch::clear_pending()" in main
    # drawBegin/drawEnd only inside the gated branch.
    gated = main[main.index("if (need_frame) {"):]
    assert "drawBegin();" in gated
    assert "drawEnd();" in gated


def test_overlay_input_is_scoped_to_handle_and_volume() -> None:
    main = read("jni/src/main.cpp")
    touch = read("jni/includes/draw/Android_touch/Touch.cpp")
    header = read("jni/includes/internal/Android_touch/Touch.hpp")
    assert "touch::recent_overlay_input(g_sw, g_sh)" in main
    assert "bool recent_overlay_input(float screen_w, float screen_h);" in header
    assert "bool recent_overlay_input(float screen_w, float screen_h)" in touch
    assert "g_last_vol_ms" in touch
    assert "wait_input(int timeout_ms);" in header
    assert "void wait_input(int timeout_ms)" in touch
    assert "clear_pending();" in header
    assert "void clear_pending()" in touch


def test_scroll_is_applied_in_the_same_frame() -> None:
    menu = read("jni/src/ui/menu.cpp")
    assert "ImGui::SetNextWindowScroll(ImVec2(0.f, scr_cur));" in menu
    assert "ImGui::SetScrollY(scr_cur);" not in menu, "SetScrollY defers by one frame"
    # The next-scroll call must come before the child is begun.
    assert menu.index("SetNextWindowScroll") < menu.index('BeginChild(oxorany("##c")')
    assert "scr_max" in menu


def test_volume_press_is_deduplicated_across_input_nodes() -> None:
    touch = read("jni/includes/draw/Android_touch/Touch.cpp")
    assert "g_last_vol_ms" in touch
    assert "t - prev_ms >= 80" in touch
    assert "compare_exchange_weak" in touch


def test_bar_is_back_to_the_original_white_pill() -> None:
    bar = read("jni/src/ui/bar.cpp")
    assert "float sc = g_sw / 1920.f;" in bar
    assert "IM_COL32(255, 255, 255, alpha_val), 12.f" in bar
    assert "210.f * g_game_alpha" in bar
    assert "ct - lt >= 0.20f" in bar
    assert "ImGuiKey_F12" not in bar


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
