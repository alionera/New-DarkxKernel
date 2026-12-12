#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <cmath>
#include <unistd.h>
#include <vector>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include "imgui.h"
#include "ui/bar.hpp"

#ifndef KEY_VOLUMEDOWN
#define KEY_VOLUMEDOWN 114
#endif
#ifndef KEY_VOLUMEUP
#define KEY_VOLUMEUP 115
#endif
#ifndef ABS_MT_SLOT
#define ABS_MT_SLOT 0x2f
#endif

namespace touch {
    struct input {
        int fd = -1;   // read handle, input thread isi ko poll karta hai
        int wfd = -1;  // write handle, sirf pehli injection par khulta hai
        std::string path;
        bool canBeUsed{false};
        bool isKeyboard{false};
        bool isWritable{false};
        input_absinfo absX{}, absY{};
        float absXMultiplier{0}, absYMultiplier{0};
        bool trackingIDPresent{false};

        input(const char *_path, int32_t _screen_w, int32_t _screen_h) {
            // Read-only open: O_RDWR ek chhota tell hai. Write handle lazily
            // khulta hai, sirf tab jab sach mein inject karna ho.
            path = _path;
            fd = open(_path, O_RDONLY | O_CLOEXEC);
            isWritable = false;
            if (fd == -1) return;

            bool isTouch = ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &absX) != -1 &&
                           ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &absY) != -1 &&
                           absX.maximum > absX.minimum && absY.maximum > absY.minimum;

            unsigned long bitmask[EV_MAX / 8 + 1];
            memset(bitmask, 0, sizeof(bitmask));
            ioctl(fd, EVIOCGBIT(0, sizeof(bitmask)), bitmask);
            bool hasKeys = (bitmask[EV_KEY / (sizeof(unsigned long) * 8)] &
                            (1UL << (EV_KEY % (sizeof(unsigned long) * 8)))) != 0;

            if (isTouch) {
                canBeUsed = true;
                isKeyboard = false;
                input_absinfo absTrackingID{};
                trackingIDPresent = ioctl(fd, EVIOCGABS(ABS_MT_TRACKING_ID), &absTrackingID) != -1 &&
                                    absTrackingID.minimum <= 0 && absTrackingID.maximum > 0;
                calculateMultipliers(_screen_w, _screen_h);
            } else if (hasKeys) {
                canBeUsed = true;
                isKeyboard = true;
            } else {
                ::close(fd);
                fd = -1;
            }
        }

        void close() {
            if (fd != -1) {
                ::close(fd);
                fd = -1;
            }
            if (wfd != -1) {
                ::close(wfd);
                wfd = -1;
            }
        }

        void calculateMultipliers(int32_t _screen_w, int32_t _screen_h) {
            if (isKeyboard) return;
            float rangeX = (float)(absX.maximum - absX.minimum);
            float rangeY = (float)(absY.maximum - absY.minimum);
            if (rangeX <= 0.0f || rangeY <= 0.0f) return;
            float max_r = fmaxf(rangeX, rangeY);
            float min_r = fminf(rangeX, rangeY);
            absXMultiplier = (float)_screen_w / (_screen_w > _screen_h ? max_r : min_r);
            absYMultiplier = (float)_screen_h / (_screen_w > _screen_h ? min_r : max_r);
        }
    };

    static std::atomic<uint8_t> g_orientation{0};
    static std::atomic<bool> g_running{false};
    static std::mutex g_inputs_mutex;
    static std::vector<std::unique_ptr<input>> g_inputs;

    // Thread-safe touch & volume state consumed on the render thread inside drawBegin()
    static std::mutex g_state_mutex;
    static bool g_touch_down = false;
    static bool g_latched_down = false;
    static bool g_latched_up = false;
    static float g_touch_x = 0.0f;
    static float g_touch_y = 0.0f;

    // Every physical volume press bumps this counter. The menu consumes the
    // delta; there is no key-up reconstruction to get out of sync.
    static std::atomic<uint32_t> g_vol_seq{0};
    static std::atomic<uint64_t> g_last_vol_ms{0};
    static std::atomic<uint64_t> g_last_input_ms{0};

    // Idle loop wake-up. The input threads notify this when a new event batch
    // arrives, so the render loop can sleep with zero CPU instead of polling
    // at 30-60fps while the overlay is static.
    static std::mutex g_wait_mutex;
    static std::condition_variable g_wait_cv;

    static uint64_t now_ms() {
        using namespace std::chrono;
        return (uint64_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    }

    static void input_thread(input *_input) {
        input_event events[64]{};
        bool isDown = false;
        int current_slot = 0;
        float x = 0.0f, y = 0.0f;

        while (g_running.load() && _input && _input->fd >= 0) {
            pollfd pfd = {_input->fd, POLLIN, 0};
            int ret = poll(&pfd, 1, 80);
            if (ret <= 0) continue;

            ssize_t bytes = read(_input->fd, events, sizeof(events));
            if (bytes <= 0) {
                if (errno == EAGAIN || errno == EINTR) continue;
                break;
            }
            long count = (long)(bytes / (ssize_t)sizeof(input_event));
            if (count <= 0) continue;

            // Wake the render loop only when there is something to deliver.
            g_wait_cv.notify_all();

            for (long j = 0; j < count; j++) {
                const auto &event = events[j];
                g_last_input_ms.store(now_ms(), std::memory_order_relaxed);

                if (event.type == EV_KEY) {
                    if (!_input->isKeyboard && event.code == BTN_TOUCH) {
                        isDown = (event.value != 0);
                        continue;
                    }
                    if (event.code == KEY_VOLUMEDOWN || event.code == KEY_VOLUMEUP) {
                        if (event.value == 1) {
                            // Several input nodes can report the same physical
                            // key press (touch node + gpio-keys). Count only the
                            // first one within 80ms, otherwise a single press
                            // bumps the sequence twice and the double-press
                            // toggle opens and immediately closes the menu.
                            const uint64_t t = now_ms();
                            uint64_t prev_ms = g_last_vol_ms.load(std::memory_order_relaxed);
                            while (t - prev_ms >= 80) {
                                if (g_last_vol_ms.compare_exchange_weak(
                                        prev_ms, t, std::memory_order_relaxed)) {
                                    g_vol_seq.fetch_add(1, std::memory_order_relaxed);
                                    break;
                                }
                            }
                        }
                    }
                    continue;
                }

                if (_input->isKeyboard) continue;

                if (event.type == EV_ABS) {
                    if (event.code == ABS_MT_SLOT) {
                        current_slot = event.value;
                        continue;
                    }
                    if (current_slot != 0) continue;

                    if (_input->trackingIDPresent && event.code == ABS_MT_TRACKING_ID) {
                        isDown = (event.value != -1);
                        continue;
                    }
                    if (event.code == ABS_MT_POSITION_X) {
                        x = (float)(event.value - _input->absX.minimum);
                        continue;
                    }
                    if (event.code == ABS_MT_POSITION_Y) {
                        y = (float)(event.value - _input->absY.minimum);
                        continue;
                    }
                }

                if (event.type == EV_SYN && event.code == SYN_REPORT) {
                    bool down_now = _input->trackingIDPresent ? isDown : (count > 2);

                    float rangeX = (float)(_input->absX.maximum - _input->absX.minimum);
                    float rangeY = (float)(_input->absY.maximum - _input->absY.minimum);
                    float multX, multY;
                    {
                        std::lock_guard<std::mutex> lk(g_inputs_mutex);
                        multX = _input->absXMultiplier;
                        multY = _input->absYMultiplier;
                    }

                    float outX = 0.0f, outY = 0.0f;
                    uint8_t ori = g_orientation.load();
                    switch (ori) {
                        case 1: outX = y; outY = rangeX - x; break;
                        case 2: outX = rangeX - x; outY = rangeY - y; break;
                        case 3: outX = rangeY - y; outY = x; break;
                        default: outX = x; outY = y; break;
                    }
                    outX *= multX;
                    outY *= multY;

                    std::lock_guard<std::mutex> lk(g_state_mutex);
                    if (down_now && !g_touch_down) {
                        g_latched_down = true;
                    } else if (!down_now && g_touch_down) {
                        g_latched_up = true;
                    }
                    if (down_now) {
                        g_touch_x = outX;
                        g_touch_y = outY;
                    }
                    g_touch_down = down_now;
                }
            }
        }
    }

    // Set while a press+release both arrived between two frames. The next
    // frame reports the press, the frame after reports the release, so a very
    // short tap can never be dropped by ImGui's edge detection.
    static bool g_tap_replay_press = false;

    void apply_to_imgui() {
        if (!ImGui::GetCurrentContext()) return;
        ImGuiIO &io = ImGui::GetIO();

        bool down = false;
        bool l_down = false;
        bool l_up = false;
        float tx = 0.0f, ty = 0.0f;
        {
            std::lock_guard<std::mutex> lk(g_state_mutex);
            down = g_touch_down;
            l_down = g_latched_down;
            l_up = g_latched_up;
            tx = g_touch_x;
            ty = g_touch_y;
            g_latched_down = false;
            g_latched_up = false;
        }

        io.MousePos = ImVec2(tx, ty);

        if (g_tap_replay_press) {
            // Second half of a replayed tap: deliver the release so the
            // button sees a real press -> release pair. If a brand new press
            // already arrived, keep the pointer down instead.
            g_tap_replay_press = false;
            io.MouseDown[0] = l_down || down;
        } else if (l_down && l_up && !down) {
            // Press and release landed in the same frame. Report the press
            // now and hold the release for the next frame instead of
            // collapsing both edges into a single frame (which ImGui drops).
            g_tap_replay_press = true;
            io.MouseDown[0] = true;
        } else {
            io.MouseDown[0] = down;
        }
    }

    uint32_t volume_press_seq() {
        return g_vol_seq.load(std::memory_order_relaxed);
    }

    bool recent_input() {
        const uint64_t last = g_last_input_ms.load(std::memory_order_relaxed);
        if (last == 0) return false;
        return now_ms() - last < 250;
    }

    // Used while the menu is closed: only touches on/near the bottom handle or
    // a volume key need a frame. A finger scrolling the game must not force the
    // overlay to re-render a full-screen transparent surface.
    bool recent_overlay_input(float screen_w, float screen_h) {
        if (screen_w <= 0.0f || screen_h <= 0.0f) return true;
        const uint64_t now = now_ms();
        const uint64_t last = g_last_input_ms.load(std::memory_order_relaxed);
        if (last == 0 || now - last >= 250) return false;

        // Volume keys always belong to the overlay (double press = menu).
        const uint64_t last_vol = g_last_vol_ms.load(std::memory_order_relaxed);
        if (last_vol != 0 && now - last_vol < 250) return true;

        float x, y;
        {
            std::lock_guard<std::mutex> lk(g_state_mutex);
            x = g_touch_x;
            y = g_touch_y;
        }

        // Same geometry as bar.cpp's original handle hit box, plus finger slop.
        const float sc = screen_w / 1920.0f;
        const float bw = 50.0f * sc;
        const float bh = 7.0f;
        const float bar_y = screen_h - bh - 7.0f;
        const float cx = screen_w * 0.5f;
        const float half_w = (bw + 90.0f * sc) * 0.5f + 24.0f;
        const float top = bar_y - 45.0f * sc - 24.0f;
        return fabsf(x - cx) <= half_w && y >= top;
    }

    // Sleep until new input arrives or the timeout expires. The input threads
    // notify the condition variable, so a tap is picked up immediately instead
    // of waiting for the next poll tick.
    void wait_input(int timeout_ms) {
        std::unique_lock<std::mutex> lk(g_wait_mutex);
        const uint64_t last = g_last_input_ms.load(std::memory_order_relaxed);
        if (last != 0 && now_ms() - last < 8) return;
        g_wait_cv.wait_for(lk, std::chrono::milliseconds(timeout_ms), [last] {
            return g_last_input_ms.load(std::memory_order_relaxed) != last;
        });
    }

    // Drop latched edges from taps that were meant for the game, so they cannot
    // fire as clicks on the menu the next time it opens.
    void clear_pending() {
        std::lock_guard<std::mutex> lk(g_state_mutex);
        g_latched_down = false;
        g_latched_up = false;
        g_tap_replay_press = false;
    }

    bool init(int32_t _screen_w, int32_t _screen_h, uint8_t _orientation) {
        g_orientation.store(_orientation);
        g_running.store(true);
        bool result = false;
        const char *path = "/dev/input/";
        DIR *dir = opendir(path);
        if (!dir) return false;

        dirent *ptr;
        bool have_touch = false;
        while ((ptr = readdir(dir))) {
            if (strstr(ptr->d_name, "event")) {
                char event_path[128];
                snprintf(event_path, sizeof(event_path), "%s%s", path, ptr->d_name);
                auto inp = std::make_unique<input>(event_path, _screen_w, _screen_h);
                if (inp->canBeUsed) {
                    // Only ONE touch device may drive the pointer. Phones often
                    // expose a second touch-like node (stylus/touchpad/virtual);
                    // letting both write the shared touch state makes taps land
                    // twice or get swallowed and drags jitter. Keyboards are
                    // still accepted from every node so volume keys keep working.
                    if (!inp->isKeyboard) {
                        if (have_touch) continue;
                        have_touch = true;
                        result = true;
                    }
                    input *raw = inp.get();
                    {
                        std::lock_guard<std::mutex> lk(g_inputs_mutex);
                        g_inputs.push_back(std::move(inp));
                    }
                    std::thread(input_thread, raw).detach();
                }
            }
        }
        closedir(dir);
        return result;
    }

    void update(int32_t _screen_w, int32_t _screen_h, uint8_t _orientation) {
        g_orientation.store(_orientation);
        std::lock_guard<std::mutex> lk(g_inputs_mutex);
        for (auto &inp : g_inputs) {
            if (inp) inp->calculateMultipliers(_screen_w, _screen_h);
        }
    }

    void updateOrientation(uint8_t _orientation) {
        g_orientation.store(_orientation);
    }

    void shutdown() {
        g_running.store(false);
        std::lock_guard<std::mutex> lk(g_inputs_mutex);
        for (auto &inp : g_inputs) {
            if (inp) inp->close();
        }
        g_inputs.clear();
    }

    static int tracking_id = 100;

    static input* find_touch_device() {
        for (auto &inp : g_inputs) {
            if (!inp || inp->isKeyboard) continue;
            if (inp->absXMultiplier <= 0.0f || inp->absYMultiplier <= 0.0f) continue;

            // Pehli injection par ek baar write handle kholo. Read fd ko
            // chhedte nahi, warna poll() wala thread stale fd pe atak jayega.
            if (inp->wfd < 0) {
                inp->wfd = open(inp->path.c_str(), O_WRONLY | O_CLOEXEC);
                if (inp->wfd < 0) inp->wfd = open(inp->path.c_str(), O_RDWR | O_CLOEXEC);
                if (inp->wfd < 0) return nullptr;
            }
            return inp.get();
        }
        return nullptr;
    }

    static void send_event(int fd, uint16_t type, uint16_t code, int32_t value) {
        struct input_event ev{};
        ev.type = type;
        ev.code = code;
        ev.value = value;
        ssize_t unused = write(fd, &ev, sizeof(ev));
        (void)unused;
    }

    void down(float x, float y) {
        std::lock_guard<std::mutex> lk(g_inputs_mutex);
        input *dev = find_touch_device();
        if (!dev) return;
        send_event(dev->wfd, EV_ABS, ABS_MT_TRACKING_ID, tracking_id++);
        send_event(dev->fd, EV_ABS, ABS_MT_POSITION_X, (int)(x / dev->absXMultiplier) + dev->absX.minimum);
        send_event(dev->fd, EV_ABS, ABS_MT_POSITION_Y, (int)(y / dev->absYMultiplier) + dev->absY.minimum);
        send_event(dev->fd, EV_ABS, ABS_MT_TOUCH_MAJOR, 1);
        send_event(dev->fd, EV_SYN, SYN_REPORT, 0);
    }

    void move(float x, float y) {
        std::lock_guard<std::mutex> lk(g_inputs_mutex);
        input *dev = find_touch_device();
        if (!dev) return;
        send_event(dev->fd, EV_ABS, ABS_MT_POSITION_X, (int)(x / dev->absXMultiplier) + dev->absX.minimum);
        send_event(dev->fd, EV_ABS, ABS_MT_POSITION_Y, (int)(y / dev->absYMultiplier) + dev->absY.minimum);
        send_event(dev->fd, EV_SYN, SYN_REPORT, 0);
    }

    void up() {
        std::lock_guard<std::mutex> lk(g_inputs_mutex);
        input *dev = find_touch_device();
        if (!dev) return;
        send_event(dev->fd, EV_ABS, ABS_MT_TRACKING_ID, -1);
        send_event(dev->fd, EV_SYN, SYN_REPORT, 0);
    }
}
