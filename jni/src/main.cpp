// jni/src/main.cpp
// KPM-first. Drops root after everything that needs it is done.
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
#include <vector>
#include <cstring>

using json = nlohmann::json;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-security"

#define COLOR_PRIMARY   "\033[38;2;138;43;226m"
#define COLOR_ACCENT    "\033[38;2;0;255;204m"
#define COLOR_SUCCESS   "\033[38;2;46;204;113m"
#define COLOR_ERROR     "\033[38;2;231;76;60m"
#define COLOR_WARN      "\033[38;2;241;196;15m"
#define COLOR_MUTED     "\033[38;2;127;140;141m"
#define COLOR_RESET     "\033[0m"
#define BOLD            "\033[1m"

#define ICON_INFO    COLOR_ACCENT  "i " COLOR_RESET
#define ICON_SUCCESS COLOR_SUCCESS "v " COLOR_RESET
#define ICON_ERROR   COLOR_ERROR   "x " COLOR_RESET
#define ICON_WARN    COLOR_WARN    "! " COLOR_RESET

std::string EXP = "";
std::string g_UserKey = "";
std::string g_Seller = "";
bool bValid = false;

// Supplied by the loader app via --aid=<android_id>. Removes the popen() fork
// out of the engine entirely; empty means the app did not pass one.
std::string g_aid = "";

char g_auth_key[128] = {0};
char g_auth_expiry[128] = {0};
char g_auth_seller[128] = {0}; 
bool g_UpdateRequired = false;
bool g_KeyExpired = false;
time_t g_expiry_timestamp = 0;

std::string g_encrypted_offsets_json;
time_t g_server_timestamp = 0;

bool perform_handshake() {
    printf("%s\n", (const char*)oxorany("ENGINE_READY"));
    fflush(stdout);

    char challenge[256];
    if (fgets(challenge, sizeof(challenge), stdin)) {
        std::string line(challenge);
        std::string tag = oxorany("INIT_CHALLENGE:"); if (line.find(tag) != std::string::npos) {
            std::string nonce = line.substr(tag.length());
            nonce.erase(nonce.find_last_not_of(" \n\r\t") + 1);

            std::string salt1 = oxorany("KEBLU_VIP_ULTRA_STEALTH_SALT_999");
            std::string salt2 = oxorany("f1c7d0c2e5849336c2e8a467dfh9d553");
            std::string salt3 = oxorany("f1c7d0a2e5849b36c2e8a1074bf9d5e3");
            std::string response = Tools::CalcMD5(nonce + salt2);
            (void)salt1; (void)salt3;

            printf("%s%s\n", (const char*)oxorany("SESSION_VERIFIED:"), response.c_str());
            fflush(stdout);
            return true;
        }
    }
    return false;
}

void print_simple_banner() {
    printf((const char*)oxorany("\033[2J\033[H"));
    printf((const char*)oxorany("\n"));
    printf((const char*)oxorany("%s"), (const char*)oxorany(COLOR_PRIMARY));
    printf((const char*)oxorany("  +---------------------------------------------------------+\n"));
    printf((const char*)oxorany("  |                                                         |\n"));
    printf((const char*)oxorany("  |    " BOLD COLOR_ACCENT "D I V Y A   x   A L i" COLOR_RESET COLOR_PRIMARY "                          |\n"));
    printf((const char*)oxorany("  |    " COLOR_MUTED "System Authentication & Loader" COLOR_PRIMARY "               |\n"));
    printf((const char*)oxorany("  |                                                         |\n"));
    printf((const char*)oxorany("  +---------------------------------------------------------+\n"));
    printf((const char*)oxorany("%s\n"), (const char*)oxorany(COLOR_RESET));
    fflush(stdout);
}

static void print_status(const char* status, const char* color = COLOR_ACCENT) {
    printf((const char*)oxorany("  %s[o]%s %s%s%s\n"), (const char*)oxorany(COLOR_MUTED), (const char*)oxorany(COLOR_RESET), color, status, (const char*)oxorany(COLOR_RESET));
    fflush(stdout);
}

static std::string get_hidden_path(const char* seed) {
    char serial[128] = {0};
    Hidden::SystemPropertyGet(oxorany("ro.serialno"), serial);
    std::string s = serial;
    s += g_aid;                                   // per-install, device pe unique
    if (s.empty()) s = oxorany("global_fallback");

    unsigned int hash = 0x811C9DC5;
    for (char c : s + seed) {
        hash ^= (unsigned char)c;
        hash *= 0x01000193;
    }

    char buf[64];
    snprintf(buf, sizeof(buf), oxorany("/data/local/tmp/.cache_%08X"), hash);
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
    
    int wfd = Safe::openat(-100, hwid_path.c_str(), O_WRONLY | O_CREAT, 0600);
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
    if (n > 0 && strstr(cmdline, oxorany("com.openai.gptchat")) != nullptr) return true;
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
        if (fscanf(f, "%d %s %c %d", &pid, comm, &state, &ppid) != 4) { fclose(f); break; }
        fclose(f);
        if (ppid <= 1) break;

        char cmd_path[64];
        snprintf(cmd_path, sizeof(cmd_path), oxorany("/proc/%d/cmdline"), ppid);
        FILE* fc = fopen(cmd_path, "r");
        if (fc) {
            char cmdline[256] = {0};
            size_t n = fread(cmdline, 1, sizeof(cmdline) - 1, fc);
            fclose(fc);
            if (n > 0 && strstr(cmdline, oxorany("com.openai.gptchat")) != nullptr) return true;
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
            printf((const char*)oxorany("\n"));
            printf((const char*)oxorany("  %s+-- " BOLD "ACCOUNT SESSION DETAILS" COLOR_RESET " ------------------+\n"), (const char*)oxorany(COLOR_SUCCESS));
            printf((const char*)oxorany("  %s|%s Status   : %sACTIVE%s\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET));
            printf((const char*)oxorany("  %s|%s License  : %s%s%s\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET), (const char*)oxorany(COLOR_ACCENT), key.c_str(), (const char*)oxorany(COLOR_RESET));
            
            strncpy(g_auth_key, key.c_str(), sizeof(g_auth_key));
            if (!EXP.empty() && EXP != oxorany(".....") && EXP != oxorany("N/A")) {
                strncpy(g_auth_expiry, EXP.c_str(), sizeof(g_auth_expiry));
                printf((const char*)oxorany("  %s|%s Expires  : %s%s%s\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET), (const char*)oxorany(COLOR_MUTED), EXP.c_str(), (const char*)oxorany(COLOR_RESET));
                printf("%s%s\n", (const char*)oxorany("LOADER_DATA_EXP:"), EXP.c_str());
            } else {
                strncpy(g_auth_expiry, oxorany("Lifetime"), sizeof(g_auth_expiry));
                printf((const char*)oxorany("  %s|%s Expires  : %sLifetime%s\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET), (const char*)oxorany(COLOR_MUTED), (const char*)oxorany(COLOR_RESET));
                printf("%s%s\n", (const char*)oxorany("LOADER_DATA_EXP:"), (const char*)oxorany("Lifetime"));
            }
            
            if (!g_Seller.empty()) {
                strncpy(g_auth_seller, g_Seller.c_str(), sizeof(g_auth_seller));
                printf((const char*)oxorany("  %s|%s seller : %s%s%s\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET), (const char*)oxorany(COLOR_MUTED), g_Seller.c_str(), (const char*)oxorany(COLOR_RESET));
                printf("%s%s\n", (const char*)oxorany("LOADER_DATA_SEL:"), g_Seller.c_str());
            }
            printf((const char*)oxorany("  %s+--------------------------------------------------+%s\n\n"), (const char*)oxorany(COLOR_SUCCESS), (const char*)oxorany(COLOR_RESET));

            printf("%s\n", (const char*)oxorany("ACTIVE"));
            fflush(stdout);

            print_status(oxorany("Offsets received (XOR-masked in RAM)."), COLOR_SUCCESS);

            std::thread([]() {
                int fail_count = 0;
                while (true) {
                    // jittered so the period is not a fixed 120.000s fingerprint
                    std::this_thread::sleep_for(std::chrono::seconds(120 + (rand() % 20)));
                    if (!bValid || strlen(g_auth_key) == 0) continue;

                    bool ok = SendHeartbeat(g_auth_key);
                    if (!ok) {
                        fail_count++;
                        if (fail_count >= 3) {
                            Offsets::WipeOffsets();
                            _exit(0);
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

// Overwrite argv[0] in place. /proc/<pid>/cmdline otherwise hands the real
// binary path to anyone who looks. Only the first argument is rewritten.
static void disguise_argv0(char* argv0) {
    if (!argv0) return;
    const size_t have = strlen(argv0);
    static const char fake[] = "/data/local/tmp/.cache";
    const size_t want = sizeof(fake) - 1;
    if (want > have) return;
    memcpy(argv0, fake, want);
    memset(argv0 + want, 0, have - want + 1);
}

int main(int argc, char* argv[]) {
    curl_global_init(CURL_GLOBAL_ALL);

    // Nothing outside should be able to gcore / ptrace this process.
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);

    gid_t groups[] = { 1000, 1003, 1004, 1005, 2001, 3003, 3004 };
    setgroups(sizeof(groups) / sizeof(groups[0]), groups);

    // comm `ps` mein dikhta hai. Stock uid-2000 daemon ka naam wahan sabse
    // boring cheez hai. argv[0] path hi rehta hai taaki app ka pgrep chalta rahe.
    prctl(PR_SET_NAME, oxorany("mdnsd"), 0, 0, 0);
    if (argc > 0) disguise_argv0(argv[0]);

    bool auth_only = false;
    proc::g_mode = proc::MODE_KPM; // KPM is the default now
    // Positional args alag collect hote hain, taaki --aid / --auth-only kisi bhi
    // jagah diye ja sakein aur key/nonce/hash ke slot shift na hon.
    std::vector<std::string> pos;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], (const char*)oxorany("--auth-only")) == 0) {
            auth_only = true;
            continue;
        }
        if (strncmp(argv[i], "--aid=", 6) == 0) {
            g_aid = argv[i] + 6;
            continue;
        }
        if (strcasecmp(argv[i], "KPM") == 0) {
            proc::g_mode = proc::MODE_KPM;
            continue;
        }
        if (strcasecmp(argv[i], "RT") == 0 || strcasecmp(argv[i], "DRIVER") == 0) {
            proc::g_mode = proc::MODE_RT;
            continue;
        }
        if (argv[i][0] == '-' && argv[i][1] == '-') continue; // unknown flag
        pos.emplace_back(argv[i]);
    }

    bool handshake_logged_in = false;
    std::string handshake_key;

    static int instance_lock_fd = -1;
    if (!auth_only) {
        const std::string lock_path = get_hidden_path(oxorany("svc_lock"));
        instance_lock_fd = open(lock_path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (instance_lock_fd < 0) {
            instance_lock_fd = open(oxorany("/data/data/com.openai.gptchat/files/.svc.lock"),
                                    O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        }
        if (instance_lock_fd >= 0 && flock(instance_lock_fd, LOCK_EX | LOCK_NB) != 0) {
            print_status(oxorany("Engine already running. Exiting duplicate instance."), COLOR_WARN);
            return 0;
        }
    }

#ifdef DARKX_PROBE
    if (false) {
    } else
#endif
    std::string key;
    if (pos.size() >= 3) {
        key = pos[0];
        const std::string nonce = pos[1];
        const std::string provided_hash = pos[2];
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
    AdvancedGuard::StartKhatarnakMonitor();
    std::thread(AdvancedGuard::BackgroundTamperMonitor).detach();

    print_simple_banner();

    std::string hwid = get_hwid();
    std::string hwid_display = oxorany("Hardware ID : ") + hwid;
    print_status(hwid_display.c_str(), COLOR_ACCENT);
    printf("\n");

    key = handshake_key;
    std::string key_path = get_hidden_path(oxorany("auth_v3_cache"));
    bool login_success = handshake_logged_in && bValid;
    if (login_success && !key.empty()) {
        g_UserKey = key;
        std::ofstream outFile(key_path);
        if (outFile.is_open()) { outFile << key; outFile.close(); }
    }
    
    if (!login_success && !pos.empty()) {
        key = pos[0];
        g_UserKey = key;
        print_status(oxorany("Key detected from arguments, initiating login..."), COLOR_PRIMARY);
        login_success = perform_login(key);
        if (login_success) {
            std::ofstream outFile(key_path);
            if (outFile.is_open()) { outFile << key; outFile.close(); }
        }
    }
    
    if (!login_success) {
#ifdef DARKX_PROBE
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
            if (outFile.is_open()) { outFile << key; outFile.close(); }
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

    if (max_size <= 0 || min_size <= 0) { max_size = 2400; min_size = 1080; }

    g_sw = static_cast<float>(max_size);
    g_sh = static_cast<float>(min_size);

    native_window_screen_x = max_size;
    native_window_screen_y = min_size;

    if (!initGUI_draw(native_window_screen_x, native_window_screen_y, true)) {
        print_status(oxorany("ERROR: Failed to initialize native GUI overlay!"), COLOR_ERROR);
        return -1;
    }

    touch::init(max_size, min_size, (uint8_t)displayInfo.orientation);
    game::init();

    std::thread([]() {
        auto last_idle_update = std::chrono::steady_clock::now();
        while (true) {
            if (proc::pid > 0 && proc::lib != 0) {
                const bool esp_active = cfg::other::activate_menu && cfg::esp::enable;
                const bool aim_active = cfg::aim::silent || cfg::aim::show_aimline;
                const bool heavy = esp_active || aim_active;

                const auto now = std::chrono::steady_clock::now();
                // KPM reads are syscalls, so the idle heartbeat is slower than before.
                const bool run_update =
                    heavy ||
                    std::chrono::duration_cast<std::chrono::milliseconds>(now - last_idle_update).count() >= 350;

                if (run_update) {
                    last_idle_update = now;
                    data::update();
                    game::check_lib(data::players.empty() ? 0 : 1);
                }

                if (!heavy) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(60));
                } else if (g_MatchRunning.load()) {
                    if (cfg::aim::silent) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(12));
                    } else if (cfg::esp::enable) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    } else {
                        std::this_thread::sleep_for(std::chrono::milliseconds(30));
                    }
                } else {
                    std::this_thread::sleep_for(std::chrono::milliseconds(30));
                }
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(60));
            }
        }
    }).detach();

    // ---- memory backend -------------------------------------------------
    if (proc::g_mode == proc::MODE_KPM) {
        proc::use_driver = false;
        driver::close_c_driver();
        proc::kpm_probed = true;
        proc::kpm_ready = g_kpm.is_loaded();

        if (proc::kpm_ready) {
            if (proc::pid > 0) g_kpm.attach(proc::pid);
            print_status(oxorany("KPM connected (APatch). procfs stays untouched."), COLOR_SUCCESS);
        } else {
            // Loud fallback: a silent fall to driver hid the fact that nothing worked.
            print_status(oxorany("KPM not found in APatch. Falling back to RT driver."), COLOR_WARN);
            proc::g_mode = proc::MODE_RT;
            driver::c_driver();
            if (driver::fd > 0) {
                proc::use_driver = true;
                if (proc::pid > 0) driver::initialize(proc::pid);
                print_status(oxorany("RT driver connected."), COLOR_SUCCESS);
            } else {
                proc::use_driver = false;
                print_status(oxorany("No memory backend. Install KPM or load the driver."), COLOR_ERROR);
            }
        }
    } else {
        proc::g_mode = proc::MODE_RT;
        driver::c_driver();
        if (driver::fd > 0) {
            proc::use_driver = true;
            if (proc::pid > 0) driver::initialize(proc::pid);
            print_status(oxorany("STRICT MODE: RT Kernel Driver connected."), COLOR_SUCCESS);
        } else {
            proc::use_driver = false;
            print_status(oxorany("WARNING: RT Kernel Driver not found."), COLOR_ERROR);
        }
    }

    // ---- privilege drop --------------------------------------------------
    // Everything that needed root is done: login, key cache, overlay, input
    // devices, backend attach. From here uid 0 is only a tell.
    // Groups stay because /dev/input (1004), SurfaceFlinger (1003) and
    // /data/local/tmp writes (2000) still need them.
    {
        gid_t drop_groups[] = { 2000, 1003, 1004, 3003, 3004 };
        setgroups(3, drop_groups);
        if (setresuid(2000, 2000, 2000) == 0) {
            print_status(oxorany("Privileges dropped to uid 2000."), COLOR_MUTED);
        // setresuid() mm->dumpable ko 1 par reset kar deta hai, matlab shuru ka
    // prctl() drop ke baad bekaar ho jata tha. Yahan dobara lagao.
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);

    static float alpha = 0.f;
    static bool prev = false;
    static int boot_frames = 0;
    static auto alpha_anim_until = std::chrono::steady_clock::time_point{};
    static auto last_keepalive = std::chrono::steady_clock::now();

    while (true) {
        const auto loop_now = std::chrono::steady_clock::now();

        bool run = game::valid();
        const bool state_changed = (run != prev);

        if (run && !prev) {
            print_status(oxorany("Target game process detected."), COLOR_SUCCESS);
            prev = true;
        } else if (!run && prev) {
            print_status(oxorany("Target game process closed."), COLOR_WARN);
            prev = false;
        }

        if (state_changed) alpha_anim_until = loop_now + std::chrono::milliseconds(300);

        bool is_landscape = (displayInfo.width > displayInfo.height) ||
                            (displayInfo.orientation == 1 || displayInfo.orientation == 3);
        bool active_esp = (run && cfg::other::activate_menu && cfg::esp::enable && data::g_InGame.load());
        const bool menu_active = ui::bar::g_open || ui::bar::g_alpha > 0.002f;
        const bool alpha_animating = loop_now < alpha_anim_until;
        const bool keepalive = (loop_now - last_keepalive) > std::chrono::milliseconds(500);

        const bool overlay_input = menu_active ? touch::recent_input()
                                               : touch::recent_overlay_input(g_sw, g_sh);

        // 24 boot frames instead of 90: the overlay settles long before 90.
        const bool need_frame = (boot_frames < 24) || state_changed || alpha_animating ||
                                menu_active || active_esp || cfg::mods::show_speed_overlay ||
                                overlay_input || keepalive;

        if (need_frame) {
            if (keepalive) last_keepalive = loop_now;
            drawBegin();

            if (is_landscape) {
                ImGuiIO& io = ImGui::GetIO();
                float dt = io.DeltaTime;
                if (dt <= 0.f || dt > 0.1f) dt = 0.016f;

                float target = run ? 1.0f : 0.6f;
                float spd = 4.f;

                if (alpha < target) { alpha += dt * spd; if (alpha > target) alpha = target; }
                else if (alpha > target) { alpha -= dt * spd; if (alpha < target) alpha = target; }

                ui::bar::set_game_alpha(alpha);
                ui::bar::render();
                ui::menu::render();
                ui::menu::render_speed_overlay();

                if (run && proc::lib != 0) {
                    data::RenderESP(ImGui::GetBackgroundDrawList(), g_sw, g_sh);
                }
            }

            drawEnd();

            static auto next_frame = std::chrono::steady_clock::now();
            next_frame += std::chrono::microseconds(16667);
            const auto frame_now = std::chrono::steady_clock::now();
            if (next_frame > frame_now) {
                const auto wait_us =
                    std::chrono::duration_cast<std::chrono::microseconds>(next_frame - frame_now).count();
                if (wait_us > 0) Hidden::USleep(static_cast<unsigned int>(wait_us));
            } else if (frame_now - next_frame > std::chrono::milliseconds(100)) {
                next_frame = frame_now;
            }
        } else {
            touch::clear_pending();
            touch::wait_input(200);
        }

        if (boot_frames < 24) boot_frames++;
    }

    shutdown();
    return 0;
}

#pragma clang diagnostic pop
