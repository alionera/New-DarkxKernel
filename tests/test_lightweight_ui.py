#!/usr/bin/env python3
"""Source-level checks for the fixed lightweight UI and multi-ABI build."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="replace")


def test_multi_abi_and_page_size() -> None:
    app = read("jni/Application.mk")
    assert "APP_ABI := armeabi-v7a arm64-v8a x86 x86_64" in app
    assert "APP_PLATFORM := android-21" in app
    assert "IMGUI_IMPL_OPENGL_ES2" in app
    android = read("jni/Android.mk")
    assert "-lGLESv2" in android
    assert "-lGLESv3" not in android
    assert "max-page-size=16384" in android


def test_no_heavy_particle_menu() -> None:
    menu = read("jni/src/ui/menu.cpp")
    forbidden = [
        "CYAN SNOWFALL",
        "FLAME FLICKER",
        "CYAN SPARKLES",
        "CYAN GLOWING BORDER",
        "HOT CYAN FIRE-LIKE OUTER GLOW",
        "for (int i = 0; i < 80",
        "for (int i = 0; i < 150",
        "for (int i = 0; i < 90",
        "for (int i = 0; i < 72",
        "for (int i = 0; i < 38",
    ]
    for token in forbidden:
        assert token not in menu, token


def test_original_features_and_branding_restored() -> None:
    menu = read("jni/src/ui/menu.cpp")
    assert "D I V Y A " in menu
    assert " A L i" in menu
    assert '"ALI"' in menu
    assert '"3.0"' in menu
    assert '"OB55"' in menu
    assert '"@alionera"' in menu
    assert "BOX: NORMAL" in menu
    assert "g_UpdateRequired || g_KeyExpired" in menu
    assert "scr_tgt" in menu and "scr_cur" in menu
    assert "com.openai.gptchat" in read("jni/Android.mk")
    assert "com.openai.gptchat" in read("jni/src/integrity.hpp")
    assert "com.openai.gptchat" in read("jni/src/main.cpp")


def test_widgets_and_popups_working() -> None:
    header = read("jni/src/ui/widgets/widgets.hpp")
    assert "bool checkbox(const char* name, bool* v, float a);" in header
    assert "bool slider(const char* name, float* v, float mn, float mx, float a, const char* fmt = \"%.1f\");" in header
    assert "bool button(const char* name, float a, std::function<void()> on_click = nullptr);" in header
    assert "bool toggle_button(const char* name, bool* v, float a);" in header
    widgets = read("jni/src/ui/widgets/widgets.cpp")
    assert "ColorConvertHSVtoRGB" in widgets
    assert "GetForegroundDrawList" in widgets
    assert "g_cmb_ptr" in widgets


def test_no_obvious_per_frame_string_keys() -> None:
    menu = read("jni/src/ui/menu.cpp")
    widgets = read("jni/src/ui/widgets/widgets.cpp")
    for token in ['std::string("t_")', 'std::string("th_")', 'std::string("tt_")', 'std::string("it_")']:
        assert token not in menu, token
    for token in ['std::string("cb_")', 'std::string("sl_")', 'std::string("btn_")', 'std::string("tog_")']:
        assert token not in widgets, token


def test_low_cpu_and_crash_fixes() -> None:
    data = read("jni/src/game/data.cpp")
    assert "std::this_thread::yield()" not in data
    assert "sleep_for(std::chrono::milliseconds(8))" in data
    assert "ImVec2(x + width, y + cornerLen)" in data
    touch = read("jni/includes/draw/Android_touch/Touch.cpp")
    assert "if (!dir) return false;" in touch
    assert "EV_SYN && event.code == SYN_REPORT" in touch
    assert "apply_to_imgui" in touch
    draw = read("jni/includes/draw/Android_draw/draw.cpp")
    assert "num_config > 0" in draw
    assert "native_window == nullptr" in draw
    assert "#version 100" in draw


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
