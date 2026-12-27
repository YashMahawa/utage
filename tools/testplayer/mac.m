// A silent stand-in for a music app: announces one song to macOS and logs what it is told to do.
#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#import <MediaPlayer/MediaPlayer.h>
static AVAudioPlayer *player;
static double base = 40; static NSDate *since; static BOOL playing = YES;
static double position(void) { return base + (playing ? -since.timeIntervalSinceNow : 0); }
static void tell(void) {
    NSImage *art = [NSImage imageWithSize:NSMakeSize(600, 600) flipped:NO drawingHandler:^BOOL(NSRect r) { [[NSColor colorWithSRGBRed:0.75 green:0.1 blue:0.12 alpha:1] setFill]; NSRectFill(r); [[NSColor colorWithSRGBRed:0.98 green:0.75 blue:0.2 alpha:1] setFill]; [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(120, 120, 360, 360)] fill]; return YES; }];
    MPNowPlayingInfoCenter.defaultCenter.nowPlayingInfo = @{MPMediaItemPropertyTitle: @"Blinding Lights", MPMediaItemPropertyArtist: @"The Weeknd", MPMediaItemPropertyAlbumTitle: @"After Hours", MPMediaItemPropertyPlaybackDuration: @200.0,
        MPNowPlayingInfoPropertyElapsedPlaybackTime: @(position()), MPNowPlayingInfoPropertyPlaybackRate: @(playing ? 1.0 : 0.0), MPMediaItemPropertyArtwork: [[MPMediaItemArtwork alloc] initWithBoundsSize:NSMakeSize(600, 600) requestHandler:^NSImage *(CGSize s) { (void)s; return art; }]};
    MPNowPlayingInfoCenter.defaultCenter.playbackState = playing ? MPNowPlayingPlaybackStatePlaying : MPNowPlayingPlaybackStatePaused;
}
static void say(NSString *s) { printf("%s %.1f\n", s.UTF8String, position()); fflush(stdout); }
int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
        const uint32_t rate = 8000, bytes = rate * 2 * 300; // five silent minutes
        NSMutableData *wav = [NSMutableData dataWithLength:44 + bytes];
        uint8_t *b = wav.mutableBytes; const uint32_t v[] = {bytes + 36, 16, rate, rate * 2, bytes};
        memcpy(b, "RIFF", 4); memcpy(b + 4, &v[0], 4); memcpy(b + 8, "WAVEfmt ", 8); memcpy(b + 16, &v[1], 4); b[20] = 1; b[22] = 1; memcpy(b + 24, &v[2], 4); memcpy(b + 28, &v[3], 4); b[32] = 2; b[34] = 16; memcpy(b + 36, "data", 4); memcpy(b + 40, &v[4], 4);
        player = [[AVAudioPlayer alloc] initWithData:wav error:nil];
        [player play];
        since = [NSDate date];
        MPRemoteCommandCenter *c = MPRemoteCommandCenter.sharedCommandCenter;
        MPRemoteCommandHandlerStatus (^flip)(BOOL) = ^(BOOL on) { base = position(); since = [NSDate date]; playing = on; if (on) [player play]; else [player pause]; tell(); say(on ? @"play" : @"pause"); return MPRemoteCommandHandlerStatusSuccess; };
        [c.togglePlayPauseCommand addTargetWithHandler:^(MPRemoteCommandEvent *e) { (void)e; return flip(!playing); }];
        [c.playCommand addTargetWithHandler:^(MPRemoteCommandEvent *e) { (void)e; return flip(YES); }];
        [c.pauseCommand addTargetWithHandler:^(MPRemoteCommandEvent *e) { (void)e; return flip(NO); }];
        [c.nextTrackCommand addTargetWithHandler:^(MPRemoteCommandEvent *e) { (void)e; say(@"next"); return MPRemoteCommandHandlerStatusSuccess; }];
        [c.changePlaybackPositionCommand addTargetWithHandler:^(MPRemoteCommandEvent *e) { base = ((MPChangePlaybackPositionCommandEvent *)e).positionTime; since = [NSDate date]; tell(); say(@"seek"); return MPRemoteCommandHandlerStatusSuccess; }];
        tell(); say(@"ready");
        [NSApp run];
    }
}
