/* HapticDiagScan v1.0.4 - pure C, no Foundation. */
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
static const long MAX_LINES = 16000;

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

/* 内容关键字（用于扫文件内容） */
static const char *KW[] = { "vibrat", "vibr", "hapt", "taptic", "motor", "actuat", "DeviceSupports", "Capability" };
static const int NKW = (int)(sizeof(KW) / sizeof(KW[0]));

/* 文件名关键字（用于列目录过滤） */
static const char *NKW2[] = { "hapt", "vibr", "motor", "taptic", "media", "gestalt", "mobilegestalt" };
static const int NKW2N = (int)(sizeof(NKW2) / sizeof(NKW2[0]));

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
    char win[400];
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
    if (!buf) { P("[%s] %s <missing/empty>", tag, path); return; }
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
        char line[160];
        int n = 0;
        n += snprintf(line + n, sizeof(line) - n, "[HEX]  %04x ", i);
        for (int j = 0; j < 16 && i + j < (int)len; j++)
            n += snprintf(line + n, sizeof(line) - n, "%02x ", (unsigned char)buf[i + j]);
        while (n < 60) line[n++] = ' ';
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

static int name_kw(const char *n)
{
    for (int k = 0; k < NKW2N; k++) {
        size_t dummy = 0;
        if (find_ci(n, strlen(n), NKW2[k], 0, &dummy)) return 1;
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
        if (filter && !name_kw(e->d_name)) continue;
        P("[DIR]   %s", e->d_name);
        shown++;
    }
    closedir(d);
    if (filter) P("[DIR]   (total=%d shown=%d)", total, shown);
}

static void check_path(const char *path)
{
    struct stat st;
    if (stat(path, &st) == 0)
        P("[EXIST] %s (%lld bytes)", path, (long long)st.st_size);
    else
        P("[EXIST] %s <not present>", path);
}

/* 逐个读 gsc.* 包的 dpkg .list，列出其安装的文件，并对小文件做内容扫描 */
static void dump_gsc(void)
{
    const char *info = "/var/jb/var/lib/dpkg/info";
    DIR *d = opendir(info);
    if (!d) { P("[GSC] info dir missing"); return; }
    struct dirent *e;
    char lists[64][64];
    int nl = 0;
    while ((e = readdir(d)) != NULL && nl < 64) {
        const char *n = e->d_name;
        size_t l = strlen(n);
        if (l < 5) continue;
        if (strcmp(n + l - 5, ".list") != 0) continue;
        size_t dummy = 0;
        if (!find_ci(n, l, "gsc.", 0, &dummy)) continue;
        snprintf(lists[nl], sizeof(lists[nl]), "%s", n);
        nl++;
    }
    closedir(d);
    P("[GSC] total list files=%d", nl);
    for (int i = 0; i < nl; i++) {
        char path[512];
        snprintf(path, sizeof(path), "%s/%s", info, lists[i]);
        P("[GSC] === %s", lists[i]);
        FILE *f = fopen(path, "r");
        if (!f) { P("[GSC]   <open fail>"); continue; }
        char line[1024];
        while (fgets(line, sizeof(line), f)) {
            size_t l = strlen(line);
            while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
            if (!l) continue;
            P("[GSC]   file: %s", line);
            struct stat st;
            if (stat(line, &st) == 0 && S_ISREG(st.st_mode) && st.st_size <= 1024 * 1024) {
                scan_blob("GSCF", line, 0, 6, 70, 130);
            }
        }
        fclose(f);
    }
}

int main(void)
{
    g = fopen("/var/mobile/Documents/haptic-scan.log", "w");
    if (!g) g = fopen("/tmp/haptic-scan.log", "w");
    if (!g) return 1;
    P("=== HapticDiagScan v1.0.4 start uid=%d", getuid());

    P("[STEP] sounds plist");
    hexdump("/var/mobile/Library/Preferences/com.apple.preferences.sounds.plist", 400);

    P("[STEP] find mobilegestalt cache");
    list_dir("/var/containers/Shared/SystemGroup", 0);
    list_dir("/var/mobile/Library/Preferences", 1);
    check_path("/var/containers/Shared/SystemGroup/systemgroup.com.apple.MobileGestalt.plist");
    check_path("/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.MobileGestalt.plist");
    scan_blob("MG", "/var/containers/Shared/SystemGroup/systemgroup.com.apple.MobileGestalt.plist", 0, 25, 70, 140);

    P("[STEP] haptic frameworks");
    list_dir("/System/Library/Frameworks", 1);
    check_path("/System/Library/Frameworks/CoreHaptics.framework/CoreHaptics");
    check_path("/System/Library/Frameworks/CoreHaptics.framework/Info.plist");
    list_dir("/System/Library/Audio", 0);

    P("[STEP] gsc packages payload");
    dump_gsc();
    P("=== DONE");
    fclose(g);
    return 0;
}
