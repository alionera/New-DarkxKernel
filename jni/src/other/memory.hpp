// jni/src/other/memory.hpp
// KPM-first memory layer. Steady state touches NO procfs.
#pragma once

#include <cstdint>
#include <cstring>
#include <chrono>
#include <sys/uio.h>
#include <fcntl.h>
#include <unistd.h>
#include <dlfcn.h>
#include <mutex>
#include "../protect/oxorany.h"
#include "../protect/oxorany_include.h"
#include "SafeSyscall.h"
#include "../includes/Memory/KernelTools.h"

namespace proc {
    enum MemoryMode { MODE_RT = 0, MODE_KPM = 1 };

    inline int pid = -1;
    inline uint64_t lib = 0;
    inline int fd = -1;
    inline int pm = -1;
    inline bool use_driver = false;
    inline MemoryMode g_mode = MODE_KPM;

    // is_loaded() costs three syscalls. Probe once, cache the answer.
    inline bool kpm_probed = false;
    inline bool kpm_ready = false;
}

namespace sys {
    #ifndef AT_FDCWD
    #define AT_FDCWD -100
    #endif

    static std::uintptr_t syscall_gadget_val = 0;
    static std::once_flag gadget_once;

    static void find_gadget() {
        std::call_once(gadget_once, []() {
            uintptr_t libc = (uintptr_t)dlopen(oxorany("libc.so"), RTLD_LAZY);
            if (libc) {
                syscall_gadget_val = (std::uintptr_t)dlsym((void*)libc, oxorany("syscall"));
            }
        });
    }

    static inline long proxy_syscall(long n, long a1, long a2, long a3, long a4, long a5, long a6) {
        find_gadget();
        if (syscall_gadget_val) {
            return ((long (*)(long, long, long, long, long, long, long))syscall_gadget_val)(n, a1, a2, a3, a4, a5, a6);
        }
        return Safe::syscall6(n, a1, a2, a3, a4, a5, a6);
    }

    static inline int openat(int fd, const char* p, int f) {
        return (int)proxy_syscall(__NR_openat, fd, (long)p, f, 0, 0, 0);
    }

    static inline int close(int fd) {
        return (int)proxy_syscall(__NR_close, fd, 0, 0, 0, 0, 0);
    }

    static inline long read(int fd, void* b, size_t c) {
        return proxy_syscall(__NR_read, fd, (long)b, c, 0, 0, 0);
    }

    static inline long getdents64(int fd, void* d, size_t c) {
        return proxy_syscall(__NR_getdents64, fd, (long)d, c, 0, 0, 0);
    }

    static inline long pread64(int fd, void* buf, size_t count, uint64_t offset) {
        #if defined(__aarch64__)
        return proxy_syscall(67, fd, (long)buf, count, (long)offset, 0, 0);
        #elif defined(__arm__)
        return proxy_syscall(180, fd, (long)buf, count, (long)(offset & 0xFFFFFFFF), (long)(offset >> 32), 0);
        #else
        return -1;
        #endif
    }

    static inline long vm_read(int pid, struct iovec* l, unsigned long lc, struct iovec* r, unsigned long rc) {
        #if defined(__aarch64__)
        return proxy_syscall(270, pid, (long)l, lc, (long)r, rc, 0);
        #elif defined(__arm__)
        return proxy_syscall(376, pid, (long)l, lc, (long)r, rc, 0);
        #else
        return -1;
        #endif
    }

    static inline long vm_write(int pid, struct iovec* l, unsigned long lc, struct iovec* r, unsigned long rc) {
        #if defined(__aarch64__)
        return proxy_syscall(271, pid, (long)l, lc, (long)r, rc, 0);
        #elif defined(__arm__)
        return proxy_syscall(377, pid, (long)l, lc, (long)r, rc, 0);
        #else
        return -1;
        #endif
    }
}

static inline uintptr_t hexval(char c) {
    if (c >= '0' && c <= '9') return (uintptr_t)(c - '0');
    if (c >= 'a' && c <= 'f') return (uintptr_t)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (uintptr_t)(c - 'A' + 10);
    return 0;
}

struct linux_dirent64 {
    uint64_t d_ino;
    int64_t d_off;
    unsigned short d_reclen;
    unsigned char d_type;
    char d_name[];
};

inline bool addr_valid(uint64_t a) { return a >= 0x1000; }

// ============================================================================
// DITPRO KPM SAFE KERNEL INTERFACE (Exact ditPro_kpm[safe].kpm Protocol)
// ============================================================================
class proKpm {
private:
    struct Ditpro_uct_kpm {
        int pid;
        uintptr_t addr;
        void *buffer;
        size_t size;
        uint32_t mode;
    };

    struct SafeKpmOp {
        uintptr_t addr;
        void *buffer;
        size_t size;
    };

    enum {
        __NR_syscall_ = 18,
        __FLAGS       = 616,
        __READMEM     = 0x400,
        __WRITEMEM    = 0x200,
        __PROCPID     = 0x50,
        __CALLFUNC_1  = 0x900,
    };

public:
    int pid = -1;
    float mode = 1.0f;

    inline bool is_loaded() {
        long ret1 = sys::proxy_syscall(__NR_syscall_, __FLAGS, (long)"test", __CALLFUNC_1, 0, 0, 0);
        if (ret1 >= 0) return true;
        long ret2 = sys::proxy_syscall(__NR_syscall_, __FLAGS, (long)"init", __PROCPID, 0, 0, 0);
        if (ret2 > 0) return true;
        long ret3 = sys::proxy_syscall(__NR_syscall_, 0x40000001, 0, 0, 0, 0, 0);
        return (ret3 == 616);
    }

    inline bool attach(int target_pid) {
        if (target_pid <= 0) return false;
        this->pid = target_pid;
        sys::proxy_syscall(__NR_syscall_, 0x3, (long)target_pid, 0, 0, 0, 0);
        return true;
    }

    inline bool read(uintptr_t addr, void *buffer, size_t size) {
        if (this->pid <= 0 || addr < 0x1000 || size == 0 || buffer == nullptr) return false;
#ifdef __LP64__
        addr = addr % 0x10000000000ULL;
#endif
        Ditpro_uct_kpm ptr;
        ptr.addr = addr;
        ptr.buffer = buffer;
        ptr.pid = this->pid;
        ptr.size = size;
        ptr.mode = (uint32_t)this->mode;
        long ret = sys::proxy_syscall(__NR_syscall_, __FLAGS, (long)&ptr, __READMEM, 0, 0, 0);
        if (ret == 0) return true;

        SafeKpmOp op;
        op.addr = addr;
        op.buffer = buffer;
        op.size = size;
        long ret2 = sys::proxy_syscall(__NR_syscall_, 0x5, (long)&op, 0, 0, 0, 0);
        return (ret2 == (long)size || ret2 > 0);
    }

    inline bool write(uintptr_t addr, void *buffer, size_t size) {
        if (this->pid <= 0 || addr < 0x1000 || size == 0 || buffer == nullptr) return false;
#ifdef __LP64__
        addr = addr % 0x10000000000ULL;
#endif
        Ditpro_uct_kpm ptr;
        ptr.addr = addr;
        ptr.buffer = buffer;
        ptr.pid = this->pid;
        ptr.size = size;
        ptr.mode = (uint32_t)this->mode;
        long ret = sys::proxy_syscall(__NR_syscall_, __FLAGS, (long)&ptr, __WRITEMEM, 0, 0, 0);
        if (ret == 0) return true;

        SafeKpmOp op;
        op.addr = addr;
        op.buffer = buffer;
        op.size = size;
        long ret2 = sys::proxy_syscall(__NR_syscall_, 0x9, (long)&op, 0, 0, 0, 0);
        return (ret2 == (long)size || ret2 > 0);
    }

    inline int get_pid(const char *name) {
        if (!name) return -1;
        long p = sys::proxy_syscall(__NR_syscall_, __FLAGS, (long)name, __PROCPID, 0, 0, 0);
        if (p > 0) return (int)p;
        return (int)sys::proxy_syscall(__NR_syscall_, 0x401, (long)name, 0, 0, 0, 0);
    }

    // Was fopen(). libc open/fopen are exactly what an anti-cheat hooks, so this
    // now goes through the raw syscall gadget like everything else.
    inline uintptr_t get_module_base(const char *name) {
        if (!name || this->pid <= 0) return 0;

        char filename[64];
        if (snprintf(filename, sizeof(filename), "/proc/%d/maps", this->pid) <= 0) return 0;

        int fd = sys::openat(AT_FDCWD, filename, O_RDONLY);
        if (fd < 0) return 0;

        static char buf[16384];
        size_t tr = 0;
        uintptr_t base = 0;

        while (base == 0) {
            long nr = sys::read(fd, buf + tr, sizeof(buf) - tr - 1);
            if (nr <= 0) break;
            tr += (size_t)nr;
            buf[tr] = '\0';

            char *ls = buf;
            char *keep = nullptr;
            while (true) {
                char *le = ls;
                while (*le && *le != '\n') le++;
                if (!*le) { keep = ls; break; }
                *le = '\0';

                uintptr_t st = 0, en = 0;
                char *p = ls;
                while (*p && *p != '-') { st = st * 16 + hexval(*p); p++; }
                if (*p != '-') { ls = le + 1; continue; }
                p++;
                while (*p && *p != ' ') { en = en * 16 + hexval(*p); p++; }
                while (*p == ' ') p++;

                // r-xp only, sane size, and the name must actually appear
                if (p[0] == 'r' && p[3] == 'p' && en > st && (en - st) < 0x8000000 &&
                    strstr(ls, name) != nullptr) {
                    base = st;
                    break;
                }
                ls = le + 1;
            }
            if (base) break;

            if (keep) {
                size_t rem = tr - (size_t)(keep - buf);
                memmove(buf, keep, rem);
                tr = rem;
            } else {
                tr = 0;
            }
        }
        sys::close(fd);
        return base;
    }
};

inline proKpm g_kpm;

// True only when KPM mode is selected AND the module answered once.
inline bool kpm_available() {
    if (proc::g_mode != proc::MODE_KPM) return false;
    if (!proc::kpm_probed) {
        proc::kpm_probed = true;
        proc::kpm_ready = g_kpm.is_loaded();
    }
    return proc::kpm_ready;
}

inline bool driver_available() {
    return proc::use_driver && driver::fd > 0;
}

// No /proc/[pid]/mem fallback on purpose: nothing ever read from that fd, so
// opening it was pure leak. KPM, then driver, else false.
inline bool mem_read(uint64_t a, void* b, size_t l) {
    if (proc::pid <= 0 || a < 0x1000 || l == 0 || b == nullptr) return false;
    if (proc::g_mode == proc::MODE_KPM) return g_kpm.read(a, b, l);
    if (driver_available()) return driver::read(a, b, l);
    return false;
}

inline bool mem_write(uint64_t a, const void* b, size_t l) {
    if (proc::pid <= 0 || a == 0 || l == 0 || b == nullptr) return false;
    if (proc::g_mode == proc::MODE_KPM) return g_kpm.write(a, const_cast<void*>(b), l);
    if (driver_available()) return driver::write(a, const_cast<void*>(b), l);
    return false;
}

template<typename T> inline T rpm(uint64_t a) { T v{}; mem_read(a, &v, sizeof(T)); return v; }
template<typename T> inline bool wpm(uint64_t a, const T& d) { return mem_write(a, &d, sizeof(T)); }

// oxorany() returns a pointer into a temporary buffer that dies at the end of
// the full-expression. Always copy or measure inside the call.
static inline int oxo_copy(char* dst, int at, const char* src) {
    while (*src) dst[at++] = *src++;
    return at;
}

inline int get_pid() {
    // KPM knows how to resolve a package name in-kernel: no /proc walk at all.
    if (kpm_available()) {
        static const std::string n1 = oxorany("com.dts.freefiremax");
        static const std::string n2 = oxorany("com.dts.freefireth");
        static const std::string n3 = oxorany("com.dts.freefir");
        int p = g_kpm.get_pid(n1.c_str());
        if (p <= 0) p = g_kpm.get_pid(n2.c_str());
        if (p <= 0) p = g_kpm.get_pid(n3.c_str());
        if (p > 0) return p;
    }

    int pfd = sys::openat(AT_FDCWD, oxorany("/proc"), O_RDONLY | O_DIRECTORY);
    if (pfd < 0) return -1;
    char buf[4096];
    while (true) {
        long nr = sys::getdents64(pfd, buf, sizeof(buf));
        if (nr <= 0) break;
        char* p = buf;
        while (p < buf + nr) {
            auto* e = reinterpret_cast<linux_dirent64*>(p);
            if (e->d_type == 4) {
                char* n = e->d_name;
                bool in = true;
                for (char* c = n; *c; c++) if (*c < '0' || *c > '9') { in = false; break; }
                if (in && *n != '\0') {
                    int pid = 0; for (char* c = n; *c; c++) pid = pid * 10 + (*c - '0');
                    char cp[256]; int ps = 0;
                    ps = oxo_copy(cp, ps, oxorany("/proc/"));
                    for (char* c = n; *c; c++) cp[ps++] = *c;
                    ps = oxo_copy(cp, ps, oxorany("/cmdline"));
                    cp[ps] = '\0';
                    int cfd = sys::openat(AT_FDCWD, cp, O_RDONLY);
                    if (cfd >= 0) {
                        char cmd[256] = {0}; long b = sys::read(cfd, cmd, sizeof(cmd) - 1);
                        sys::close(cfd);
                        if (b > 0) {
                            cmd[b] = '\0';
                            if (strstr(cmd, "com.dts.freefiremax") != nullptr ||
                                strstr(cmd, "com.dts.freefireth") != nullptr ||
                                strstr(cmd, "com.dts.freefir") != nullptr) {
                                sys::close(pfd);
                                return pid;
                            }
                        }
                    }
                }
            }
            p += e->d_reclen;
        }
    }
    sys::close(pfd);
    return -1;
}

inline uint64_t get_lib() {
    if (proc::pid <= 0) return 0;

    // KPM: in-kernel module base, maps never opened.
    if (proc::g_mode == proc::MODE_KPM) {
        uintptr_t b = g_kpm.get_module_base(oxorany("libil2cpp.so"));
        if (b > 0x1000) return b;
    }
    // Driver: same, through the driver's own lookup.
    if (driver_available()) {
        uintptr_t b = driver::get_module_base(oxorany("libil2cpp.so"));
        if (b > 0x1000) return b;
    }

    // Last resort only: one-shot maps read over raw syscalls.
    char mp[64]; int ps = 0;
    ps = oxo_copy(mp, ps, oxorany("/proc/"));
    int pid = proc::pid; char pds[16]; int pl = 0; int tm = pid;
    while (tm > 0) { pds[pl++] = '0' + (tm % 10); tm /= 10; }
    for (int i = pl - 1; i >= 0; i--) mp[ps++] = pds[i];
    ps = oxo_copy(mp, ps, oxorany("/maps")); mp[ps] = '\0';
    int mfd = sys::openat(AT_FDCWD, mp, O_RDONLY);
    if (mfd < 0) return 0;
    char buf[8192]; long tr = 0; uint64_t bs = 0;
    while (true) {
        long nr = sys::read(mfd, buf + tr, sizeof(buf) - tr - 1);
        if (nr <= 0) break; tr += nr; buf[tr] = '\0'; char* ls = buf;
        while (true) {
            char* le = ls; while (*le && *le != '\n') le++;
            if (*le == '\0') break; *le = '\0';
            uint64_t st = 0, en = 0; char* pt = ls;
            while (*pt && ((*pt >= '0' && *pt <= '9') || (*pt >= 'a' && *pt <= 'f') || (*pt >= 'A' && *pt <= 'F'))) {
                st = st * 16 + hexval(*pt); pt++;
            }
            if (*pt != '-') goto nl; pt++;
            while (*pt && ((*pt >= '0' && *pt <= '9') || (*pt >= 'a' && *pt <= 'f') || (*pt >= 'A' && *pt <= 'F'))) {
                en = en * 16 + hexval(*pt); pt++;
            }
            while (*pt == ' ') pt++;
            if (pt[0] == 'r' && pt[3] == 'p') {
                while (*pt == ' ') pt++; while (*pt && *pt != '/') pt++;
                if (*pt == '/') {
                    char needle[32];
                    int ll = oxo_copy(needle, 0, oxorany("libil2cpp.so"));
                    char* ph = pt;
                    while (*ph) {
                        bool mt = true;
                        for (int i = 0; i < ll && ph[i]; i++) if (ph[i] != needle[i]) { mt = false; break; }
                        if (mt && (en - st) < 0x8000000) { bs = st; sys::close(mfd); return bs; }
                        ph++;
                    }
                }
            }
        nl: ls = le + 1;
        }
        if (ls < buf + tr) { int rm = (buf + tr) - ls; for (int i = 0; i < rm; i++) buf[i] = ls[i]; tr = rm; } else tr = 0;
    }
    sys::close(mfd);
    return bs;
}

// KPM and driver both need no fd. Opening /proc/[pid]/mem here was the single
// most visible thing the engine did, and nothing ever read from it.
inline void init_mem() {
    if (proc::pid <= 0) return;

    if (proc::fd >= 0) sys::close(proc::fd);
    if (proc::pm >= 0) sys::close(proc::pm);
    proc::fd = -1; proc::pm = -1;

    if (proc::g_mode == proc::MODE_KPM) return;
    if (driver_available()) return;

    char path[128];
    snprintf(path, sizeof(path), oxorany("/proc/%d/mem"), proc::pid);
    proc::fd = sys::openat(AT_FDCWD, path, O_RDONLY);
}

// Liveness probe: reading a byte out of the game beats stat()ing its /proc dir.
inline bool is_pid_alive(int pid) {
    if (pid <= 0) return false;

    if (proc::lib > 0x1000 && proc::g_mode == proc::MODE_KPM) {
        uint32_t probe = 0;
        if (g_kpm.read(proc::lib, &probe, sizeof(probe))) return true;
    }
    if (proc::lib > 0x1000 && driver_available()) {
        uint32_t probe = 0;
        if (driver::read(proc::lib, &probe, sizeof(probe))) return true;
    }

    char path[64];
    snprintf(path, sizeof(path), oxorany("/proc/%d"), pid);
    int pfd = sys::openat(AT_FDCWD, path, O_RDONLY | O_DIRECTORY);
    if (pfd >= 0) { sys::close(pfd); return true; }
    return false;
}

namespace game {
    inline int tick = 0, fail_count = 0, check_tick = 0;

    inline bool valid() {
        if (proc::pid <= 0) {
            static auto last_pid_scan = std::chrono::steady_clock::time_point{};
            const auto scan_now = std::chrono::steady_clock::now();
            // With KPM the lookup is a single syscall, so the 500 ms throttle only
            // needs to apply to the /proc walk fallback.
            if (!kpm_available() &&
                std::chrono::duration_cast<std::chrono::milliseconds>(scan_now - last_pid_scan).count() < 500)
                return false;
            last_pid_scan = scan_now;

            proc::pid = get_pid();
            if (proc::pid <= 0) return false;
            if (proc::g_mode == proc::MODE_KPM) g_kpm.attach(proc::pid);
            else if (proc::use_driver) driver::initialize(proc::pid);
        }

        if (proc::lib == 0) {
            proc::lib = get_lib();
            if (proc::lib != 0) {
                init_mem();
                if (proc::g_mode == proc::MODE_KPM) g_kpm.attach(proc::pid);
                else if (proc::use_driver) driver::initialize(proc::pid);
            }
            return false;
        }

        tick++;
        if (tick >= 10) {
            tick = 0;
            if (!is_pid_alive(proc::pid)) {
                proc::pid = -1; proc::lib = 0;
                return false;
            }
        }
        return true;
    }

    inline void check_lib(uint64_t pm) { check_tick = 0; fail_count = 0; }

    inline void init() {
        proc::pid = get_pid();
        if (proc::pid > 0) {
            if (proc::g_mode == proc::MODE_KPM) g_kpm.attach(proc::pid);
            proc::lib = get_lib();
            if (proc::lib != 0) init_mem();
        }
    }
}
