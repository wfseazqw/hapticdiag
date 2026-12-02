#import <Foundation/Foundation.h>
#import <stdio.h>
#import <dirent.h>
#import <string.h>`n#import <stdarg.h>`n#import <unistd.h>

static FILE *g_f = NULL;
static void L(NSString *fmt, ...)
{
    if (!g_f) return;
    va_list ap; va_start(ap, fmt);
    NSString *s = [[NSString alloc] initWithFormat:fmt arguments:ap];
    va_end(ap);
    if (!s) return;
    fprintf(g_f, "%s\n", s.UTF8String ?: "?");
    fflush(g_f);
}

static BOOL key_match(NSString *k)
{
    NSString *low = [k lowercaseString];
    return [low containsString:@"vibrat"] || [low containsString:@"haptic"]
        || [low containsString:@"taptic"] || [low containsString:@"feedback"]
        || [low containsString:@"forcefeel"] || [low containsString:@"motor"];
}

static void scan_prefs_dir(NSString *dir)
{
    DIR *d = opendir(dir.UTF8String);
    if (!d) { L(@"[PREF] %@ <missing>", dir); return; }
    int files = 0, hits = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        const char *n = e->d_name;
        size_t len = strlen(n);
        if (len < 7 || strcmp(n + len - 6, ".plist") != 0) continue;
        NSString *p = [dir stringByAppendingPathComponent:[NSString stringWithUTF8String:n]];
        @autoreleasepool {
            NSDictionary *dict = nil;
            @try { dict = [NSDictionary dictionaryWithContentsOfFile:p]; } @catch (id x) { dict = nil; }
            if (![dict isKindOfClass:[NSDictionary class]]) continue;
            files++;
            for (NSString *k in dict.allKeys) {
                @try {
                    if (![k isKindOfClass:[NSString class]]) continue;
                    if (key_match(k)) { L(@"[PREF] %@ | %@ = %@", n, k, [dict objectForKey:k]); hits++; }
                } @catch (id x) {}
            }
        }
    }
    closedir(d);
    L(@"[PREF] %@ files=%d hits=%d", dir, files, hits);
}

static void list_dir(NSString *dir)
{
    DIR *d = opendir(dir.UTF8String);
    if (!d) { L(@"[DIR] %@ <missing>", dir); return; }
    L(@"[DIR] %@", dir);
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        L(@"[DIR]   %s", e->d_name);
    }
    closedir(d);
}

static void dump_packages(void)
{
    NSArray *paths = @[ @"/var/lib/dpkg/status", @"/var/jb/var/lib/dpkg/status" ];
    for (NSString *p in paths) {
        NSString *s = [NSString stringWithContentsOfFile:p encoding:NSUTF8StringEncoding error:NULL];
        if (!s) continue;
        L(@"[PKG] source=%@", p);
        for (NSString *block in [s componentsSeparatedByString:@"\n\n"]) {
            for (NSString *line in [block componentsSeparatedByString:@"\n"]) {
                if ([line hasPrefix:@"Package: "] || [line hasPrefix:@"Version: "]) {
                    if ([line hasPrefix:@"Package: "]) L(@"[PKG]   %@", [line substringFromIndex:9]);
                }
            }
        }
        return;
    }
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        g_f = fopen("/var/mobile/Documents/haptic-scan.log", "w");
        if (!g_f) {
            g_f = fopen("/tmp/haptic-scan.log", "w");
            if (!g_f) return 1;
        }
        L(@"=== HapticDiagScan v1.0.0 start uid=%d", getuid());
        scan_prefs_dir(@"/var/mobile/Library/Preferences");
        scan_prefs_dir(@"/var/mobile/Library/Preferences/ByHost");
        L(@"[STEP] dirs");
        list_dir(@"/var/jb/Library/MobileSubstrate/DynamicLibraries");
        list_dir(@"/var/jb/usr/lib/TweakInject");
        list_dir(@"/var/jb/Library/LaunchDaemons");
        list_dir(@"/Library/LaunchDaemons");
        L(@"[STEP] packages");
        dump_packages();
        L(@"=== DONE");
        fclose(g_f);
    }
    return 0;
}