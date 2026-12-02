#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>
#import <dlfcn.h>
#import <dirent.h>
#import <mach-o/dyld.h>
#import <syslog.h>
#import <stdarg.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreHaptics/CoreHaptics.h>
#import <stdio.h>

static int g_fd = -1;
static long g_lines = 0;
static BOOL g_isSB = NO;

#define LOG_CAP 4200

static void logmsg(NSString *fmt, ...)
{
    if (g_fd < 0) return;
    if (g_lines > LOG_CAP) return;
    va_list ap;
    va_start(ap, fmt);
    NSString *line = [[NSString alloc] initWithFormat:fmt arguments:ap];
    va_end(ap);
    if (!line) return;
    char b[800];
    snprintf(b, sizeof(b) - 2, "%s", line.UTF8String ?: "?");
    long n = (long)strlen(b);
    b[n++] = '\n';
    write(g_fd, b, (unsigned long)n);
    g_lines++;
}

static void open_log(void)
{
    NSArray *paths = @[ @"/var/mobile/Documents/haptic-diag.log",
                        @"/var/mobile/Library/Logs/haptic-diag.log",
                        @"/tmp/haptic-diag.log" ];
    for (NSString *p in paths) {
        g_fd = open(p.UTF8String, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (g_fd >= 0) return;
    }
}

static BOOL heavy_done_marker(void)
{
    return access("/var/mobile/Documents/.hapticdiag.once.v12", F_OK) == 0;
}

static void heavy_write_marker(void)
{
    FILE *f = fopen("/var/mobile/Documents/.hapticdiag.once.v12", "w");
    if (f) { fputs("done\n", f); fclose(f); }
}

static void dump_pref_file(NSString *path)
{
    NSDictionary *dict = [NSDictionary dictionaryWithContentsOfFile:path];
    if (!dict) {
        logmsg(@"[PREF] %@ : <cannot read>", path);
        return;
    }
    logmsg(@"[PREF] %@ entries=%lu", path, (unsigned long)dict.count);
    for (NSString *k in dict.allKeys) {
        logmsg(@"[PREF]   %@ = %.200@", k, [dict objectForKey:k]);
    }
}

static void dump_dirs(void)
{
    NSArray *dirs = @[ @"/usr/lib/TweakInject",
                       @"/Library/MobileSubstrate/DynamicLibraries",
                       @"/usr/lib" ];
    for (NSString *dir in dirs) {
        DIR *d = opendir(dir.UTF8String);
        if (!d) {
            logmsg(@"[DIR] %@ : <not found>", dir);
            continue;
        }
        logmsg(@"[DIR] %@", dir);
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            logmsg(@"[DIR]   %s", e->d_name);
        }
        closedir(d);
    }
}

static void list_dir(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d) { logmsg(@"[LS] %s : <not found>", dir); return; }
    logmsg(@"[LS] %s", dir);
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        logmsg(@"[LS]   %s", e->d_name);
    }
    closedir(d);
}

static void scan_vibration_prefs(void)
{
    const char *base = "/var/mobile/Library/Preferences";
    DIR *d = opendir(base);
    if (!d) { logmsg(@"[VPREF] %s : <not found>", base); return; }
    int files = 0, hits = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        const char *n = e->d_name;
        size_t len = strlen(n);
        if (len < 7) continue;
        if (strcmp(n + len - 6, ".plist") != 0) continue;
        char path[512];
        snprintf(path, sizeof(path), "%s/%s", base, n);
        NSDictionary *dict = [NSDictionary dictionaryWithContentsOfFile:[NSString stringWithUTF8String:path]];
        if (![dict isKindOfClass:[NSDictionary class]]) continue;
        files++;
        for (NSString *k in dict.allKeys) {
            if (![k isKindOfClass:[NSString class]]) continue;
            NSString *low = [k lowercaseString];
            if ([low containsString:@"vibrat"] || [low containsString:@"haptic"] || [low containsString:@"taptic"]
                || [low containsString:@"feedback"] || [low containsString:@"forcefeel"]) {
                logmsg(@"[VPREF] %@  %@ = %.120@", n, k, [dict objectForKey:k]);
                hits++;
            }
        }
    }
    closedir(d);
    logmsg(@"[VPREF] scanned files=%d hits=%d", files, hits);
}

static void scan_persist(void)
{
    list_dir("/Library/LaunchDaemons");
    list_dir("/Library/LaunchAgents");
    list_dir("/var/jb/Library/LaunchDaemons");
    list_dir("/var/mobile/Library/LaunchAgents");
    list_dir("/Applications");
}

static void cap_readonly(NSString *tag)
{
    @try {
        if (@available(iOS 13.0, *)) {
            SEL cs = NSSelectorFromString(@"capabilitiesForHardware");
            id caps = nil;
            if ([CHHapticEngine respondsToSelector:cs]) {
                caps = [CHHapticEngine performSelector:cs];
            }
            if (!caps) {
                logmsg(@"[CAP] %@ capabilitiesForHardware nil", tag);
                return;
            }
            logmsg(@"[CAP] %@ class=%s", tag, object_getClassName(caps));
            NSArray *keys = @[ @"supportsHaptics", @"supportsAudioPlayback", @"supportsAudio",
                               @"supportsAdvancedDynamics", @"playsHapticsOnly" ];
            for (NSString *k in keys) {
                @try {
                    logmsg(@"[CAP] %@ %@=%@", tag, k, [caps valueForKey:k]);
                } @catch (NSException *ex) {
                    logmsg(@"[CAP] %@ %@ <无此属性>", tag, k);
                }
            }
        } else {
            logmsg(@"[CAP] %@ CoreHaptics 不可用", tag);
        }
    } @catch (NSException *ex) {
        logmsg(@"[CAP] %@ exception %@", tag, ex);
    }
}

static void (*orig_apss)(SystemSoundID) = NULL;

static void my_apss(SystemSoundID sid)
{
    logmsg(@"[AUD] AudioServicesPlaySystemSound id=%u", (unsigned)sid);
    if (orig_apss) orig_apss(sid);
}

static IMP o_impact, o_impact_int, o_notif, o_sel, o_chstart;

static void m_impact(id self, SEL cmd)
{
    logmsg(@"[HAP] impactOccurred");
    if (o_impact) ((void (*)(id, SEL))o_impact)(self, cmd);
}

static void m_impact_int(id self, SEL cmd, double v)
{
    logmsg(@"[HAP] impactOccurredWithIntensity %.2f", v);
    if (o_impact_int) ((void (*)(id, SEL, double))o_impact_int)(self, cmd, v);
}

static void m_notif(id self, SEL cmd, NSInteger t)
{
    logmsg(@"[HAP] notificationOccurred type=%ld", (long)t);
    if (o_notif) ((void (*)(id, SEL, NSInteger))o_notif)(self, cmd, t);
}

static void m_sel(id self, SEL cmd)
{
    logmsg(@"[HAP] selectionChanged");
    if (o_sel) ((void (*)(id, SEL))o_sel)(self, cmd);
}

static BOOL m_chstart(id self, SEL cmd, NSError **err)
{
    BOOL ok = NO;
    if (o_chstart) ok = ((BOOL (*)(id, SEL, NSError **))o_chstart)(self, cmd, err);
    logmsg(@"[CHH] CHHapticEngine start ok=%d", (int)ok);
    if (err && *err) logmsg(@"[CHH]   error: %.300@", *err);
    return ok;
}

static void swz(NSString *clsname, NSString *selname, IMP newimp, IMP *origp)
{
    Class c = objc_getClass(clsname.UTF8String);
    if (!c) { logmsg(@"[HOOK] no class %@", clsname); return; }
    Method m = class_getInstanceMethod(c, NSSelectorFromString(selname));
    if (!m) { logmsg(@"[HOOK] no method %@ %@", clsname, selname); return; }
    *origp = method_getImplementation(m);
    method_setImplementation(m, newimp);
    logmsg(@"[HOOK] %@ %@ installed", clsname, selname);
}

static void install_cfunc(const char *sym, void *replacement, void **origp)
{
    void *hookfn = dlsym(RTLD_DEFAULT, "MSHookFunction");
    void *target = dlsym(RTLD_DEFAULT, sym);
    if (!hookfn || !target) {
        logmsg(@"[HOOK] skip cfunc %s", sym);
        return;
    }
    ((void (*)(void *, void *, void **))hookfn)(target, replacement, origp);
    logmsg(@"[HOOK] cfunc %s installed", sym);
}

__attribute__((constructor))
static void diag_init(void)
{
    @autoreleasepool {
        NSString *pname = [NSProcessInfo processInfo].processName;
        NSString *bid = [[NSBundle mainBundle] bundleIdentifier];
        const char *img0 = _dyld_get_image_name(0);
        BOOL isSB = (bid && [bid isEqualToString:@"com.apple.springboard"]);

        open_log();
        g_isSB = isSB;
        logmsg(@"=== LOADED v1.0.12 img0=%s name=%@ bid=%@ pid=%d sb=%d",
               img0 ?: "?", pname ?: @"?", bid ?: @"?", getpid(), (int)isSB);

        if (isSB) {
            logmsg(@"[STATE] lowPowerMode=%d", (int)[NSProcessInfo processInfo].isLowPowerModeEnabled);
            cap_readonly(@"SB");
            if (!heavy_done_marker()) {
                scan_persist();
                scan_vibration_prefs();
                dump_dirs();
                dump_pref_file(@"/var/mobile/Library/Preferences/com.apple.Accessibility.plist");
                dump_pref_file(@"/var/mobile/Library/Preferences/com.apple.springboard.plist");
                dump_pref_file(@"/var/mobile/Library/Preferences/com.apple.UIKit.plist");
                heavy_write_marker();
                logmsg(@"[DUMP] heavy dump done, next loads will skip it");
            } else {
                logmsg(@"[DUMP] heavy dump already done, skipped");
            }
        }

        install_cfunc("AudioServicesPlaySystemSound", (void *)my_apss, (void **)&orig_apss);
        swz(@"UIImpactFeedbackGenerator", @"impactOccurred", (IMP)m_impact, &o_impact);
        swz(@"UIImpactFeedbackGenerator", @"impactOccurredWithIntensity:", (IMP)m_impact_int, &o_impact_int);
        swz(@"UINotificationFeedbackGenerator", @"notificationOccurred:", (IMP)m_notif, &o_notif);
        swz(@"UISelectionFeedbackGenerator", @"selectionChanged", (IMP)m_sel, &o_sel);
        swz(@"CHHapticEngine", @"startAndReturnError:", (IMP)m_chstart, &o_chstart);

        logmsg(@"=== ready pid=%d", getpid());
    }

    logmsg(@"[CAP] 只读模式：不创建引擎、不启动引擎、不发 4095、只在 SpringBoard 查询硬件能力");
}
