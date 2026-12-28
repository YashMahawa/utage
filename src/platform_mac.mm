#include <unistd.h>
#include <spawn.h>
extern char** environ;
#include <fcntl.h>
// macOS: a borderless window above the menu bar, a menu bar item, and a Carbon shortcut,
// which needs no permission.
#define Rect MacRect // an old QuickDraw name that clashes with ours
#import <AppKit/AppKit.h>
#include <malloc/malloc.h>
#import <Carbon/Carbon.h>
#undef Rect
#include "platform.hpp"
#include "settings.hpp"
#include "util.hpp"
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <mach/mach.h>
#include <mach-o/dyld.h>

@interface UtageMenu : NSObject
@end
static UtageMenu* menu;
static NSStatusItem* item;
static NSRunningApplication* before; // who had the keyboard before the player opened
static SDL_Window* overlay;
static bool windowOpen;

static void ask(const char* c) { const std::string s = c; runOnMain([s] { if (plat::command) plat::command(s); }); }
@implementation UtageMenu
- (void)player:(id)s { (void)s; ask("toggle"); }
- (void)settings:(id)s { (void)s; ask("settings"); }
- (void)quit:(id)s { (void)s; ask("quit"); }
- (void)reopen:(NSAppleEventDescriptor*)e reply:(NSAppleEventDescriptor*)r { (void)e; (void)r; ask("settings"); }
@end

namespace plat {
static NSWindow* native(SDL_Window* w) { return (__bridge NSWindow*)SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr); }
bool needsEvents() { return true; }
bool displayLost() { return false; }
bool restarts() { return true; }
void beforeVideo() {
    SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
    SDL_SetHint(SDL_HINT_MAC_CTRL_CLICK_EMULATE_RIGHT_CLICK, "0");
}
void afterVideo() {
    @autoreleasepool {
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        menu = [UtageMenu new];
        [NSAppleEventManager.sharedAppleEventManager setEventHandler:menu andSelector:@selector(reopen:reply:) forEventClass:kCoreEventClass andEventID:kAEReopenApplication];
        item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
        NSImage* icon = [NSImage imageWithSize:NSMakeSize(18, 18) flipped:NO drawingHandler:^BOOL(NSRect) {
            NSBezierPath* p = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(1.5, 1.5, 15, 15)];
            [p appendBezierPathWithOvalInRect:NSMakeRect(5.25, 5.25, 7.5, 7.5)]; [p appendBezierPathWithOvalInRect:NSMakeRect(7.5, 7.5, 3, 3)];
            p.windingRule = NSWindingRuleEvenOdd; [NSColor.blackColor setFill]; [p fill];
            return YES;
        }];
        [icon setTemplate:YES];
        item.button.image = icon;
        item.button.accessibilityLabel = @"Utage";
        NSMenu* m = [NSMenu new];
        auto add = [&](NSString* t, SEL s) { NSMenuItem* i = [m addItemWithTitle:t action:s keyEquivalent:@""]; i.target = menu; };
        add(@"Open player", @selector(player:)); add(@"Settings", @selector(settings:));
        [m addItem:NSMenuItem.separatorItem];
        add(@"Quit Utage", @selector(quit:));
        item.menu = m;
    }
}
void waitEvents(double seconds) {
    @autoreleasepool { [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:seconds] inMode:NSDefaultRunLoopMode dequeue:NO]; }
}
void wakeEvents() {
    @autoreleasepool { [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:0 data1:0 data2:0] atStart:NO]; }
}
void presence(bool window) {
    windowOpen = window;
    [NSApp setActivationPolicy:window ? NSApplicationActivationPolicyRegular : NSApplicationActivationPolicyAccessory];
    if (window) [NSApp activateIgnoringOtherApps:YES];
}
void dress(SDL_Window* w, float r, float g, float b) {
    NSWindow* n = native(w);
    n.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    n.titlebarAppearsTransparent = YES;
    n.titleVisibility = NSWindowTitleHidden;
    n.backgroundColor = [NSColor colorWithSRGBRed:r green:g blue:b alpha:1];
    n.colorSpace = NSColorSpace.sRGBColorSpace;
}
SDL_Window* openOverlay(int choice) {
    @autoreleasepool {
        NSArray<NSScreen*>* all = NSScreen.screens;
        NSScreen* s = choice > 0 && NSUInteger(choice) <= all.count ? all[NSUInteger(choice - 1)] : nil;
        if (!s) { const NSPoint p = NSEvent.mouseLocation; for (NSScreen* x in all) if (NSMouseInRect(p, x.frame, NO)) s = x; }
        if (!s) s = NSScreen.mainScreen ?: all.firstObject;
        if (!s) return nullptr;
        NSRunningApplication* front = NSWorkspace.sharedWorkspace.frontmostApplication;
        before = front.processIdentifier == getpid() ? nil : front;
        const NSRect f = s.frame;
        SDL_Window* w = SDL_CreateWindow("Utage", int(f.size.width), int(f.size.height), SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_TRANSPARENT | SDL_WINDOW_BORDERLESS | SDL_WINDOW_HIDDEN);
        if (!w) return nullptr;
        NSWindow* n = native(w);
        n.level = NSPopUpMenuWindowLevel; // over the menu bar and the Dock
        n.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle;
        n.hasShadow = NO;
        n.animationBehavior = NSWindowAnimationBehaviorNone;
        n.colorSpace = NSColorSpace.sRGBColorSpace;
        [n setFrame:f display:NO];
        if (S.backdrop > 1.5f) { // see-through: let the window server soften what is behind
            using Connection = int (*)(); using Blur = int (*)(int, NSInteger, int);
            static auto cid = reinterpret_cast<Connection>(dlsym(RTLD_DEFAULT, "CGSDefaultConnectionForThread"));
            static auto blur = reinterpret_cast<Blur>(dlsym(RTLD_DEFAULT, "CGSSetWindowBackgroundBlurRadius"));
            if (cid && blur) blur(cid(), n.windowNumber, int(S.seeBlur * 0.8f));
        }
        n.opaque = NO; n.backgroundColor = NSColor.clearColor;
        overlay = w;
        SDL_SyncWindow(w);
        return w;
    }
}
void closeOverlay(SDL_Window* w) {
    overlay = nullptr;
    SDL_DestroyWindow(w);
    if (!windowOpen && before && !before.terminated && NSApp.active) {
        if (@available(macOS 14, *)) { [NSApp yieldActivationToApplication:before]; [before activateFromApplication:NSRunningApplication.currentApplication options:0]; }
        else [before activateWithOptions:NSApplicationActivateIgnoringOtherApps];
    }
    before = nil;
}
void focusOverlay(SDL_Window* w) {
    [NSApp activateIgnoringOtherApps:YES];
    [native(w) makeKeyAndOrderFront:nil];
}
// One OpenGL context serves both windows, and whether it is see-through is kept in the context, not the window.
// Without this the player opened over black once the settings had been shown.
void beforeFrame(SDL_Window* w) {
    static NSInteger last = -1;
    NSOpenGLContext* c = NSOpenGLContext.currentContext;
    if (!c || last == native(w).windowNumber) return;
    last = native(w).windowNumber;
    const GLint solid = w != overlay;
    [c setValues:&solid forParameter:NSOpenGLContextParameterSurfaceOpacity];
}
static NSInteger veiled = -1; static int drawn;
void veil(SDL_Window* w) { NSWindow* n = native(w); n.alphaValue = 0; veiled = n.windowNumber; drawn = 0; }
void afterFrame(SDL_Window* w) {
    if (veiled < 0 || native(w).windowNumber != veiled || ++drawn < 2) return;
    native(w).alphaValue = 1; veiled = -1;
}
void otherGl() {}
void setOpaque(SDL_Window*, bool) {}
std::vector<Snapshot> snapshots() { return {}; } // would need the screen recording permission

// ---- shortcut ----
static EventHotKeyRef hot;
static std::function<void()> onHot;
static int keyCode(const std::string& name) {
    static const struct { SDL_Scancode s; int k; } table[] = {
        {SDL_SCANCODE_A, kVK_ANSI_A}, {SDL_SCANCODE_B, kVK_ANSI_B}, {SDL_SCANCODE_C, kVK_ANSI_C}, {SDL_SCANCODE_D, kVK_ANSI_D}, {SDL_SCANCODE_E, kVK_ANSI_E}, {SDL_SCANCODE_F, kVK_ANSI_F},
        {SDL_SCANCODE_G, kVK_ANSI_G}, {SDL_SCANCODE_H, kVK_ANSI_H}, {SDL_SCANCODE_I, kVK_ANSI_I}, {SDL_SCANCODE_J, kVK_ANSI_J}, {SDL_SCANCODE_K, kVK_ANSI_K}, {SDL_SCANCODE_L, kVK_ANSI_L},
        {SDL_SCANCODE_M, kVK_ANSI_M}, {SDL_SCANCODE_N, kVK_ANSI_N}, {SDL_SCANCODE_O, kVK_ANSI_O}, {SDL_SCANCODE_P, kVK_ANSI_P}, {SDL_SCANCODE_Q, kVK_ANSI_Q}, {SDL_SCANCODE_R, kVK_ANSI_R},
        {SDL_SCANCODE_S, kVK_ANSI_S}, {SDL_SCANCODE_T, kVK_ANSI_T}, {SDL_SCANCODE_U, kVK_ANSI_U}, {SDL_SCANCODE_V, kVK_ANSI_V}, {SDL_SCANCODE_W, kVK_ANSI_W}, {SDL_SCANCODE_X, kVK_ANSI_X},
        {SDL_SCANCODE_Y, kVK_ANSI_Y}, {SDL_SCANCODE_Z, kVK_ANSI_Z}, {SDL_SCANCODE_1, kVK_ANSI_1}, {SDL_SCANCODE_2, kVK_ANSI_2}, {SDL_SCANCODE_3, kVK_ANSI_3}, {SDL_SCANCODE_4, kVK_ANSI_4},
        {SDL_SCANCODE_5, kVK_ANSI_5}, {SDL_SCANCODE_6, kVK_ANSI_6}, {SDL_SCANCODE_7, kVK_ANSI_7}, {SDL_SCANCODE_8, kVK_ANSI_8}, {SDL_SCANCODE_9, kVK_ANSI_9}, {SDL_SCANCODE_0, kVK_ANSI_0},
        {SDL_SCANCODE_F1, kVK_F1}, {SDL_SCANCODE_F2, kVK_F2}, {SDL_SCANCODE_F3, kVK_F3}, {SDL_SCANCODE_F4, kVK_F4}, {SDL_SCANCODE_F5, kVK_F5}, {SDL_SCANCODE_F6, kVK_F6},
        {SDL_SCANCODE_F7, kVK_F7}, {SDL_SCANCODE_F8, kVK_F8}, {SDL_SCANCODE_F9, kVK_F9}, {SDL_SCANCODE_F10, kVK_F10}, {SDL_SCANCODE_F11, kVK_F11}, {SDL_SCANCODE_F12, kVK_F12},
        {SDL_SCANCODE_SPACE, kVK_Space}, {SDL_SCANCODE_RETURN, kVK_Return}, {SDL_SCANCODE_TAB, kVK_Tab}, {SDL_SCANCODE_LEFT, kVK_LeftArrow}, {SDL_SCANCODE_RIGHT, kVK_RightArrow},
        {SDL_SCANCODE_UP, kVK_UpArrow}, {SDL_SCANCODE_DOWN, kVK_DownArrow}, {SDL_SCANCODE_COMMA, kVK_ANSI_Comma}, {SDL_SCANCODE_PERIOD, kVK_ANSI_Period}, {SDL_SCANCODE_SLASH, kVK_ANSI_Slash},
        {SDL_SCANCODE_SEMICOLON, kVK_ANSI_Semicolon}, {SDL_SCANCODE_APOSTROPHE, kVK_ANSI_Quote}, {SDL_SCANCODE_MINUS, kVK_ANSI_Minus}, {SDL_SCANCODE_EQUALS, kVK_ANSI_Equal},
        {SDL_SCANCODE_LEFTBRACKET, kVK_ANSI_LeftBracket}, {SDL_SCANCODE_RIGHTBRACKET, kVK_ANSI_RightBracket}, {SDL_SCANCODE_BACKSLASH, kVK_ANSI_Backslash}, {SDL_SCANCODE_GRAVE, kVK_ANSI_Grave}};
    const SDL_Scancode sc = SDL_GetScancodeFromKey(SDL_GetKeyFromName(name.c_str()), nullptr);
    for (auto& t : table) if (t.s == sc) return t.k;
    return -1;
}
Hotkey setHotkey(const std::string& combo, std::function<void()> pressed) {
    static EventHandlerRef handler;
    if (hot) { UnregisterEventHotKey(hot); hot = nullptr; }
    onHot = std::move(pressed);
    if (combo.empty()) return Hotkey::Active;
    if (!handler) {
        const EventTypeSpec t{kEventClassKeyboard, kEventHotKeyPressed};
        InstallEventHandler(GetEventDispatcherTarget(), [](EventHandlerCallRef, EventRef, void*) -> OSStatus { runOnMain([] { if (onHot) onHot(); }); return noErr; }, 1, &t, nullptr, &handler);
    }
    const Combo c = parseCombo(combo);
    const int k = keyCode(c.key);
    if (k < 0) return Hotkey::Taken;
    const UInt32 mods = (c.ctrl ? controlKey : 0) | (c.alt ? optionKey : 0) | (c.shift ? shiftKey : 0) | (c.super ? cmdKey : 0);
    return RegisterEventHotKey(UInt32(k), mods, EventHotKeyID{'Utag', 1}, GetEventDispatcherTarget(), 0, &hot) == noErr ? Hotkey::Active : Hotkey::Taken;
}
void pumpHotkeys() {}

// ---- life cycle ----
static fs::path agent() { return configDir().parent_path().parent_path() / "LaunchAgents/dev.agichaos.utage.plist"; }
bool startAtLogin() { std::error_code ec; return fs::exists(agent(), ec); }
void setStartAtLogin(bool on) {
    std::error_code ec;
    if (!on) { fs::remove(agent(), ec); return; }
    @autoreleasepool {
        NSDictionary* d = @{@"Label": @"dev.agichaos.utage", @"ProgramArguments": @[NSBundle.mainBundle.executablePath, @"--background"], @"RunAtLoad": @YES, @"ProcessType": @"Interactive", @"AssociatedBundleIdentifiers": @"dev.agichaos.utage"};
        fs::create_directories(agent().parent_path(), ec);
        [d writeToURL:[NSURL fileURLWithPath:@(agent().c_str())] error:nil];
    }
}
bool iconShown() { NSWindow* w = item.button.window; return w && w.frame.size.height > 1; } // a lost item keeps its width and has no height
bool freshBackground() { // Apple's OpenGL keeps about 100 MB until the process ends
    // A new process, not a new image in this one: the menu bar belongs to the old one, and macOS
    // left an empty space there when the same process asked for a second item.
    stopListening();
    if (item) { [NSStatusBar.systemStatusBar removeStatusItem:item]; item = nil; }
    const std::string self = NSBundle.mainBundle.executablePath.UTF8String;
    char* const argv[] = {const_cast<char*>(self.c_str()), const_cast<char*>("--background"), nullptr};
    posix_spawnattr_t a; posix_spawnattr_init(&a);
    posix_spawnattr_setflags(&a, POSIX_SPAWN_CLOEXEC_DEFAULT | POSIX_SPAWN_SETSID);
    pid_t child = 0;
    const int bad = posix_spawn(&child, self.c_str(), nullptr, &a, argv, environ);
    posix_spawnattr_destroy(&a);
    return !bad;
}
bool reduceMotion() {
    static double asked = -10; static bool on;
    if (now() - asked > 2) { asked = now(); on = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion; }
    return on;
}
std::vector<Reading> japanese(const std::string& text) {
    std::vector<Reading> out;
    @autoreleasepool {
        NSString* s = [NSString stringWithUTF8String:text.c_str()];
        if (!s) return out;
        CFLocaleRef ja = CFLocaleCreate(nullptr, CFSTR("ja"));
        CFStringTokenizerRef t = CFStringTokenizerCreate(nullptr, (__bridge CFStringRef)s, CFRangeMake(0, CFIndex(s.length)), kCFStringTokenizerUnitWordBoundary, ja);
        auto chars = [&](CFIndex units) { return [[s substringToIndex:NSUInteger(units)] lengthOfBytesUsingEncoding:NSUTF32LittleEndianStringEncoding] / 4; };
        while (t && CFStringTokenizerAdvanceToNextToken(t) != kCFStringTokenizerTokenNone) {
            const CFRange r = CFStringTokenizerGetCurrentTokenRange(t);
            Reading w{chars(r.location), chars(r.location + r.length), {}};
            if (CFTypeRef latin = CFStringTokenizerCopyCurrentTokenAttribute(t, kCFStringTokenizerAttributeLatinTranscription)) {
                w.latin = ((__bridge NSString*)CFStringRef(latin)).UTF8String;
                CFRelease(latin);
            }
            out.push_back(std::move(w));
        }
        if (t) CFRelease(t);
        CFRelease(ja);
    }
    return out;
}
void trimMemory() { malloc_zone_pressure_relief(nullptr, 0); }
size_t residentMemory() { // what Activity Monitor calls Memory
    task_vm_info_data_t i; mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    return task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&i), &n) == KERN_SUCCESS ? size_t(i.phys_footprint) : 0;
}
}
