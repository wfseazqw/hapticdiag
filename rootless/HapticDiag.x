#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>
#import <dlfcn.h>
#import <mach-o/dyld.h>
#import <dirent.h>
#import <CoreHaptics/CoreHaptics.h>
#import <stdio.h>
#import <stdarg.h>
#import <string.h>
#import <unistd.h>
#import <fcntl.h>

static int g_fd = -1;
static long g_lines = 0;
#define LOG_CAP 1500

static void logmsg(NSString *fmt, ...)
{
    if (g_fd < 0) return;
    if (g_lines > LOG_CAP) return;
    va_list ap; va_start(ap, fmt);
    NSString *line = [[NSString alloc] initWithFormat:fmt arguments:ap];
    va_end(ap);
    if (!line) return;
    char b[700];
    snprintf(b, sizeof(b) - 2, "%s", line.UTF8String ?: "?");
    long n = (long)strlen(b);
    b[n++] = '\n';
    write(g_fd, b, (unsigned long)n);
    g_lines++;
}

static void open_log(void)
{
    NSArray *paths = @[ @"/var/mobile/Documents/haptic-diag.log" ];
    for (NSString *p in paths) {
        g_fd = open(p.UTF8String, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (g_fd >= 0) return;
    }
}

static void cap_readonly(NSString *tag)
{
    @try {
        if (@available(iOS 13.0, *)) {
            SEL cs = NSSelectorFromString(@"capabilitiesForHardware");
            id caps = nil;
            if ([CHHapticEngine respondsToSelector:cs]) caps = [CHHapticEngine performSelector:cs];
            if (!caps) { logmsg(@"[CAP] %@ nil", tag); return; }
            logmsg(@"[CAP] %@ class=%s", tag, object_getClassName(caps));
            @try { logmsg(@"[CAP] %@ supportsHaptics=%@", tag, [caps valueForKey:@"supportsHaptics"]); }
            @catch (NSException *e) { logmsg(@"[CAP] %@ supportsHaptics <none>", tag); }
            @try { logmsg(@"[CAP] %@ supportsAudio=%@", tag, [caps valueForKey:@"supportsAudio"]); }
            @catch (NSException *e) { logmsg(@"[CAP] %@ supportsAudio <none>", tag); }
        } else {
            logmsg(@"[CAP] %@ CoreHaptics unavailable", tag);
        }
    } @catch (NSException *e) { logmsg(@"[CAP] %@ exception %@", tag, e); }
}

static void scan_vibration_prefs(void)
{
    const char *base = "/var/mobile/Library/Preferences";
    DIR *d = opendir(base);
    if (!d) { logmsg(@"[VPREF] prefs dir missing"); return; }
    int files = 0, hits = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        const char *n = e->d_name;
        size_t len = strlen(n);
        if (len < 7) continue;
        if (strcmp(n + len - 6, ".plist") != 0) continue;
        char path[512];
        snprintf(path, sizeof(path), "%s/%s", base, n);
        @autoreleasepool {
            NSDictionary *dict = nil;
            @try {
                dict = [NSDictionary dictionaryWithContentsOfFile:[NSString stringWithUTF8String:path]];
            } @catch (NSException *ex) { dict = nil; }
            if (![dict isKindOfClass:[NSDictionary class]]) continue;
            files++;
            for (NSString *k in dict.allKeys) {
                @try {
                    if (![k isKindOfClass:[NSString class]]) continue;
                    NSString *low = [k lowercaseString];
                    if ([low containsString:@"vibrat"] || [low containsString:@"haptic"]
                        || [low containsString:@"taptic"] || [low containsString:@"feedback"]
                        || [low containsString:@"forcefeel"]) {
                        logmsg(@"[VPREF] %@  %@ = %.100@", n, k, [dict objectForKey:k]);
                        hits++;
                    }
                } @catch (NSException *ex) {}
            }
        }
    }
    closedir(d);
    logmsg(@"[VPREF] files=%d hits=%d", files, hits);
}

static IMP o_impact, o_sel;

static void m_impact(id self, SEL cmd)
{
    logmsg(@"[HAP] impactOccurred");
    if (o_impact) ((void (*)(id, SEL))o_impact)(self, cmd);
}

static void m_sel(id self, SEL cmd)
{
    logmsg(@"[HAP] selectionChanged");
    if (o_sel) ((void (*)(id, SEL))o_sel)(self, cmd);
}

static void swz(NSString *clsname, NSString *selname, IMP newimp, IMP *origp)
{
    @try {
        Class c = objc_getClass(clsname.UTF8String);
        if (!c) { logmsg(@"[HOOK] no class %@", clsname); return; }
        Method m = class_getInstanceMethod(c, NSSelectorFromString(selname));
        if (!m) { logmsg(@"[HOOK] no method %@", selname); return; }
        *origp = method_getImplementation(m);
        method_setImplementation(m, newimp);
        logmsg(@"[HOOK] %@ %@ ok", clsname, selname);
    } @catch (NSException *e) { logmsg(@"[HOOK] %@ exception %@", clsname, e); }
}

__attribute__((constructor))
static void diag_init(void)
{
    @autoreleasepool {
        NSString *bid = [[NSBundle mainBundle] bundleIdentifier];
        const char *img0 = _dyld_get_image_name(0);
        BOOL isSB = (bid && [bid isEqualToString:@"com.apple.springboard"]);

        open_log();
        logmsg(@"=== LOADED v1.0.13r img0=%s bid=%@ pid=%d sb=%d",
               img0 ?: "?", bid ?: @"?", getpid(), (int)isSB);

        if (!isSB) { logmsg(@"=== skip (not springboard)"); return; }

        logmsg(@"[STEP] A caps");
        cap_readonly(@"SB");

        logmsg(@"[STEP] B prefs scan");
        @try { scan_vibration_prefs(); } @catch (NSException *e) { logmsg(@"[STEP] B exception %@", e); }

        logmsg(@"[STEP] C hooks");
        swz(@"UIImpactFeedbackGenerator", @"impactOccurred", (IMP)m_impact, &o_impact);
        swz(@"UISelectionFeedbackGenerator", @"selectionChanged", (IMP)m_sel, &o_sel);

        logmsg(@"=== DONE v1.0.13r");
    }
}