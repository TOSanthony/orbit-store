/* Generic, format-agnostic storage helpers shared by Files, package
 * installation and the download worker: safe exFAT-storable names, and
 * atomic publish/removal of Orbit's own staging folders. Orbit no longer
 * extracts archives (zip/7z/rar) or builds exFAT images itself; every
 * download is a real .pkg. */
#ifdef ORBIT_DESKTOP
#define _POSIX_C_SOURCE 200809L
#endif
#include "extract.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_PATH_BYTES 512
#define MAX_DEPTH 32

static bool utf8(const unsigned char *p) {
    while (*p) {
        if (*p < 0x80) { p++; continue; }
        int n = *p >= 0xc2 && *p <= 0xdf ? 1 : *p >= 0xe0 && *p <= 0xef ? 2 : *p >= 0xf0 && *p <= 0xf4 ? 3 : 0;
        if (!n) return false;
        /* Reject overlong forms, UTF-16 surrogates and values above U+10FFFF. */
        if ((*p == 0xe0 && p[1] < 0xa0) || (*p == 0xed && p[1] >= 0xa0) ||
            (*p == 0xf0 && p[1] < 0x90) || (*p == 0xf4 && p[1] >= 0x90)) return false;
        for (int i = 1; i <= n; i++)
            if ((p[i] & 0xc0) != 0x80) return false;
        p += n + 1;
    }
    return true;
}
/* Canonicalise in place to a relative path of plain names. '\\' is a Windows
 * separator in some archives and can't be part of an exFAT name. */
static bool safe_path(char *path) {
    for (char *p = path; *p; p++)
        if (*p == '\\') *p = '/';
    while (!strncmp(path, "./", 2)) memmove(path, path + 2, strlen(path + 2) + 1);
    size_t n = strlen(path);
    while (n && path[n - 1] == '/') path[--n] = 0;
    if (!n || n > MAX_PATH_BYTES || path[0] == '/' || !utf8((const unsigned char *)path))
        return false;
    unsigned depth = 0;
    for (const char *part = path;;) {
        const char *end = strchr(part, '/');
        size_t length = end ? (size_t)(end - part) : strlen(part);
        if (!length || length > 255 || (length == 1 && part[0] == '.') ||
            (length == 2 && part[0] == '.' && part[1] == '.') || ++depth > MAX_DEPTH)
            return false;
        for (size_t i = 0; i < length; i++) {
            unsigned char c = (unsigned char)part[i];
            if (c < 32 || c == 127 || strchr("\"*:<>?|", c)) return false;
        }
        if (length >= 7 && !strncmp(part, ".orbit-", 7)) return false; /* Orbit's own names. */
        if (!end) return true;
        part = end + 1;
    }
}
#define PATH_BYTES 1200
/* Orbit's own folder only: never follows links, only descends into real folders. */
static int remove_tree(int parent, const char *name, const char *path, unsigned depth) {
    struct stat st;
    if (fstatat(parent, name, &st, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode)) return unlinkat(parent, name, 0);
    if (depth > MAX_DEPTH + 1) return -1;
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) return -1;
    int rc = -1;
    /* Some filesystems skip names removed during a scan; rescan until empty. */
    for (int pass = 0; pass < 4; pass++) {
        DIR *d = opendir(path);
        if (!d) break;
        struct dirent *e;
        rc = 0;
        while (!rc && (e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            char child[PATH_BYTES];
            if (snprintf(child, sizeof child, "%s/%s", path, e->d_name) >= (int)sizeof child) rc = -1;
            else rc = remove_tree(fd, e->d_name, child, depth + 1);
        }
        closedir(d);
        if (rc) break;
        if (!(rc = unlinkat(parent, name, AT_REMOVEDIR)) || errno != ENOTEMPTY) break;
    }
    close(fd);
    return rc;
}
int extract_remove_tree(int parent, const char *name, const char *path) {
    return remove_tree(parent, name, path, 0);
}
bool extract_name_ok(const char *name) {
    char copy[256];
    if (strlen(name) >= sizeof copy || strchr(name, '/') || strchr(name, '\\')) return false;
    snprintf(copy, sizeof copy, "%s", name);
    return safe_path(copy) && !strcmp(copy, name);
}
int extract_publish_file(int from_dir, const char *from, int to_dir, const char *to) {
    if (!linkat(from_dir, from, to_dir, to, 0)) {
        unlinkat(from_dir, from, 0);
        return 0;
    }
    /* exFAT has no hard links: reserve the name exclusively, then replace only that. */
    if (errno != EPERM && errno != EOPNOTSUPP && errno != ENOSYS) return -1;
    int reserve = openat(to_dir, to, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (reserve < 0) return -1;
    close(reserve);
    if (renameat(from_dir, from, to_dir, to)) {
        int saved = errno;
        unlinkat(to_dir, to, 0);
        errno = saved;
        return -1;
    }
    return 0;
}
