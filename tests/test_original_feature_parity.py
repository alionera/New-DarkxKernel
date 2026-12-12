#!/usr/bin/env python3
"""Guards that the original DARKxKERNAL feature logic survived the rework.

The menu/widgets were redesigned, but the ESP renderer must still behave like
the original: glow layers on boxes, lines and bones, plus the dotted
`line_style == 1` mode. Those three knobs are read straight from cfg.hpp, so a
dropped reference means a silent visual regression with no UI toggle to notice
it.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="replace")


def test_box_glow_layer_is_drawn() -> None:
    data = read("jni/src/game/data.cpp")
    assert "cfg::esp::box_glow_intensity" in data
    assert "highlightCol" in data
    # The sharpened helper draws glow first, then the crisp line on top.
    assert "draw_rect_sharpened" in data
    assert "thick + 1.0f" in data


def test_line_glow_and_dotted_style_are_drawn() -> None:
    data = read("jni/src/game/data.cpp")
    assert "cfg::esp::line_glow_intensity" in data
    assert "cfg::esp::line_style == 1" in data
    # Dotted mode still needs a guard against a zero-length line.
    assert "if (len > 0.f)" in data
    assert "AddCircleFilled" in data


def test_bone_lines_keep_the_glow_layer() -> None:
    data = read("jni/src/game/data.cpp")
    bone = data[data.index("DrawSafeBoneLine"):]
    bone = bone[:bone.index("DrawOutlinedText")]
    assert "cfg::esp::line_glow_intensity" in bone
    assert "thick + 1.0f" in bone


def test_every_box_style_still_draws() -> None:
    data = read("jni/src/game/data.cpp")
    box = data[data.index("DrawAdvancedBox"):]
    box = box[:box.index("DrawAdvancedHealthBar")]
    for style in ("case 0:", "case 1:", "case 2:", "case 3:", "case 4:", "case 6:", "case 8:"):
        assert style in box, f"box style {style} lost"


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
