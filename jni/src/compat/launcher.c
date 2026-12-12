#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <sys/types.h>

#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#endif
#ifndef MFD_EXEC
#define MFD_EXEC 0x0010U
#endif
#ifndef AT_EMPTY_PATH
#define AT_EMPTY_PATH 0x1000
#endif

static int copy_all(int dst, int src) {
    char b[65536];
    ssize_t n;
    while ((n = read(src, b, sizeof b)) > 0) {
        ssize_t off = 0;
        while (off < n) {
            ssize_t w = write(dst, b + off, (size_t)(n - off));
            if (w <= 0) return -1;
            off += w;
        }
    }
    return n < 0 ? -1 : 0;
}

// Android 14+ ka kernel memfd ko default non-executable banata hai
// (vm.memfd_noexec). MFD_EXEC chahiye. Purane kernel MFD_EXEC ko unknown bit
// samajh ke EINVAL dete hain, isliye neeche fallback chain hai.
static int make_memfd(void) {
    int fd = (int)syscall(SYS_memfd_create, "x", MFD_CLOEXEC | MFD_EXEC);
    if (fd < 0 && errno == EINVAL) fd = (int)syscall(SYS_memfd_create, "x", MFD_CLOEXEC);
    if (fd < 0 && errno == EINVAL) fd = (int)syscall(SYS_memfd_create, "x", 0);
    return fd;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: launcher <elf> [--rm] [args...]\n"); return 2; }

    int src = open(argv[1], O_RDONLY | O_CLOEXEC);
    if (src < 0) { perror("open"); return 3; }

    int fd = make_memfd();
    if (fd < 0) { perror("memfd_create"); return 4; }

    if (copy_all(fd, src) != 0) { perror("copy"); return 5; }
    close(src);
    lseek(fd, 0, SEEK_SET);

    // --rm: disk par binary chhodo mat. Data memfd mein already hai.
    int removed = 0;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--rm") == 0) {
            if (unlink(argv[1]) == 0) removed = 1;
            break;
        }
    }

    // _exit, not return: parent ka stdio buffer double-flush na ho.
    if (fork() > 0) _exit(0);
    setsid();
    if (fork() > 0) _exit(0);

    char **child_argv = &argv[1];
    syscall(SYS_execveat, fd, "", child_argv, environ, AT_EMPTY_PATH);

    // Kernel 3.19 se purana, ya SELinux ne execveat rok diya.
    if (errno == ENOSYS || errno == EINVAL || errno == EPERM || errno == EACCES) {
        char p[64];
        snprintf(p, sizeof(p), "/proc/self/fd/%d", fd);
        execve(p, child_argv, environ);
    }
    if (!removed) execve(argv[1], child_argv, environ);

    perror("execveat");
    return 6;
}
