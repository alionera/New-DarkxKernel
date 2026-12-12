#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <sys/types.h>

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

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: launcher <elf> [args...]\n"); return 2; }

    int src = open(argv[1], O_RDONLY);
    if (src < 0) { perror("open"); return 3; }

    int fd = (int)syscall(SYS_memfd_create, "x", 0);
    if (fd < 0) { perror("memfd_create"); return 4; }

    if (copy_all(fd, src) != 0) { perror("copy"); return 5; }
    close(src);
    lseek(fd, 0, SEEK_SET);

    // parent exits so the caller's shell does not wait
    if (fork() > 0) return 0;
    setsid();
    if (fork() > 0) return 0;

    // argv[0] of the child stays the path, main() rewrites it anyway
    char **child_argv = &argv[1];
    syscall(SYS_execveat, fd, "", child_argv, environ, AT_EMPTY_PATH);

    perror("execveat");
    return 6;
}
