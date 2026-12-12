#include "../../includes/Memory/KernelTools.h"
#include <sys/prctl.h>
#include <sys/fcntl.h>
#include <sys/ioctl.h>
#include <stdlib.h>
#include <stdio.h>
#include <dirent.h>
#include <unistd.h>
#include <ctype.h>
#include <time.h>
#include <sys/stat.h>
#include <string.h>

namespace driver {
    int fd = -1;
    pid_t pid = -1;

    static char *driver_path() {
        const char *dev_path = "/dev";

        // XOR-obfuscated driver device names decoded safely into persistent local stack memory
        static const unsigned char enc_wanbai[]   = { 'w'^0x4B, 'a'^0x4B, 'n'^0x4B, 'b'^0x4B, 'a'^0x4B, 'i'^0x4B, 0 };
        static const unsigned char enc_checkme[]  = { 'C'^0x4B, 'h'^0x4B, 'e'^0x4B, 'c'^0x4B, 'k'^0x4B, 'M'^0x4B, 'e'^0x4B, 0 };
        static const unsigned char enc_ckanri[]   = { 'C'^0x4B, 'k'^0x4B, 'a'^0x4B, 'n'^0x4B, 'r'^0x4B, 'i'^0x4B, 0 };
        static const unsigned char enc_lanran[]   = { 'l'^0x4B, 'a'^0x4B, 'n'^0x4B, 'r'^0x4B, 'a'^0x4B, 'n'^0x4B, 0 };
        static const unsigned char enc_video188[] = { 'v'^0x4B, 'i'^0x4B, 'd'^0x4B, 'e'^0x4B, 'o'^0x4B, '1'^0x4B, '8'^0x4B, '8'^0x4B, 0 };

        char n_wanbai[16], n_checkme[16], n_ckanri[16], n_lanran[16], n_video188[16];
        for (int j = 0; enc_wanbai[j]; j++) n_wanbai[j] = enc_wanbai[j] ^ 0x4B; n_wanbai[6] = 0;
        for (int j = 0; enc_checkme[j]; j++) n_checkme[j] = enc_checkme[j] ^ 0x4B; n_checkme[7] = 0;
        for (int j = 0; enc_ckanri[j]; j++) n_ckanri[j] = enc_ckanri[j] ^ 0x4B; n_ckanri[6] = 0;
        for (int j = 0; enc_lanran[j]; j++) n_lanran[j] = enc_lanran[j] ^ 0x4B; n_lanran[6] = 0;
        for (int j = 0; enc_video188[j]; j++) n_video188[j] = enc_video188[j] ^ 0x4B; n_video188[8] = 0;

        const char *files[] = { n_wanbai, n_checkme, n_ckanri, n_lanran, n_video188 };

        // 1. Direct fast-path check: Check if any known /dev/<driver> exists directly
        for (int i = 0; i < 5; i++) {
            char candidate[64];
            snprintf(candidate, sizeof(candidate), "%s/%s", dev_path, files[i]);
            if (access(candidate, F_OK) == 0) {
                return strdup(candidate);
            }
        }

        // 2. Directory scan fallback (for dynamic device names or hidden nodes)
        DIR *dir = opendir(dev_path);
        if (dir == NULL) {
            return NULL;
        }

        struct dirent *entry;
        char *file_path = NULL;
        while ((entry = readdir(dir)) != NULL) {
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
                continue;
            }

            size_t path_length = strlen(dev_path) + strlen(entry->d_name) + 2;
            file_path = (char *)malloc(path_length);
            snprintf(file_path, path_length, "%s/%s", dev_path, entry->d_name);
            for (int i = 0; i < 5; i++) {
                if (strcmp(entry->d_name, files[i]) == 0) {
                    closedir(dir);
                    return file_path;
                }
            }

            struct stat file_info;
            if (stat(file_path, &file_info) < 0) {
                free(file_path);
                file_path = NULL;
                continue;
            }

            if ((S_ISCHR(file_info.st_mode) || S_ISBLK(file_info.st_mode))
                && strchr(entry->d_name, '_') == NULL && strchr(entry->d_name, '-') == NULL && strchr(entry->d_name, ':') == NULL) {

                if (strcmp(entry->d_name, "lpm") == 0 || strcmp(entry->d_name, "stdin") == 0 || strcmp(entry->d_name, "stdout") == 0
                    || strcmp(entry->d_name, "stderr") == 0) {
                    free(file_path);
                    file_path = NULL;
                    continue;
                }

                struct tm tm_buf{};
                if (!localtime_r(&file_info.st_ctime, &tm_buf)) {
                    free(file_path);
                    file_path = NULL;
                    continue;
                }
                int file_year = tm_buf.tm_year + 1900;
                if (file_year <= 1980) {
                    free(file_path);
                    file_path = NULL;
                    continue;
                }

                if (file_info.st_atime == file_info.st_ctime) {
                    if ((file_info.st_mode & S_IFMT) == 8192 && file_info.st_size == 0
                        && file_info.st_gid == 0 && file_info.st_uid == 0 && strlen(entry->d_name) <= 9) {
                        closedir(dir);
                        return file_path;
                    }
                }
            }
            free(file_path);
            file_path = NULL;
        }
        closedir(dir);
        return NULL;
    }

    void c_driver() {
        if (fd > 0) return;
        char *device_name = driver_path();
        if (device_name) {
            fd = open(device_name, O_RDWR);
            free(device_name);
        }
    }

    void close_c_driver() {
        if (fd > 0) {
            close(fd);
            fd = -1;
        }
    }

    void initialize(pid_t _pid) {
        pid = _pid;
    }

    bool init_key(const char *key) {
        if (fd == -1) return false;
        char buf[0x100];
        strncpy(buf, key, sizeof(buf));
        return ioctl(fd, OP_INIT_KEY, buf) == 0;
    }

    bool read(uintptr_t addr, void *buffer, size_t size) {
        if (fd == -1 || pid == -1) return false;
        COPY_MEMORY cm;
#ifdef __LP64__
        addr = addr % 0x10000000000ULL;
#endif
        cm.pid = pid;
        cm.addr = addr;
        cm.buffer = buffer;
        cm.size = size;

        return ioctl(fd, OP_READ_MEM, &cm) == 0;
    }

    bool write(uintptr_t addr, void *buffer, size_t size) {
        if (fd == -1 || pid == -1) return false;
        COPY_MEMORY cm;
#ifdef __LP64__
        addr = addr % 0x10000000000ULL;
#endif
        cm.pid = pid;
        cm.addr = addr;
        cm.buffer = buffer;
        cm.size = size;

        return ioctl(fd, OP_WRITE_MEM, &cm) == 0;
    }

    uintptr_t get_module_base(const char *name) {
        if (pid == -1) return 0;
        char filename[64];
        snprintf(filename, sizeof(filename), "/proc/%d/maps", pid);
        FILE *fp = fopen(filename, "rt");
        uintptr_t addr = 0;
        if (fp) {
            char buffer[1024];
            while (fgets(buffer, sizeof(buffer), fp)) {
                if (strstr(buffer, name)) {
                    addr = (uintptr_t)strtoul(buffer, NULL, 16);
                    break;
                }
            }
            fclose(fp);
        }
        return addr;
    }
}