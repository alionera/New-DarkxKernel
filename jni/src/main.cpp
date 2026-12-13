#include "Android_draw/draw.h"
#include "ui/theme/theme.hpp"
#include "ui/menu.hpp"
#include "ui/bar.hpp"
#include "other/memory.hpp"
#include "protect/oxorany.h"
#include "protect/oxorany_include.h"
#include "game/data.hpp"
#include "external/json.hpp"  
#include "Login/Jni_Stuff.h" 
#include "integrity.hpp"
#include "protect/SymbolHider.hpp"
#include "protect/AdvancedProtect.hpp"
#include "Tools.h"
#include "ui/cfg.hpp"
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <thread>
#include <fstream> 
#include <iostream>
#include <string>
#include <cstring>

using json = nlohmann::json;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-security"

// --- Modern 24-bit RGB Color Palette & UI Macros ---
#define COLOR_PRIMARY   "\033[38;2;138;43;226m"  // Electric Violet
#define COLOR_ACCENT    "\033[38;2;0;255;204m"    // Cyan Neon
#define COLOR_SUCCESS   "\033[38;2;46;204;113m"   // Mint Green
#define COLOR_ERROR     "\033[38;2;231;76;60m"    // Soft Red
#define COLOR_WARN      "\033[38;2;241;196;15m"   // Amber Yellow
#define COLOR_MUTED     "\033[38;2;127;140;141m"  // Slate Gray
#define COLOR_RESET     "\033[0m"
#define BOLD            "\033[1m"

// Status Badges & Icons
#define ICON_INFO    COLOR_ACCENT  "ℹ " COLOR_RESET
#define ICON_SUCCESS COLOR_SUCCESS "✓ " COLOR_RESET
#define ICON_ERROR   COLOR_ERROR   "✗ " COLOR_RESET
#define ICON_WARN    COLOR_WARN    "⚠ " COLOR_RESET

std::string EXP = "";
std::string g_UserKey = "";
std::string g_Seller = "";
bool bValid = false;

char g_auth_key[128] = {0};
char g_auth_expiry[128] = {0};
char g_auth_seller[128] = {0}; 
bool g_UpdateRequired = false;
bool g_KeyExpired = false;
time_t g_expiry_timestamp = 0;

// Dummy variables to satisfy Jni_Stuff.h references
std::string g_encrypted_offsets_json;
time_t g_server_timestamp = 0;

// --- LOADER HANDSHAKE LOGIC ---
bool perform_handshake() {
    // 1. Tell loader we are ready
    printf("%s\n", (const char*)oxorany("ENGINE_READY"));
    fflush(stdout);

    char challenge[256];
    if (fgets(challenge, sizeof(challenge), stdin)) {
        std::string line(challenge);
        std::string tag = oxorany("INIT_CHALLENGE:"); if (line.find(tag) != std::string::npos) {
            std::string nonce = line.substr(tag.length());
            nonce.erase(nonce.find_last_not_of(" \n\r\t") + 1);

            // Multi-salt support for universal APK compatibility
            std::string salt1 = oxorany("KEBLU_VIP_ULTRA_STEALTH_SALT_999");
            std::string salt2 = oxorany("f1c7d0c2e5849336c2e8a467dfh9d553");
            std::string salt3 = oxorany("f1c7d0a2e5849b36c2e8a1074bf9d5e3");
            std::string response = Tools::CalcMD5(nonce + salt2);

            printf("%s%s\n", (const char*)oxorany("SESSION_VERIFIED:"), response.c_str());
            fflush(stdout);
            return true;
        }
    }
    return false;
}

void print_simple_banner() {
    printf((const char*)oxorany("\033[2J\033[H")); // Clear screen using ANSI escape code instead of system("clear")
    printf((const char*)oxorany("\n"));
    printf((const char*)oxorany("%s"), (const char*)oxorany(COLOR_PRIMARY));
    printf((const char*)oxorany("  ╭─────────────────────────────────────────────────────────╮\n"));
    printf((const char*)oxorany("  │                                                         │\n"));
    printf((const char*)oxorany("  │    " BOLD COLOR_ACCENT "D I V Y A   x   A L i" COLOR_RESET COLOR_PRIMARY "                          │\n"));
    printf((const char*)oxorany("  │    " COLOR_MUTED "System Authentication & Loader" COLOR_PRIMARY "               │\n"));
    printf((const char*)oxorany("  │                                                         │\n"));
    printf((const char*)oxorany("  ╰─────────────────────────────────────────────────────────╯\n"));
    printf((const char*)oxorany("%s\n"), (const char*)oxorany(COLOR_RESET));
    fflush(stdout);
}

static void print_status(const char* status, const char* color = COLOR_ACCENT) {
    printf((const char*)oxorany("  %s[●]%s %s%s%s\n"), (const char*)oxorany(COLOR_MUTED), (const char*)oxorany(COLOR_RESET), color, status, (const char*)oxorany(COLOR_RESET));
    fflush(stdout);
}

static std::string get_hidden_path(const char* seed) {
    char serial[128] = {0};
    Hidden::SystemPropertyGet(oxorany("ro.serialno"), serial);
    std::string s = serial;
    if (s.empty()) s = oxorany("global_fallback");

    unsigned int hash = 0x811C9DC5;
    for (char c : s + seed) {
        hash ^= (unsigned char)c;
        hash *= 0x01000193;
    }

    char buf[64];
    snprintf(buf, sizeof(buf), oxorany("/data/local/tmp/.system_%08X_data"), hash);
    return std::string(buf);
}

static std::string get_hwid() {
    std::string hwid_path = get_hidden_path(oxorany("hwid_v3"));
    int fd = Safe::openat(-100, hwid_path.c_str(), O_RDONLY, 0);
    if (fd >= 0) {
        char buf[128] = {0};
        ssize_t n = Safe::read(fd, buf, sizeof(buf) - 1);
        Safe::close(fd);
        if (n > 0) {
            std::string hwid(buf);
            hwid.erase(hwid.find_last_not_of(" \n\r\t") + 1);
            if (!hwid.empty()) return hwid;
        }
    }

    char buffer[128] = {0};
    // Note: Using __system_property_get is safer than popen for android_id
    Hidden::SystemPropertyGet(oxorany("ro.serialno"), buffer);
    std::string hwid = buffer;
    if (hwid.empty() || hwid == "null") {
        Hidden::SystemPropertyGet(oxorany("ro.build.display.id"), buffer);
        hwid = buffer;
    }
    
    if (hwid.empty()) hwid = oxorany("unknown_device");
    
    unsigned long hash = 5381;
    for (char c : hwid) hash = ((hash << 5) + hash) + (unsigned char)c;
    char final_hwid[32]; snprintf(final_hwid, sizeof(final_hwid), oxorany("%08lX"), hash);
    
    int wfd = Safe::openat(-100, hwid_path.c_str(), O_WRONLY | O_CREAT, 0666);
    if (wfd >= 0) {
        char hbuf[64];
        int len = snprintf(hbuf, sizeof(hbuf), "%s", final_hwid);
        Safe::syscall6(__NR_write, wfd, (long)hbuf, len, 0, 0, 0);
        Safe::close(wfd);
    }
    
    return std::string(final_hwid);
}

static pid_t g_LoaderPid = 0;

static bool verify_loader_process(pid_t pid) {
    if (pid <= 1) return false;
    char cmd_path[64];
    snprintf(cmd_path, sizeof(cmd_path), oxorany("/proc/%d/cmdline"), (int)pid);
    FILE* fc = fopen(cmd_path, "r");
    if (!fc) return false;
    char cmdline[256] = {0};
    size_t n = fread(cmdline, 1, sizeof(cmdline) - 1, fc);
    fclose(fc);
    if (n > 0 && strstr(cmdline, oxorany("com.sys.log.service")) != nullptr) {
        return true;
    }
    return false;
}

static bool check_ancestor_loader() {
    pid_t current = getpid();
    for (int depth = 0; depth < 8; depth++) {
        char stat_path[64];
        snprintf(stat_path, sizeof(stat_path), oxorany("/proc/%d/stat"), (int)current);
        FILE* f = fopen(stat_path, "r");
        if (!f) break;
        int pid = 0, ppid = 0;
        char comm[256] = {0};
        char state = 0;
        if (fscanf(f, "%d %s %c %d", &pid, comm, &state, &ppid) != 4) {
            fclose(f);
            break;
        }
        fclose(f);
        if (ppid <= 1) break;

        char cmd_path[64];
        snprintf(cmd_path, sizeof(cmd_path), oxorany("/proc/%d/cmdline"), ppid);
        FILE* fc = fopen(cmd_path, "r");
        if (fc) {
            char cmdline[256] = {0};
            size_t n = fread(cmdline, 1, sizeof(cmdline) - 1, fc);
            fclose(fc);
            if (n > 0 && strstr(cmdline, oxorany("com.sys.log.service")) != nullptr) {
                return true;
            }
        }
        current = ppid;
    }
    return false;
}

bool perform_login(const std::string& key) {
    if (check_vpn() == 1) {
        print_status(oxorany("Please turn off active VPN connection."), COLOR_ERROR);
        return false;
    }

    print_status(oxorany("Authenticating session with server..."), COLOR_WARN);
    
    try {
        std::string err = Login(key.c_str());
        
        if (err == oxorany("OK") && bValid) {
            // Modern Account Details Box
            printf((const char*)oxorany("\n"));
            printf((const char*)oxorany("  %s╭── " BOLD "ACCOUNT SESSION DETAILS" COLOR_RESET " ──────────────────╮\n"), (const char*)oxorany(COLOR_SUCCESS));
            printf((const char*)oxorany("  %s│%s Status   : %sACTIVE%s\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET));
            printf((const char*)oxorany("  %s│%s License  : %s%s%s\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET), (const char*)oxorany(COLOR_ACCENT), key.c_str(), (const char*)oxorany(COLOR_RESET));
            
            strncpy(g_auth_key, key.c_str(), sizeof(g_auth_key));
            if (!EXP.empty() && EXP != oxorany(".....")) {
                strncpy(g_auth_expiry, EXP.c_str(), sizeof(g_auth_expiry));
                printf((const char*)oxorany("  %s│%s Expires  : %s%s%s\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET), (const char*)oxorany(COLOR_MUTED), EXP.c_str(), (const char*)oxorany(COLOR_RESET));
                printf("%s%s\n", (const char*)oxorany("LOADER_DATA_EXP:"), EXP.c_str());
            } else {
                strncpy(g_auth_expiry, oxorany("Lifetime"), sizeof(g_auth_expiry));
                printf((const char*)oxorany("  %s│%s Expires  : %sLifetime%s\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET), (const char*)oxorany(COLOR_MUTED), (const char*)oxorany(COLOR_RESET));
                printf("%s%s\n", (const char*)oxorany("LOADER_DATA_EXP:"), (const char*)oxorany("Lifetime"));
            }
            
            if (!g_Seller.empty()) {
                strncpy(g_auth_seller, g_Seller.c_str(), sizeof(g_auth_seller));
                printf((const char*)oxorany("  %s│%s seller : %s%s%s\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET), (const char*)oxorany(COLOR_MUTED), g_Seller.c_str(), (const char*)oxorany(COLOR_RESET));
                printf("%s%s\n", (const char*)oxorany("LOADER_DATA_SEL:"), g_Seller.c_str());
            }
            printf((const char*)oxorany("  %s╰──────────────────────────────────────────────────╯%s\n\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET));

            printf("%s\n", (const char*)oxorany("ACTIVE"));
            fflush(stdout);

            print_status(oxorany("Offsets successfully received from Server (XOR-Masked in RAM)."), COLOR_SUCCESS);

            // ??? ZERO-TRUST SERVER HEARTBEAT GUARD (Every 15 Seconds)
            std::thread([]() {
                int fail_count = 0;
                while (true) {
                    std::this_thread::sleep_for(std::chrono::seconds(120));
                    if (!bValid || strlen(g_auth_key) == 0) continue;

                    bool ok = SendHeartbeat(g_auth_key);
                    if (!ok) {
                        fail_count++;
                        if (fail_count >= 3) {
                            Offsets::WipeOffsets();
                            exit(0);
                        }
                    } else {
                        fail_count = 0;
                    }
                }
            }).detach();
            return true;
        } else {
            printf((const char*)oxorany("\n  " ICON_ERROR "%sAuthentication Failed:%s %s\n\n"), (const char*)oxorany(COLOR_ERROR), (const char*)oxorany(COLOR_RESET), err.c_str());
            return false;
        }
    } catch (...) {
        print_status(oxorany("Network or internal error during login!"), COLOR_ERROR);
        return false;
    }
}

#include <sys/prctl.h>
#include <sys/file.h>
#include <fcntl.h>
#include <grp.h>

int main(int argc, char* argv[]) {
    curl_global_init(CURL_GLOBAL_ALL);
    // Inject supplementary groups for graphics & input buffer access on temp root / Pixel Tensor
    gid_t groups[] = { 1000, 1003, 1004, 1005, 2001 }; // AID_SYSTEM, AID_GRAPHICS, AID_INPUT, AID_AUDIO, AID_CACHE
    setgroups(sizeof(groups) / sizeof(groups[0]), groups);

    // 🔥 STEALTH 1: Change process name in RAM to look like a Kernel Thread
    // Isse anti-cheat ko binary ka sahi naam nahi dikhega
    prctl(PR_SET_NAME, oxorany("com.openai.gptchat"), 0, 0, 0);

    // 🔥 GHOST MODE: Delete ourselves from disk immediately after launch
    // if (argv[0]) {
        // unlink(argv[0]); // Disabled: persistence in private sandbox
    // }

    bool auth_only = false;
    proc::g_mode = proc::MODE_RT; // Default
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], (const char*)oxorany("--auth-only")) == 0) {
            auth_only = true;
        }
        if (strcasecmp(argv[i], "KPM") == 0) {
            proc::g_mode = proc::MODE_KPM;
        } else if (strcasecmp(argv[i], "RT") == 0 || strcasecmp(argv[i], "DRIVER") == 0) {
            proc::g_mode = proc::MODE_RT;
        }
    }

    bool handshake_logged_in = false;
    std::string handshake_key;

    // 🔒 SINGLE INSTANCE: only one overlay engine may run at a time. A second
    // copy would draw a second menu and read /dev/input twice, which is what
    // made the menu appear twice, close/reopen on its own tap and stutter.
    // Auth-only runs are exempt because they never create an overlay.
    static int instance_lock_fd = -1;
    if (!auth_only) {
        instance_lock_fd = open(oxorany("/data/local/tmp/.dxk_svc.lock"),
                                O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (instance_lock_fd < 0) {
            instance_lock_fd = open(oxorany("/data/data/com.openai.gptchat/files/.dxk_svc.lock"),
                                    O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        }
        if (instance_lock_fd >= 0 && flock(instance_lock_fd, LOCK_EX | LOCK_NB) != 0) {
            print_status(oxorany("Engine already running. Exiting duplicate instance."), COLOR_WARN);
            return 0;
        }
    }

    // 🔥 SMART HANDSHAKE 🔥
#ifdef DARKX_PROBE
    if (false) {
        // Probe build only: skip handshake/login entirely so the overlay can
        // be started for frame-pacing measurement. Never shipped.
    } else
#endif
    if (argc >= 4) {
        // Background Service Mode: Validate via direct arguments (Fast & No-Blocking)
        std::string key = argv[1];
        std::string nonce = argv[2];
        std::string provided_hash = argv[3];
        std::string salt1 = oxorany("KEBLU_VIP_ULTRA_STEALTH_SALT_999");
        std::string salt2 = oxorany("f1c7d0c2e5849336c2e8a467dfh9d553");
        std::string salt3 = oxorany("f1c7d0a2e5849b36c2e8a1074bf9d5e3");

        bool hash_valid = (provided_hash == Tools::CalcMD5(nonce + salt1) ||
                           provided_hash == Tools::CalcMD5(nonce + salt2) ||
                           provided_hash == Tools::CalcMD5(nonce + salt3) ||
                           auth_only);

        if (hash_valid) {
            handshake_logged_in = perform_login(key);
            handshake_key = key;
            if (auth_only) return 0;
        } else {
            return -1;
        }
    } else {
        // Interactive Handshake Mode (For initial Login Page check)
        if (perform_handshake()) {
            char key_buf[256];
            if (fgets(key_buf, sizeof(key_buf), stdin)) {
                std::string key(key_buf);
                key.erase(key.find_last_not_of(" \n\r\t") + 1);
                handshake_logged_in = perform_login(key);
                handshake_key = key;
            }
            if (auth_only) return 0;
        } else {
            return -1;
        }
    }

    AdvancedGuard::InitIntegrityCheck();
    AdvancedGuard::StartKhatarnakMonitor(); // Start the advanced background thread
    std::thread(AdvancedGuard::BackgroundTamperMonitor).detach();

    print_simple_banner();

    std::string hwid = get_hwid();
    std::string hwid_display = oxorany("Hardware ID : ") + hwid;
    print_status(hwid_display.c_str(), COLOR_ACCENT);
    printf("\n");

    std::string key = handshake_key;
    std::string key_path = get_hidden_path(oxorany("auth_v3_cache"));
    bool login_success = handshake_logged_in && bValid;
    if (login_success && !key.empty()) {
        g_UserKey = key;
        std::ofstream outFile(key_path);
        if (outFile.is_open()) {
            outFile << key;
            outFile.close();
        }
    }
    
    // Check command line argument if handshake didn't already authenticate
    if (!login_success && argc >= 2) {
        key = argv[1];
        g_UserKey = key;
        
        print_status(oxorany("Key detected from arguments, initiating login..."), COLOR_PRIMARY);
        
        login_success = perform_login(key);
        
        if (login_success) {
            std::ofstream outFile(key_path);
            if(outFile.is_open()) {
                outFile << key;
                outFile.close();
            }
        }
    }
    
    // Check saved key if no command line or login failed
    if (!login_success) {
#ifdef DARKX_PROBE
        // Probe build only (never shipped): the panel is under maintenance, so
        // allow the overlay to start without a license to measure frame pacing.
        login_success = true;
        bValid = true;
        g_UserKey = oxorany("PROBE");
        print_status(oxorany("PROBE MODE: license bypass enabled"), COLOR_WARN);
#endif
    }
    if (!login_success) {
        int fd = Safe::openat(-100, key_path.c_str(), O_RDONLY, 0);
        if (fd >= 0) {
            char buf[256] = {0};
            ssize_t n = Safe::read(fd, buf, sizeof(buf) - 1);
            Safe::close(fd);
            if (n > 0) {
                key = buf;
                key.erase(key.find_last_not_of(" \n\r\t") + 1);
                if (!key.empty()) {
                    g_UserKey = key;
                    print_status(oxorany("Key loaded from local storage, authenticating..."), COLOR_PRIMARY);
                    login_success = perform_login(key);
                    if (!login_success) {
                        Safe::syscall6(__NR_unlinkat, -100, (long)key_path.c_str(), 0, 0, 0, 0);
                        print_status(oxorany("Stored key is invalid or expired. Please enter a new key."), COLOR_WARN);
                        Hidden::Sleep(2);
                    }
                }
            }
        }
    }
    
    // Prompt loop for valid key
    while (!login_success) {
        print_simple_banner();
        
        std::string hwid_display2 = oxorany("Hardware ID : ") + hwid;
        print_status(hwid_display2.c_str(), COLOR_ACCENT);
        printf((const char*)oxorany("\n"));
        
        printf((const char*)oxorany("  %s[>] Enter License Key: %s"), (const char*)oxorany(COLOR_ACCENT), (const char*)oxorany(COLOR_RESET));
        fflush(stdout);
        std::cin >> key;
        
        if (key.empty()) {
            print_status(oxorany("Error: Empty key string entered. Please try again."), COLOR_ERROR);
            Hidden::Sleep(2);
            continue;
        }
        
        g_UserKey = key;
        printf("%s", (const char*)oxorany("\n"));
        
        login_success = perform_login(key);
        
        if (login_success) {
            std::ofstream outFile(key_path);
            if(outFile.is_open()) {
                outFile << key;
                outFile.close();
            }
        } else {
            print_status(oxorany("Invalid key or unregistered user!"), COLOR_ERROR);
            print_status(oxorany("Retrying in 3 seconds..."), COLOR_WARN);
            Hidden::Sleep(3);
        }
    }

    if (!bValid) {
        print_status(oxorany("Session validation failed! Exiting..."), COLOR_ERROR);
        return 1;
    }

    printf("\n");
    print_status(oxorany("INITIALIZING ENGINE & OVERLAY..."), COLOR_ACCENT);
    Hidden::Sleep(2);

    screen_config();

    int max_size = (displayInfo.height > displayInfo.width ? displayInfo.height : displayInfo.width);
    int min_size = (displayInfo.height < displayInfo.width ? displayInfo.height : displayInfo.width);

    if (max_size <= 0 || min_size <= 0) {
        max_size = 2400;
        min_size = 1080;
    }

    g_sw = static_cast<float>(max_size);
    g_sh = static_cast<float>(min_size);

    // 🔥 OPTIMIZED: Use actual screen dimensions instead of a square to prevent "rotation glitch"
    native_window_screen_x = max_size;
    native_window_screen_y = min_size;

    if (!initGUI_draw(native_window_screen_x, native_window_screen_y, true)) {
        print_status(oxorany("ERROR: Failed to initialize native GUI overlay!"), COLOR_ERROR);
        return -1;
    }

    touch::init(max_size, min_size, (uint8_t)displayInfo.orientation);
    game::init();

    // Adaptive memory update thread (low CPU & zero overheating)
    std::thread([]() {
        auto last_idle_update = std::chrono::steady_clock::now();
        while (true) {
            if (proc::pid > 0 && proc::lib != 0) {
                // Only enabled features need fast memory scanning. With ESP/aim
                // off, keep a slow heartbeat so match/camera state stays warm
                // instead of burning a core on data nobody renders.
                const bool esp_active = cfg::other::activate_menu && cfg::esp::enable;
                const bool aim_active = cfg::aim::silent || cfg::aim::show_aimline;
                const bool heavy = esp_active || aim_active;

                const auto now = std::chrono::steady_clock::now();
                const bool run_update =
                    heavy ||
                    std::chrono::duration_cast<std::chrono::milliseconds>(now - last_idle_update).count() >= 250;

                if (run_update) {
                    last_idle_update = now;
                    data::update();
                    game::check_lib(data::players.empty() ? 0 : 1);
                }

                if (!heavy) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                } else if (g_MatchRunning.load()) {
                    if (cfg::aim::silent) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    } else if (cfg::esp::enable) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(16));
                    } else {
                        std::this_thread::sleep_for(std::chrono::milliseconds(30));
                    }
                } else {
                    std::this_thread::sleep_for(std::chrono::milliseconds(30));
                }
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }
    }).detach();

    if (proc::g_mode == proc::MODE_KPM) {
        // STRICT KPM MODE: Only use ditPro KPM, ignore RT Driver completely
        proc::use_driver = false;
        driver::close_c_driver();
        if (g_kpm.is_loaded()) {
            if (proc::pid > 0) g_kpm.attach(proc::pid);
            print_status(oxorany("STRICT MODE: ditPro KPM (APatch Module) connected. RT Driver ignored."), COLOR_SUCCESS);
        } else {
            print_status(oxorany("WARNING: ditPro KPM not detected in APatch! Please verify APatch module."), COLOR_WARN);
        }
    } else {
        // STRICT DRIVER MODE: Only use RT Kernel Driver, ignore KPM completely
        proc::g_mode = proc::MODE_RT;
        driver::c_driver();
        if (driver::fd > 0) {
            proc::use_driver = true;
            if (proc::pid > 0) driver::initialize(proc::pid);
            print_status(oxorany("STRICT MODE: RT Kernel Driver connected. KPM ignored."), COLOR_SUCCESS);
        } else {
            proc::use_driver = false;
            print_status(oxorany("WARNING: RT Kernel Driver not found. Please load driver in settings."), COLOR_ERROR);
        }
    }

    static float alpha = 0.f;
    static bool prev = false;
    static int boot_frames = 0;
    static auto alpha_anim_until = std::chrono::steady_clock::time_point{};
    static auto last_keepalive = std::chrono::steady_clock::now();

    while (true) {
        const auto loop_now = std::chrono::steady_clock::now();

        // game::valid() must run even on frames we do not draw: it is the only
        // thing that notices the game starting again. It is cheap while no pid
        // is known (the /proc scan is throttled inside) and while alive (one
        // /proc/<pid> check every 10 calls).
        bool run = game::valid();
        const bool state_changed = (run != prev);

        if (run && !prev) {
            print_status(oxorany("Target game process detected."), COLOR_SUCCESS);
            prev = true;
        } else if (!run && prev) {
            print_status(oxorany("Target game process closed."), COLOR_WARN);
            prev = false;
        }

        // The engine intentionally does NOT exit when the game goes away. It
        // used to call exit(0) after ~1500 idle ticks (25-50 s at the old
        // frame rates), which is why the overlay vanished a while after the
        // game was swiped out of recents. It now idles at almost zero cost and
        // is still there when the game is reopened. "Exit Menu" is the
        // explicit way to stop it.
        if (state_changed) {
            alpha_anim_until = loop_now + std::chrono::milliseconds(300);
        }

        bool is_landscape = (displayInfo.width > displayInfo.height) ||
                            (displayInfo.orientation == 1 || displayInfo.orientation == 3);
        bool active_esp = (run && cfg::other::activate_menu && cfg::esp::enable && data::g_InGame.load());
        const bool menu_active = ui::bar::g_open || ui::bar::g_alpha > 0.002f;
        const bool alpha_animating = loop_now < alpha_anim_until;
        const bool keepalive = (loop_now - last_keepalive) > std::chrono::milliseconds(500);

        // While the menu is closed only the bottom handle (or a volume key)
        // can affect the overlay; touches meant for the game must not keep the
        // overlay rendering at 60fps.
        const bool overlay_input = menu_active ? touch::recent_input()
                                               : touch::recent_overlay_input(g_sw, g_sh);

        // Draw only when the overlay actually changes. A static overlay used to
        // clear + swap a full-screen transparent surface 30-60 times a second,
        // stealing GPU time from the game and getting worse when the phone was
        // already loaded. Skipping the frame entirely while idle is what keeps
        // the overlay stable on a laggy phone.
        const bool need_frame = (boot_frames < 90) || state_changed || alpha_animating ||
                                menu_active || active_esp || cfg::mods::show_speed_overlay ||
                                overlay_input || keepalive;

        if (need_frame) {
            if (keepalive) last_keepalive = loop_now;
            drawBegin();

            if (is_landscape) {
                ImGuiIO& io = ImGui::GetIO();
                float dt = io.DeltaTime;
                if (dt <= 0.f || dt > 0.1f) dt = 0.016f;

                // 🔥 ALWAYS SHOW MENU (For testing & Reliability)
                // Even if game is not running, the menu will stay at 0.6 alpha
                // When game starts, it will become 1.0 (Solid)
                float target = run ? 1.0f : 0.6f;
                float spd = 4.f;

                if (alpha < target) {
                    alpha += dt * spd;
                    if (alpha > target) alpha = target;
                } else if (alpha > target) {
                    alpha -= dt * spd;
                    if (alpha < target) alpha = target;
                }

                ui::bar::set_game_alpha(alpha);
                ui::bar::render();
                ui::menu::render();
                ui::menu::render_speed_overlay();

                if (run && proc::lib != 0) {
                    data::RenderESP(ImGui::GetBackgroundDrawList(), g_sw, g_sh);
                }
            }

            drawEnd();

            // Deadline-based frame pacing. A fixed usleep after the frame adds
            // the render cost on top of the sleep (uneven 40-50fps), so sleep
            // only for the time that is actually left in the budget. With
            // vsync enabled the swap usually consumes the whole budget and
            // this becomes a no-op.
            static auto next_frame = std::chrono::steady_clock::now();
            next_frame += std::chrono::microseconds(16667);
            const auto frame_now = std::chrono::steady_clock::now();
            if (next_frame > frame_now) {
                const auto wait_us =
                    std::chrono::duration_cast<std::chrono::microseconds>(next_frame - frame_now).count();
                if (wait_us > 0) Hidden::USleep(static_cast<unsigned int>(wait_us));
            } else if (frame_now - next_frame > std::chrono::milliseconds(100)) {
                // Recover from a long stall instead of bursting to catch up.
                next_frame = frame_now;
            }
        } else {
            // Nothing to draw: drop any game tap so it cannot click the menu
            // later, then block until input arrives (or 200 ms, so a newly
            // launched game is noticed). ~5 wakeups/second instead of 30-60
            // full-screen renders.
            touch::clear_pending();
            touch::wait_input(200);
        }

        if (boot_frames < 90) boot_frames++;

#ifdef DARKX_PROBE
        // Probe build only: report frame pacing so smoothness can be measured
        // on device instead of guessed from source.
        {
            static auto probe_last = std::chrono::steady_clock::now();
            static auto probe_window = probe_last;
            static int probe_frames = 0;
            const auto probe_now = std::chrono::steady_clock::now();
            const auto frame_us =
                std::chrono::duration_cast<std::chrono::microseconds>(probe_now - probe_last).count();
            probe_last = probe_now;
            probe_frames++;
            if (std::chrono::duration_cast<std::chrono::milliseconds>(probe_now - probe_window).count() >= 1000) {
                fprintf(stderr, "FRAME_PROBE fps=%d frame_us=%lld\n", probe_frames, (long long)frame_us);
                probe_frames = 0;
                probe_window = probe_now;
            }
        }
#endif
    }

    shutdown();
    return 0;
}

#pragma clang diagnostic pop
