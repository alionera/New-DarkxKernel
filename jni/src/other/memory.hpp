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
    enum MemoryMode {
        MODE_RT = 0,
        MODE_KPM = 1
    };

    inline int pid = -1;
    inline uint64_t lib = 0;
    inline int fd = -1;
    inline int pm = -1;
    inline bool use_driver = false;
    inline MemoryMode g_mode = MODE_RT;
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
        // Test 1: CALLFUNC_1 test hook (returns >= 0 if ditpro KPM hook is active)
        long ret1 = sys::proxy_syscall(__NR_syscall_, __FLAGS, (long)"test", __CALLFUNC_1, 0, 0, 0);
        if (ret1 >= 0) return true;
        // Test 2: get_pid of "init" (returns PID 1 if active)
        long ret2 = sys::proxy_syscall(__NR_syscall_, __FLAGS, (long)"init", __PROCPID, 0, 0, 0);
        if (ret2 > 0) return true;
        // Test 3: Legacy ping fallback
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
        addr = addr % 0x10000000000ULL; // Strip ARM64 PAC/TBI tags
#endif

        // Primary: ditPro KPM exact protocol
        Ditpro_uct_kpm ptr;
        ptr.addr = addr;
        ptr.buffer = buffer;
        ptr.pid = this->pid;
        ptr.size = size;
        ptr.mode = (uint32_t)this->mode;
        long ret = sys::proxy_syscall(__NR_syscall_, __FLAGS, (long)&ptr, __READMEM, 0, 0, 0);
        if (ret == 0) return true;

        // Fallback: SafeKpmOp protocol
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

        // Primary: ditPro KPM exact protocol
        Ditpro_uct_kpm ptr;
        ptr.addr = addr;
        ptr.buffer = buffer;
        ptr.pid = this->pid;
        ptr.size = size;
        ptr.mode = (uint32_t)this->mode;
        long ret = sys::proxy_syscall(__NR_syscall_, __FLAGS, (long)&ptr, __WRITEMEM, 0, 0, 0);
        if (ret == 0) return true;

        // Fallback: SafeKpmOp protocol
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

    inline uintptr_t get_module_base(const char *name) {
        if (!name || this->pid <= 0) return 0;
        char filename[64];
        char line[1024];
        snprintf(filename, sizeof(filename), "/proc/%d/maps", this->pid);
        FILE *fp = fopen(filename, "r");
        if (fp) {
            while (fgets(line, sizeof(line), fp)) {
                if (strstr(line, name)) {
                    uintptr_t addr = (uintptr_t)strtoul(line, NULL, 16);
                    if (addr == 0x8000) addr = 0;
                    fclose(fp);
                    return addr;
                }
            }
            fclose(fp);
        }
        return 0;
    }
};

inline proKpm g_kpm;

// Pure RT Driver & KPM Memory Engine (Zero detected /proc/[pid]/mem or vm_readv fallbacks)
inline bool mem_read(uint64_t a, void* b, size_t l) {
    if (proc::pid <= 0 || a < 0x1000 || l == 0 || b == nullptr) return false;
    if (proc::g_mode == proc::MODE_KPM) {
        return g_kpm.read(a, b, l);
    } else {
        if (proc::use_driver && driver::fd > 0) return driver::read(a, b, l);
        return false;
    }
}

inline bool mem_write(uint64_t a, const void* b, size_t l) {
    if (proc::pid <= 0 || a == 0 || l == 0 || b == nullptr) return false;
    if (proc::g_mode == proc::MODE_KPM) {
        return g_kpm.write(a, const_cast<void*>(b), l);
    } else {
        if (proc::use_driver && driver::fd > 0) return driver::write(a, const_cast<void*>(b), l);
        return false;
    }
}

template<typename T> inline T rpm(uint64_t a) { T v{}; mem_read(a, &v, sizeof(T)); return v; }
template<typename T> inline bool wpm(uint64_t a, const T& d) { return mem_write(a, &d, sizeof(T)); }

// oxorany() hands back a pointer into the temporary object's own buffer. That
// buffer dies at the end of the full-expression, so storing the pointer in a
// variable and reading it on a later statement is a dangling read (it silently
// broke /proc scanning and module lookup). Always copy or measure it inside a
// call, as these helpers do.
static inline int oxo_copy(char* dst, int at, const char* src) {
    while (*src) dst[at++] = *src++;
    return at;
}

inline int get_pid() {

    // Proc scan: matches com.dts.freefiremax, com.dts.freefireth, etc.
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
    char mp[64]; int ps = 0;
    ps = oxo_copy(mp, ps, oxorany("/proc/"));
    int pid = proc::pid; char pds[16]; int pl = 0; int tm = pid;
    while (tm > 0) { pds[pl++] = '0' + (tm % 10); tm /= 10; }
    for (int i = pl - 1; i >= 0; i--) mp[ps++] = pds[i];
    ps = oxo_copy(mp, ps, oxorany("/maps")); mp[ps] = '\0';
    int mfd = sys::openat(AT_FDCWD, mp, O_RDONLY);
    if (mfd < 0) mfd = open(mp, O_RDONLY);
    if (mfd < 0) {
        uintptr_t dbase = driver::get_module_base(oxorany("libil2cpp.so"));
        if (dbase > 0x1000) return dbase;
        return 0;
    }
    char buf[8192]; long tr = 0; uint64_t bs = 0;
    while (true) {
        long nr = sys::read(mfd, buf + tr, sizeof(buf) - tr - 1);
        if (nr <= 0) break; tr += nr; buf[tr] = '\0'; char* ls = buf;
        while (true) {
            char* le = ls; while (*le && *le != '\n') le++;
            if (*le == '\0') break; *le = '\0';
            uint64_t st = 0, en = 0; char* pt = ls;
            while (*pt && ((*pt >= '0' && *pt <= '9') || (*pt >= 'a' && *pt <= 'f') || (*pt >= 'A' && *pt <= 'F'))) {
                uint64_t v = (*pt <= '9') ? (*pt - '0') : ((*pt >= 'a') ? (*pt - 'a' + 10) : (*pt - 'A' + 10));
                st = st * 16 + v; pt++;
            }
            if (*pt != '-') goto nl; pt++;
            while (*pt && ((*pt >= '0' && *pt <= '9') || (*pt >= 'a' && *pt <= 'f') || (*pt >= 'A' && *pt <= 'F'))) {
                uint64_t v = (*pt <= '9') ? (*pt - '0') : ((*pt >= 'a') ? (*pt - 'a' + 10) : (*pt - 'A' + 10));
                en = en * 16 + v; pt++;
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

inline void init_mem() {
    if (proc::pid <= 0) return;

    if (proc::fd >= 0) sys::close(proc::fd);
    if (proc::pm >= 0) sys::close(proc::pm);
    proc::fd = -1; proc::pm = -1;

    char path[128];
    snprintf(path, sizeof(path), oxorany("/proc/%d/mem"), proc::pid);
    proc::fd = sys::openat(AT_FDCWD, path, O_RDONLY);
    if (proc::fd < 0) proc::fd = open(path, O_RDONLY);
}

inline bool is_pid_alive(int pid) {
    if (pid <= 0) return false;
    char path[64];
    snprintf(path, sizeof(path), oxorany("/proc/%d"), pid);
    int pfd = sys::openat(AT_FDCWD, path, O_RDONLY | O_DIRECTORY);
    if (pfd >= 0) {
        sys::close(pfd);
        return true;
    }
    return false;
}

namespace game {
    inline int tick = 0, fail_count = 0, check_tick = 0;
    inline bool valid() {
        if (proc::pid <= 0) {
            // get_pid() walks /proc and opens every cmdline. This runs from the
            // 60fps render loop, so only rescan at a sane cadence while the
            // game is not running instead of hammering the filesystem.
            static auto last_pid_scan = std::chrono::steady_clock::time_point{};
            const auto scan_now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(scan_now - last_pid_scan).count() < 500)
                return false;
            last_pid_scan = scan_now;

            proc::pid = get_pid();
            if (proc::pid <= 0) return false;
            if (proc::g_mode == proc::MODE_RT && proc::use_driver) {
                driver::initialize(proc::pid);
            } else if (proc::g_mode == proc::MODE_KPM) {
                g_kpm.attach(proc::pid);
            }
        }

        if (proc::lib == 0) {
            proc::lib = get_lib();
            if (proc::lib != 0) {
                init_mem();
                if (proc::g_mode == proc::MODE_RT && proc::use_driver) {
                    driver::initialize(proc::pid);
                } else if (proc::g_mode == proc::MODE_KPM) {
                    g_kpm.attach(proc::pid);
                }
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
    inline void check_lib(uint64_t pm) {
        check_tick = 0;
        fail_count = 0;
    }
    inline void init() { proc::pid = get_pid(); if (proc::pid > 0) { proc::lib = get_lib(); if (proc::lib != 0) init_mem(); } }
}