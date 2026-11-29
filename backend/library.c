#include "orbit.h"
#ifdef ORBIT_INSTALL_LAUNCHER
#include "install.h"
#endif
#include <ctype.h>
#include <dirent.h>
#include <openssl/sha.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

/* Bibliothèque: the PKG games Orbit itself finds installed, read the same way an
 * install does -- /user/app and the drives, for a folder with an app.pkg -- with
 * no external tool and no network call. The only mutation is deleting one by
 * uninstalling it from the console (package_platform's install API, in reverse). */
#define LIBRARY_GAMES 4096
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static pthread_t worker;
static bool started, stopping, pending, busy;
static cJSON *games;
static time_t attempted, checked, updated, refreshed;
static char status[24] = "idle", message[256];
static cJSON *command, *last_request, *action_result;

static time_t monotonic_seconds(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec;
}
static void identity(const char *a, const char *b, const char *c, char out[65]) {
    char data[12300];
    unsigned char digest[SHA256_DIGEST_LENGTH];
    snprintf(data, sizeof data, "%s\n%s\n%s", a, b, c);
    SHA256((const unsigned char *)data, strlen(data), digest);
    for (int i = 0; i < SHA256_DIGEST_LENGTH; i++) snprintf(out + i * 2, 3, "%02x", digest[i]);
}
static bool text_field(const cJSON *g, const char *key, size_t max) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(g, key);
    if (!cJSON_IsString(v) || strlen(v->valuestring) > max) return false;
    for (const unsigned char *p = (const unsigned char *)v->valuestring; *p; p++)
        if (*p < 32 || *p == 127) return false;
    return true;
}
static bool title_id(const char *id) {
    if (strlen(id) != 9) return false;
    /* PPSA/CUSA only: a real, user-visible title. Other 4-letter prefixes (e.g. NPXS) are Sony's
     * own network/system content -- installed the same way, but never a home-screen icon. */
    if (strncmp(id, "PPSA", 4) && strncmp(id, "CUSA", 4)) return false;
    for (int i = 4; i < 9; i++)
        if (!isdigit((unsigned char)id[i]))
            return false;
    return true;
}
static void location(const char *path, char *out, size_t cap) {
    const char *p = !strncmp(path, "/mnt/usb", 8) ? path + 8 :
                    !strncmp(path, "/mnt/ext", 8) ? path + 8 : NULL;
    if (!strncmp(path, "/mnt/ext1/", 10))
        copy_text(out, cap, "M.2 SSD");
    else if (p && isdigit((unsigned char)p[0]) && p[1] == '/')
        snprintf(out, cap, "%s %c", path[5] == 'u' ? "USB" : "Extended storage", *p);
    else if (!strncmp(path, "/data/", 6) || !strncmp(path, "/user/", 6))
        copy_text(out, cap, "Console storage");
    else copy_text(out, cap, "Other location");
}
/* Catalogue artwork is optional enrichment, independent of source selection. An
 * empty title, when given, takes the catalogue's name. */
static void add_artwork(cJSON *item, const char *id, char *title, size_t cap) {
    pthread_mutex_lock(&orbit.mutex);
    cJSON *release;
    cJSON_ArrayForEach(release, orbit.catalog)
        if (!strcmp(json_text(release, "titleId"), id)) {
            cJSON_AddStringToObject(item, "cover", json_text(release, "cover"));
            const char *fallback = json_text(release, "coverFallback");
            if (*fallback) cJSON_AddStringToObject(item, "coverFallback", fallback);
            if (title && !*title) copy_text(title, cap, json_text(release, "title"));
            break;
        }
    pthread_mutex_unlock(&orbit.mutex);
}
static const char *const app_roots[] = {"/user/app", "/mnt/ext0/user/app", "/mnt/ext0/ps5/user/app",
                                        "/mnt/ext1/user/app", "/mnt/ext1/ps5/user/app"};
/* Prepended to every path Orbit reads here. Tests point it at a fixture folder. */
static const char *app_prefix(void) {
#ifdef ORBIT_TEST
    return getenv("ORBIT_TEST_APP_ROOT");
#else
    return orbit.desktop ? NULL : "";
#endif
}
static unsigned le16(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }
static uint32_t le32(const unsigned char *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
/* TITLE from a PS4 param.sfo. */
static bool sfo_title(const unsigned char *d, size_t n, char *out, size_t cap) {
    if (n < 20 || memcmp(d, "\0PSF", 4)) return false;
    size_t keys = le32(d + 8), data = le32(d + 12), count = le32(d + 16);
    if (keys > n || data > n || count > (n - 20) / 16) return false;
    for (size_t i = 0; i < count; i++) {
        const unsigned char *e = d + 20 + i * 16;
        size_t key = keys + le16(e), length = le32(e + 4), at = data + (size_t)le32(e + 12);
        if (le16(e + 2) != 0x0204 || key >= n || !memchr(d + key, 0, n - key) ||
            strcmp((const char *)d + key, "TITLE") || at > n || length > n - at) continue;
        size_t used = strnlen((const char *)d + at, length);
        if (used >= cap) used = cap - 1;
        memcpy(out, d + at, used);
        out[used] = 0;
        return true;
    }
    return false;
}
/* The default language's titleName from a PS5 param.json. */
static bool json_title(const unsigned char *d, size_t n, char *out, size_t cap) {
    cJSON *param = cJSON_ParseWithLength((const char *)d, n);
    const cJSON *names = cJSON_GetObjectItemCaseSensitive(param, "localizedParameters");
    const cJSON *names_for = cJSON_GetObjectItemCaseSensitive(names, json_text(names, "defaultLanguage"));
    if (!cJSON_IsObject(names_for)) names_for = cJSON_GetObjectItemCaseSensitive(names, "en-US");
    copy_text(out, cap, json_text(names_for, "titleName"));
    cJSON_Delete(param);
    return *out;
}
/* Keeps a console-supplied name printable and within the Library's 512-byte limit. */
static void clean_title(char *s) {
    for (char *p = s; *p; p++)
        if ((unsigned char)*p < 32 || *p == 127) *p = ' ';
    size_t n = strlen(s);
    if (n > 512) {
        n = 512;
        while (n && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    }
    while (n && s[n - 1] == ' ') n--;
    s[n] = 0;
    char *start = s;
    while (*start == ' ') start++;
    memmove(s, start, strlen(start) + 1);
}
/* The game's name and platform from its param file, wherever the console keeps one. */
static void read_param(const char *prefix, const char *root, const char *id,
                       char *title, size_t cap, const char **platform) {
    char drive[64], folders[4][160];
    size_t drive_length = strlen(root) - strlen("/user/app");
    snprintf(drive, sizeof drive, "%.*s", (int)drive_length, root);
    snprintf(folders[0], sizeof folders[0], "%s/user/appmeta/%s", drive, id);
    snprintf(folders[1], sizeof folders[1], "/user/appmeta/%s", id);
    snprintf(folders[2], sizeof folders[2], "/user/appmeta/external/%s", id);
    snprintf(folders[3], sizeof folders[3], "%s/%s/sce_sys", root, id);
    for (size_t i = 0; i < 4; i++)
        for (int ps5 = 1; ps5 >= 0; ps5--) {
            char path[4096];
            unsigned char *data = NULL;
            size_t length = 0;
            snprintf(path, sizeof path, "%s%s/%s", prefix, folders[i], ps5 ? "param.json" : "param.sfo");
            if (read_regular_file(path, 1024 * 1024, &data, &length)) continue;
            *title = 0;
            bool found = ps5 ? json_title(data, length, title, cap) : sfo_title(data, length, title, cap);
            free(data);
            clean_title(title);
            if (found && *title) {
                if (!strcmp(*platform, "unknown")) *platform = ps5 ? "ps5" : "ps4";
                return;
            }
        }
    *title = 0;
}
static void add_installed_packages(cJSON *rows) {
    const char *prefix = app_prefix();
    if (!prefix) return;
    for (size_t r = 0; r < sizeof app_roots / sizeof *app_roots; r++) {
        char folder[4096];
        snprintf(folder, sizeof folder, "%s%s", prefix, app_roots[r]);
        DIR *dir = opendir(folder);
        if (!dir) continue;
        struct dirent *entry;
        while ((entry = readdir(dir)) && cJSON_GetArraySize(rows) < LIBRARY_GAMES) {
            const char *id = entry->d_name;
            if (!title_id(id)) continue;
            bool listed = false;
            const cJSON *row;
            cJSON_ArrayForEach(row, rows)
                if (!strcmp(json_text(row, "titleId"), id)) { listed = true; break; }
            char path[4096], file[4096];
            struct stat st;
            snprintf(path, sizeof path, "%s/%s/app.pkg", app_roots[r], id);
            snprintf(file, sizeof file, "%s%s", prefix, path);
            if (listed || stat(file, &st) || !S_ISREG(st.st_mode)) continue;
            const char *platform = !strncmp(id, "CUSA", 4) ? "ps4" : !strncmp(id, "PPSA", 4) ? "ps5" : "unknown";
            char title[1024], key[65], where[64];
            read_param(prefix, app_roots[r], id, title, sizeof title, &platform);
            cJSON *item = cJSON_CreateObject();
            cJSON_AddStringToObject(item, "titleId", id);
            cJSON_AddStringToObject(item, "title", title);
            cJSON_AddStringToObject(item, "platform", platform);
            cJSON_AddStringToObject(item, "format", "PKG");
            cJSON_AddStringToObject(item, "path", path);
            identity(id, path, "PKG", key);
            cJSON_AddStringToObject(item, "sourceKey", key);
            cJSON_AddNumberToObject(item, "sizeBytes", (double)st.st_size);
            location(path, where, sizeof where);
            cJSON_AddStringToObject(item, "location", where);
            add_artwork(item, id, title, sizeof title);
            /* No param file: the catalogue's name, else the title ID. */
            cJSON_ReplaceItemInObjectCaseSensitive(item, "title", cJSON_CreateString(*title ? title : id));
            cJSON_AddItemToArray(rows, item);
        }
        closedir(dir);
    }
}
static void result_message(const char *state, const char *text) {
    pthread_mutex_lock(&lock);
    cJSON_ReplaceItemInObjectCaseSensitive(action_result, "state", cJSON_CreateString(state));
    cJSON_ReplaceItemInObjectCaseSensitive(action_result, "message", cJSON_CreateString(text));
    pthread_mutex_unlock(&lock);
}
static void execute_delete(const cJSON *input) {
    const char *id = json_text(input, "titleId"), *source_key = json_text(input, "sourceKey");
    result_message("running", "Deleting\xE2\x80\xA6");
    char error[256] = {0};
    pthread_mutex_lock(&lock);
    bool found = false;
    const cJSON *row;
    cJSON_ArrayForEach(row, games)
        if (!strcmp(json_text(row, "titleId"), id) && !strcmp(json_text(row, "sourceKey"), source_key)) { found = true; break; }
    pthread_mutex_unlock(&lock);
    if (!found) {
        copy_text(error, sizeof error, "This game is no longer listed. Go back to see the current list.");
    } else {
#ifdef ORBIT_INSTALL_LAUNCHER
        if (orbit_uninstall_title(id) != 0)
            copy_text(error, sizeof error, "The console could not uninstall this game. Nothing was deleted.");
#endif
    }
    if (!*error) {
        pthread_mutex_lock(&lock);
        pending = true;
        pthread_cond_signal(&changed);
        pthread_mutex_unlock(&lock);
    }
    result_message(*error ? "error" : "complete", *error ? error : "Game uninstalled and deleted.");
}
static void *run(void *unused) {
    (void)unused;
    pthread_mutex_lock(&lock);
    while (!stopping) {
        if (command) {
            cJSON *input = command;
            command = NULL;
            pthread_mutex_unlock(&lock);
            execute_delete(input);
            cJSON_Delete(input);
            pthread_mutex_lock(&lock);
            continue;
        }
        if (!pending) {
            pthread_cond_wait(&changed, &lock);
            continue;
        }
        pending = false;
        busy = true;
        pthread_mutex_unlock(&lock);
        cJSON *next = cJSON_CreateArray();
        add_installed_packages(next);
        pthread_mutex_lock(&lock);
        checked = updated = time(NULL);
        refreshed = monotonic_seconds();
        cJSON_Delete(games);
        games = next;
        copy_text(status, sizeof status, "ready");
        message[0] = 0;
        busy = false;
    }
    pthread_mutex_unlock(&lock);
    return NULL;
}
int library_start(void) {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, ORBIT_THREAD_STACK);
    pthread_mutex_lock(&lock);
    int rc = pthread_create(&worker, &attr, run, NULL);
    started = !rc;
    pthread_mutex_unlock(&lock);
    pthread_attr_destroy(&attr);
    return rc;
}
void library_stop(void) {
    pthread_mutex_lock(&lock);
    stopping = true;
    pthread_cond_signal(&changed);
    pthread_mutex_unlock(&lock);
    if (started) pthread_join(worker, NULL);
    pthread_mutex_lock(&lock);
    started = false;
    cJSON_Delete(games);
    games = NULL;
    cJSON_Delete(command); cJSON_Delete(last_request); cJSON_Delete(action_result);
    command = last_request = action_result = NULL;
    pthread_mutex_unlock(&lock);
}
cJSON *library_snapshot(bool refresh) {
    pthread_mutex_lock(&lock);
    time_t now = monotonic_seconds();
    if (started && !stopping && !busy && !pending &&
        (!attempted || now - attempted >= (refresh ? 5 : 30))) {
        pending = true;
        attempted = now;
        pthread_cond_signal(&changed);
    }
    cJSON *out = cJSON_CreateObject();
    cJSON_AddStringToObject(out, "status", started ? status : "unavailable");
    cJSON_AddStringToObject(out, "message", started ? message : "Library is unavailable. Restart Orbit to try again.");
    cJSON_AddBoolToObject(out, "busy", busy || pending);
    cJSON_AddBoolToObject(out, "stale", updated && (strcmp(status, "ready") || now - refreshed >= 30));
    cJSON_AddNumberToObject(out, "checkedAt", (double)checked);
    cJSON_AddNumberToObject(out, "updatedAt", (double)updated);
    cJSON_AddNumberToObject(out, "refreshAfter", attempted && now - attempted < 5 ? 5 - (now - attempted) : 0);
    cJSON_AddItemToObject(out, "games", games ? cJSON_Duplicate(games, true) : cJSON_CreateArray());
    cJSON_AddItemToObject(out, "action", action_result ? cJSON_Duplicate(action_result, true) : cJSON_CreateNull());
    pthread_mutex_unlock(&lock);
    return out;
}
int library_action(const cJSON *input, char *error, size_t cap) {
    const char *action = json_text(input, "action"), *id = json_text(input, "titleId");
    const char *request = json_text(input, "requestId");
    if (strcmp(action, "delete") || !text_field(input, "requestId", 64) || strlen(request) < 8 ||
        !title_id(id) || !text_field(input, "sourceKey", 64) || strlen(json_text(input, "sourceKey")) != 64) {
        copy_text(error, cap, "Expected a supported action and its current Library identifiers."); return 400;
    }
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(input, "confirmed"))) {
        copy_text(error, cap, "Confirm this action first."); return 400;
    }
    pthread_mutex_lock(&lock);
    int code = 202;
    if (!started || stopping) { code = 503; copy_text(error, cap, "Library is unavailable."); }
    else if (!strcmp(request, json_text(last_request, "requestId"))) {
        if (!cJSON_Compare(input, last_request, true)) { code = 409; copy_text(error, cap, "This request ID was already used for another action."); }
    } else if (command || !strcmp(json_text(action_result, "state"), "running") ||
               !strcmp(json_text(action_result, "state"), "queued")) {
        code = 409; copy_text(error, cap, "Another Library operation is in progress. Wait for it to finish.");
    } else if (strcmp(status, "ready")) {
        code = 409; copy_text(error, cap, "Library isn't ready yet. Try again in a moment.");
    } else {
        command = cJSON_Duplicate(input, true);
        cJSON_Delete(last_request); last_request = cJSON_Duplicate(input, true);
        cJSON_Delete(action_result); action_result = cJSON_CreateObject();
        cJSON_AddStringToObject(action_result, "id", request);
        cJSON_AddStringToObject(action_result, "action", action);
        cJSON_AddStringToObject(action_result, "titleId", id);
        cJSON_AddStringToObject(action_result, "state", "queued");
        cJSON_AddStringToObject(action_result, "message", "Waiting to start\xE2\x80\xA6");
        pthread_cond_signal(&changed);
    }
    pthread_mutex_unlock(&lock);
    return code;
}
/* Files put a game's PKG install folder in place itself (a computer transfer, not
 * an Orbit download): ask for a prompt re-scan so Bibliothèque picks it up. */
void library_auto_scan(void) {
    pthread_mutex_lock(&lock);
    if (started && !stopping) { pending = true; pthread_cond_signal(&changed); }
    pthread_mutex_unlock(&lock);
}
