/* HapticDiagScan v1.0.3 - pure C, no Foundation. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>

static FILE *g = NULL;
static long g_lines = 0;
static const long MAX_LINES = 12000;

static void P(const char *fmt, ...)
{
    if (!g) return;
    if (g_lines > MAX_LINES) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g, fmt, ap);
    va_end(ap);
    fputc('\n', g);
    fflush(g);
    g_lines++;
}

static const char *KW[] = { "vibrat", "vibr", "hapt", "taptic", "feedback", "forcefeel", "motor", "actuat" };
static const int NKW = (int)(sizeof(KW) / sizeof(KW[0]));

static int find_ci(const char *buf, size_t len, const char *needle, size_t from, size_t *pos)
{
    size_t nl = strlen(needle);
    if (len < nl) return 0;
    for (size_t i = from; i + nl <= len; i++) {
        size_t j = 0;
        while (j < nl) {
            char a = buf[i + j], b = needle[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (a != b) break;
            j++;
        }
        if (j == nl) { *pos = i; return 1; }
    }
    return 0;
}

static char *read_file(const char *path, size_t *out_len, long cap)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) { close(fd); return NULL; }
    size_t sz = (size_t)st.st_size;
    if (sz == 0) { close(fd); return NULL; }
    if (cap > 0 && sz > (size_t)cap) sz = (size_t)cap;
    char *buf = (char *)malloc(sz);
    if (!buf) { close(fd); return NULL; }
    size_t got = 0;
    while (got < sz) {
        ssize_t r = read(fd, buf + got, sz - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    if (got == 0) { free(buf); return NULL; }
    *out_len = got;
    return buf;
}

static void put_window(const char *tag, const char *name, const char *buf, size_t len, size_t pos, size_t back, size_t fwd)
{
    char win[320];
    size_t start = pos > back ? pos - back : 0;
    size_t n = 0;
    for (size_t i = start; i < len && n < sizeof(win) - 1 && (i - pos) < fwd + back; i++) {
        char c = buf[i];
        if (c < 32 || c > 126) c = '.';
        win[n++] = c;
    }
    win[n] = 0;
    P("[%s] %s @%ld : %s", tag, name, (long)pos, win);
}

static void scan_blob(const char *tag, const char *path, long cap, int max_per_kw, size_t back, size_t fwd)
{
    size_t len = 0;
    char *buf = read_file(path, &len, cap);
    if (!buf) { P("[%s] %s <missing or empty>", tag, path); return; }
    P("[%s] %s size=%ld", tag, path, (long)len);
    for (int k = 0; k < NKW; k++) {
        size_t pos = 0;
        int shown = 0;
        while (shown < max_per_kw && find_ci(buf, len, KW[k], pos, &pos)) {
            put_window(tag, path, buf, len, pos, back, fwd);
            shown++;
            pos += 1;
            if (g_lines > MAX_LINES) break;
        }
    }
    free(buf);
}

static void hexdump(const char *path, int max_bytes)
{
    size_t len = 0;
    char *buf = read_file(path, &len, 0);
    if (!buf) { P("[HEX] %s <missing>", path); return; }
    P("[HEX] %s size=%ld", path, (long)len);
    for (int i = 0; i < (int)len && i < max_bytes; i++) {
        char line[128];
        int n = 0;
        n += snprintf(line + n, sizeof(line) - n, "[HEX]  %04x ", i);
        for (int j = 0; j < 16 && i + j < (int)len; j++) {
            n += snprintf(line + n, sizeof(line) - n, "%02x ", (unsigned char)buf[i + j]);
        }
        while (n < 56) line[n++] = ' ';
        for (int j = 0; j < 16 && i + j < (int)len; j++) {
            char c = buf[i + j];
            if (c < 32 || c > 126) c = '.';
            n += snprintf(line + n, sizeof(line) - n, "%c", c);
        }
        line[n] = 0;
        P("%s", line);
        i += 15;
    }
    free(buf);
}

static void scan_dir(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d) { P("[PREF] %s <missing>", dir); return; }
    P("[PREF] open %s", dir);
    struct dirent *e;
    int files = 0, hits = 0;
    while ((e = readdir(d)) != NULL) {
        if (g_lines > MAX_LINES) break;
        const char *n = e->d_name;
        size_t l = strlen(n);
        if (l < 7 || strcmp(n + l - 6, ".plist") != 0) continue;
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", dir, n);
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (st.st_size > 16 * 1024 * 1024) { P("[F] %s skip-big", n); continue; }
        P("[F] %s size=%lld", n, (long long)st.st_size);
        size_t got = 0;
        char *buf = read_file(path, &got, 0);
        if (!buf) continue;
        files++;
        for (int k = 0; k < NKW; k++) {
            size_t pos = 0;
            int shown = 0;
            while (shown < 8 && find_ci(buf, got, KW[k], pos, &pos)) {
                put_window("VAL", n, buf, got, pos, 90, 150);
                hits++;
                shown++;
                pos += 1;
                if (g_lines > MAX_LINES) break;
            }
        }
        free(buf);
    }
    closedir(d);
    P("[PREF] done %s files=%d hits=%d", dir, files, hits);
}

static int name_has_kw(const char *n)
{
    for (int k = 0; k < NKW; k++) {
        if (find_ci(n, strlen(n), KW[k], 0, &(size_t){0})) return 1;
    }
    return 0;
}

static void list_dir(const char *dir, int filter)
{
    DIR *d = opendir(dir);
    if (!d) { P("[DIR] %s <missing>", dir); return; }
    P("[DIR] %s%s", dir, filter ? " (filtered)" : "");
    struct dirent *e;
    int shown = 0, total = 0;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        total++;
        if (filter && !name_has_kw(e->d_name)) continue;
        P("[DIR]   %s", e->d_name);
        shown++;
    }
    closedir(d);
    if (filter) P("[DIR]   (total entries=%d, shown=%d)", total, shown);
}

static void check_path(const char *path)
{
    struct stat st;
    if (stat(path, &st) == 0) P("[EXIST] %s (%lld bytes)", path, (long long)st.st_size);
    else P("[EXIST] %s <not present>", path);
}

static void dump_packages(void)
{
    const char *cands[2] = { "/var/jb/var/lib/dpkg/status", "/var/lib/dpkg/status" };
    for (int i = 0; i < 2; i++) {
        FILE *f = fopen(cands[i], "r");
        if (!f) continue;
        P("[PKG] source=%s", cands[i]);
        char line[512];
        int n = 0;
        while (fgets(line, sizeof(line), f) && n < 1200) {
            if (strncmp(line, "Package: ", 9) == 0) {
                size_t l = strlen(line);
                while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
                if (name_has_kw(line + 9)) { P("[PKG] * %s", line + 9); n++; }
            }
        }
        fclose(f);
        return;
    }
    P("[PKG] no status file");
}

int main(void)
{
    g = fopen("/var/mobile/Documents/haptic-scan.log", "w");
    if (!g) g = fopen("/tmp/haptic-scan.log", "w");
    if (!g) return 1;
    P("=== HapticDiagScan v1.0.3 start uid=%d", getuid());

    P("[STEP] key plists raw");
    hexdump("/var/mobile/Library/Preferences/com.apple.preferences.sounds.plist", 400);
    hexdump("/var/mobile/Library/Preferences/com.apple.preferences-sounds.plist", 400);

    P("[STEP] mobilegestalt");
    scan_blob("MG", "/var/containers/Shared/SystemGroup/systemgroup.com.apple.MobileGestalt.plist", 0, 20, 60, 120);
    scan_blob("MG", "/var/mobile/Library/Preferences/com.apple.MobileGestalt.plist", 0, 10, 60, 120);

    P("[STEP] system components");
    list_dir("/usr/libexec", 1);
    list_dir("/System/Library/LaunchDaemons", 1);
    check_path("/usr/libexec/hapticd");
    check_path("/System/Library/LaunchDaemons/com.apple.hapticd.plist");
    check_path("/System/Library/PrivateFrameworks/CoreHaptics.framework/CoreHaptics");

    P("[STEP] prefs scan");
    scan_dir("/var/mobile/Library/Preferences");
    scan_dir("/var/mobile/Library/Preferences/ByHost");

    P("[STEP] dirs");
    list_dir("/var/jb/Library/MobileSubstrate/DynamicLibraries", 0);
    list_dir("/var/jb/usr/lib/TweakInject", 0);
    list_dir("/var/jb/Library/LaunchDaemons", 0);

    P("[STEP] packages");
    dump_packages();
    P("=== DONE");
    fclose(g);
    return 0;
}
