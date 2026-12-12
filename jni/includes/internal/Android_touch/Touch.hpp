#pragma once
#include <cstdint>

namespace touch {
    bool init(int32_t _screen_w, int32_t _screen_h, uint8_t _orientation);
    void update(int32_t _screen_w, int32_t _screen_h, uint8_t _orientation);
    void updateOrientation(uint8_t _orientation);
    void apply_to_imgui();
    void shutdown();

    // Monotonic counter, incremented once per physical volume-key press.
    // The UI consumes this directly instead of rebuilding an F12 key state
    // frame by frame (which lost fast double taps and added latency).
    uint32_t volume_press_seq();

    // True if any touch/key event arrived recently. Used to keep the render
    // loop at 60fps for a moment around input so taps never land in a 30fps
    // idle frame.
    bool recent_input();

    // True when recent input targets the overlay itself (bottom handle or a
    // volume key). Touches meant for the game return false so an idle overlay
    // can skip rendering entirely.
    bool recent_overlay_input(float screen_w, float screen_h);

    // Sleep until input arrives or the timeout expires.
    void wait_input(int timeout_ms);

    // Forget latched press/release edges that were meant for the game.
    void clear_pending();

    void move(float x, float y);
    void down(float x, float y);
    void up();
}
