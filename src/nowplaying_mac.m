// macOS answers "what is playing?" only for its own programs. This small library is
// loaded by the system's perl (see nowplaying.pl), prints one JSON line per change and
// reads commands from standard input. It ends as soon as Utage does.
#import <AppKit/AppKit.h>
#import <dlfcn.h>

static void (*getInfo)(dispatch_queue_t, void (^)(CFDictionaryRef));
static void (*getPid)(dispatch_queue_t, void (^)(int));
static void (*getPlaying)(dispatch_queue_t, void (^)(Boolean));
static void (*subscribe)(dispatch_queue_t);
static Boolean (*command)(int, CFDictionaryRef);
static void (*setElapsed)(double);
static void (*setShuffle)(int);
static void (*setRepeat)(int);
static NSString *artDir, *lastLine, *artKey, *artFile;

static NSString *key(NSString *k) { return [@"kMRMediaRemoteNowPlayingInfo" stringByAppendingString:k]; }

static void report(void) { // on the main queue, one question at a time
    static BOOL asking, again;
    if (asking) { again = YES; return; }
    asking = YES;
    __block NSDictionary *info; __block int pid = 0; __block Boolean playing = false;
    dispatch_group_t g = dispatch_group_create();
    dispatch_queue_t q = dispatch_get_main_queue();
    dispatch_group_enter(g); getInfo(q, ^(CFDictionaryRef d) { info = [(__bridge NSDictionary *)d copy]; dispatch_group_leave(g); });
    dispatch_group_enter(g); getPid(q, ^(int p) { pid = p; dispatch_group_leave(g); });
    dispatch_group_enter(g); getPlaying(q, ^(Boolean p) { playing = p; dispatch_group_leave(g); });
    dispatch_group_notify(g, q, ^{ @autoreleasepool {
        NSMutableDictionary *o = [NSMutableDictionary dictionary];
        void (^copy)(NSString *, NSString *) = ^(NSString *from, NSString *to) { id v = info[key(from)]; if ([v isKindOfClass:NSString.class] || ([v isKindOfClass:NSNumber.class] && isfinite([v doubleValue]))) o[to] = v; };
        copy(@"Title", @"title"); copy(@"Artist", @"artist"); copy(@"Album", @"album"); copy(@"Duration", @"length"); copy(@"ElapsedTime", @"elapsed");
        copy(@"PlaybackRate", @"rate"); copy(@"ShuffleMode", @"shuffle"); copy(@"RepeatMode", @"repeat");
        id track = info[key(@"ContentItemIdentifier")] ?: info[key(@"UniqueIdentifier")];
        if (track) o[@"track"] = [track description];
        NSDate *at = info[key(@"Timestamp")];
        if ([at isKindOfClass:NSDate.class]) o[@"at"] = @(at.timeIntervalSince1970);
        o[@"playing"] = @(playing ? 1 : 0);
        NSRunningApplication *app = pid > 0 ? [NSRunningApplication runningApplicationWithProcessIdentifier:pid] : nil;
        if (app.localizedName) o[@"name"] = app.localizedName;
        if (app.bundleIdentifier) o[@"id"] = app.bundleIdentifier;
        // The cover may arrive a moment after the title, or still be the last song's.
        NSData *art = info[key(@"ArtworkData")];
        if ([art isKindOfClass:NSData.class] && art.length > 64 && artDir) {
            const uint8_t *b = art.bytes; uint64_t h = 1469598103934665603ull;
            for (NSUInteger i = 0; i < art.length; i += 1 + art.length / 4096) h = (h ^ b[i]) * 1099511628211ull;
            NSString *k = [NSString stringWithFormat:@"%016llx%lx", h, (unsigned long)art.length];
            if (![k isEqual:artKey]) {
                NSString *f = [artDir stringByAppendingPathComponent:k];
                if ([art writeToFile:f atomically:YES]) { if (artFile) [NSFileManager.defaultManager removeItemAtPath:artFile error:nil]; artKey = k; artFile = f; }
            }
            if (artFile) o[@"art"] = artFile;
        }
        NSData *json = [NSJSONSerialization dataWithJSONObject:o options:NSJSONWritingSortedKeys error:nil];
        NSString *line = json ? [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding] : nil;
        if (line && ![line isEqual:lastLine]) { lastLine = line; puts(line.UTF8String); fflush(stdout); }
        asking = NO;
        if (again) { again = NO; report(); }
    } });
}
static void obey(NSString *line) {
    NSArray *w = [line componentsSeparatedByString:@" "];
    const double v = w.count > 1 ? [w[1] doubleValue] : 0;
    if ([w[0] isEqual:@"toggle"]) command(2, NULL);
    else if ([w[0] isEqual:@"next"]) command(4, NULL);
    else if ([w[0] isEqual:@"previous"]) command(5, NULL);
    else if ([w[0] isEqual:@"seek"]) setElapsed(v);
    else if ([w[0] isEqual:@"shuffle"] && setShuffle) setShuffle((int)v);
    else if ([w[0] isEqual:@"repeat"] && setRepeat) setRepeat((int)v);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 150 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ report(); });
}
__attribute__((visibility("default"))) void utage_now_playing(void) {
    @autoreleasepool {
        void *h = dlopen("/System/Library/PrivateFrameworks/MediaRemote.framework/MediaRemote", RTLD_NOW);
        if (!h) return;
        getInfo = dlsym(h, "MRMediaRemoteGetNowPlayingInfo"); getPid = dlsym(h, "MRMediaRemoteGetNowPlayingApplicationPID");
        getPlaying = dlsym(h, "MRMediaRemoteGetNowPlayingApplicationIsPlaying"); subscribe = dlsym(h, "MRMediaRemoteRegisterForNowPlayingNotifications");
        command = dlsym(h, "MRMediaRemoteSendCommand"); setElapsed = dlsym(h, "MRMediaRemoteSetElapsedTime");
        setShuffle = dlsym(h, "MRMediaRemoteSetShuffleMode"); setRepeat = dlsym(h, "MRMediaRemoteSetRepeatMode");
        if (!getInfo || !getPid || !getPlaying || !subscribe || !command || !setElapsed) return;
        const char *dir = getenv("UTAGE_COVERS");
        if (dir) artDir = @(dir);
        subscribe(dispatch_get_main_queue());
        for (NSString *n in @[@"kMRMediaRemoteNowPlayingInfoDidChangeNotification", @"kMRMediaRemoteNowPlayingApplicationIsPlayingDidChangeNotification", @"kMRMediaRemoteNowPlayingApplicationDidChangeNotification"])
            [NSNotificationCenter.defaultCenter addObserverForName:n object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *x) { (void)x; report(); }];
        static char buf[256]; static size_t used;
        static dispatch_source_t in; in = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, 0, 0, dispatch_get_main_queue());
        dispatch_source_set_event_handler(in, ^{
            const ssize_t n = read(0, buf + used, sizeof buf - used - 1);
            if (n <= 0) exit(0);
            used += (size_t)n; buf[used] = 0;
            for (char *e; (e = strchr(buf, '\n'));) { *e = 0; if (*buf) obey(@(buf)); used -= (size_t)(e + 1 - buf); memmove(buf, e + 1, used + 1); }
            if (used >= sizeof buf - 1) used = 0;
        });
        dispatch_resume(in);
        static dispatch_source_t slow; slow = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue()); // in case a notice is missed
        dispatch_source_set_timer(slow, DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC, NSEC_PER_SEC);
        dispatch_source_set_event_handler(slow, ^{ report(); });
        dispatch_resume(slow);
    }
    CFRunLoopRun();
}
