#!/usr/bin/env python3
"""Guards for the "menu is doubled / lags / title missing" fix.

Root causes locked in here:
  1. Two overlay engines could run at once -> two menus, two /dev/input
     readers, doubled frame cost. The app now auths with --auth-only, stops a
     stale engine before deploying, and the engine itself holds an flock.
  2. oxorany() returns a pointer into a temporary buffer. Storing that pointer
     in a variable and reading it later is a dangling read; it blanked the
     "D I V Y A x A L i" header and silently broke /proc PID scanning.
  3. Every touch-capable /dev/input node used to drive the shared pointer
     state, so a second touch node made taps land twice or get swallowed.
"""
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

APP_SRC = Path(os.environ.get(
    "DARKX_APP_SRC",
    "/tmp/opencode/pkgwork/System Update/System Update/System Update/app/src/main/java/com/openai/gptchat",
))


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="replace")


def test_login_engine_is_auth_only() -> None:
    if not (APP_SRC / "LoginActivity.java").exists():
        return
    text = (APP_SRC / "LoginActivity.java").read_text(encoding="utf-8", errors="replace")
    # Every root launch from the login screen must exit after auth, never
    # leave a second overlay engine behind.
    assert text.count('fullPath + " --auth-only\\n"') == 2
    # The launch line itself must never be a bare path (the chmod line keeps
    # its own "\n", so match the exact launch-line shape instead).
    assert 'fullPath + "\\n";' not in text


def test_main_activity_stops_stale_engine_before_deploy() -> None:
    if not (APP_SRC / "MainActivity.java").exists():
        return
    text = (APP_SRC / "MainActivity.java").read_text(encoding="utf-8", errors="replace")
    deploy = text.index("private void deployAndActivateEngine()")
    body = text[deploy:deploy + 900]
    assert "stopEngineAndWait(2500);" in body
    assert body.index("stopEngineAndWait(2500);") < body.index("copyAsset")
    # The waiter must confirm the process is gone before the new launch, or the
    # engine's flock would make the fresh instance exit immediately.
    helper = text[text.index("private void stopEngineAndWait("):]
    assert "isScriptRunning(ENGINE_NAME)" in helper
    assert "pkill -9" in helper


def test_start_game_does_not_spawn_second_engine() -> None:
    if not (APP_SRC / "MainActivity.java").exists():
        return
    text = (APP_SRC / "MainActivity.java").read_text(encoding="utf-8", errors="replace")
    start = text.index("private void launchEngineAndGame()")
    body = text[start:text.index("private void launchGameApp()", start)]
    assert "boolean alreadyRunning = ShellUtils.isScriptRunning(ENGINE_NAME);" in body
    # The nohup launch must sit behind the alreadyRunning check.
    assert body.index("if (!alreadyRunning)") < body.index("nohup ")


def test_engine_holds_single_instance_lock() -> None:
    main = read("jni/src/main.cpp")
    assert "#include <sys/file.h>" in main
    assert "flock(instance_lock_fd, LOCK_EX | LOCK_NB)" in main
    # Auth-only runs must stay exempt: they never draw an overlay.
    lock_at = main.index("flock(instance_lock_fd, LOCK_EX | LOCK_NB)")
    guard_at = main.index("if (!auth_only) {", main.index("bool handshake_logged_in"))
    assert guard_at < lock_at


def test_no_dangling_oxorany_pointer_in_menu() -> None:
    menu = read("jni/src/ui/menu.cpp")
    assert "const char* logoP1 = oxorany(" not in menu
    assert "const char* logoX  = oxorany(" not in menu
    assert "const char* logoP2 = oxorany(" not in menu
    assert "const char* style_name = oxorany(" not in menu
    # Header text must be copied out of the temporary buffer and drawn.
    assert 'static const std::string logoP1 = oxorany("D I V Y A ");' in menu
    assert "logoP1.c_str()" in menu
    assert "logoP2.c_str()" in menu


def test_no_dangling_oxorany_pointer_in_memory_scan() -> None:
    memory = read("jni/src/other/memory.hpp")
    for bad in (
        'const char* ps_ = oxorany("/proc/")',
        'const char* cs = oxorany("/cmdline")',
        'const char* ms = oxorany("/maps")',
        'const char* lu = oxorany("libil2cpp.so")',
    ):
        assert bad not in memory, bad
    assert "oxo_copy(" in memory


def test_only_one_touch_device_drives_pointer() -> None:
    touch = read("jni/includes/draw/Android_touch/Touch.cpp")
    assert "bool have_touch = false;" in touch
    assert "if (have_touch) continue;" in touch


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
