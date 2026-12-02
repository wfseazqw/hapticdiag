/* HapticDiagScan v1.0.1 - pure C, no Foundation. */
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
static const long MAX_LINES = 9000;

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

static const char *KW[] = { "vibrat", "haptic", "taptic", "feedback", "forcefeel", "motor", "actuat" };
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

static void put_window(const char *tag, const char *name, const char *buf, size_t len, size_t pos)
{
    char win[240];
    size_t start = pos > 90 ? pos - 90 : 0;
    size_t n = 0;
    for (size_t i = start; i < len && n < sizeof(win) - 1; i++) {
        char c = buf[i];
        if (c < 32 || c > 126) c = '.';
        win[n++] = c;
    }
    win[n] = 0;
    P("[%s] %s @%ld : %s", tag, name, (long)pos, win);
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
        if (stat(path, &st) != 0) { P("[F] %s stat-fail", n); continue; }
        if (!S_ISREG(st.st_mode)) continue;
        if (st.st_size > 16 * 1024 * 1024) { P("[F] %s skip-big %lld", n, (long long)st.st_size); continue; }
        P("[F] %s size=%lld", n, (long long)st.st_size);
        int fd = open(path, O_RDONLY);
        if (fd < 0) { P("[F] %s open-fail", n); continue; }
        size_t sz = (size_t)st.st_size;
        if (sz == 0) { close(fd); continue; }
        char *buf = (char *)malloc(sz);
        if (!buf) { close(fd); P("[F] %s malloc-fail", n); continue; }
        size_t got = 0;
        while (got < sz) {
            ssize_t r = read(fd, buf + got, sz - got);
            if (r <= 0) break;
            got += (size_t)r;
        }
        close(fd);
        files++;
        for (int k = 0; k < NKW; k++) {
            size_t pos = 0;
            int shown = 0;
            while (shown < 12 && find_ci(buf, got, KW[k], pos, &pos)) {
                put_window("VAL", n, buf, got, pos);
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

static void list_dir(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d) { P("[DIR] %s <missing>", dir); return; }
    P("[DIR] %s", dir);
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        P("[DIR]   %s", e->d_name);
    }
    closedir(d);
}

static void dump_packages(void)
{
    const char *cands[3] = { "/var/lib/dpkg/status", "/var/jb/var/lib/dpkg/status", "/var/jb/Library/dpkg/status" };
    for (int i = 0; i < 3; i++) {
        FILE *f = fopen(cands[i], "r");
        if (!f) continue;
        P("[PKG] source=%s", cands[i]);
        char line[512];
        int n = 0;
        while (fgets(line, sizeof(line), f) && n < 900) {
            if (strncmp(line, "Package: ", 9) == 0) {
                size_t l = strlen(line);
                while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
                P("[PKG]   %s", line + 9);
                n++;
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
    P("=== HapticDiagScan v1.0.1 start uid=%d", getuid());
    scan_dir("/var/mobile/Library/Preferences");
    scan_dir("/var/mobile/Library/Preferences/ByHost");
    scan_dir("/Library/Preferences");
    P("[STEP] dirs");
    list_dir("/var/jb/Library/MobileSubstrate/DynamicLibraries");
    list_dir("/var/jb/usr/lib/TweakInject");
    list_dir("/var/jb/Library/LaunchDaemons");
    list_dir("/Library/LaunchDaemons");
    P("[STEP] packages");
    dump_packages();
    P("=== DONE");
    fclose(g);
    return 0;
}
