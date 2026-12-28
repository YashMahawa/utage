#include <array>
#include "app.hpp"
#include "json.hpp"
#include "net.hpp"
#include "panel.hpp"
#include "platform.hpp"
#include "updates.hpp"
#include <SDL3/SDL.h>
#include <thread>
#include <SDL3/SDL_main.h>
#include <condition_variable>
#include <cstdlib>
#include <mutex>

// ---- main-thread queue ------------------------------------------------------
static std::mutex queueLock;
static std::condition_variable queueWake;
static std::vector<std::function<void()>> queue;
static bool video = false;
static Uint32 wakeEvent = 0;

void runOnMain(std::function<void()> fn) {
    std::lock_guard g(queueLock);
    queue.push_back(std::move(fn));
    queueWake.notify_one();
    if (video) { SDL_Event e{}; e.type = wakeEvent; SDL_PushEvent(&e); plat::wakeEvents(); }
}
void drain() {
    std::vector<std::function<void()>> todo;
    { std::lock_guard g(queueLock); todo.swap(queue); }
    for (auto& f : todo) f();
}
bool openUrl(const std::string& url) { return SDL_OpenURL(url.c_str()); }

void media::onChange() { app.playersChanged(); }

// ---- windows ----------------------------------------------------------------
struct Shell {
    SDL_GLContext context = nullptr;
    SDL_Window *overlay = nullptr, *window = nullptr;
    std::unique_ptr<Gfx> gfx;
    std::unique_ptr<Text> text;
    std::unique_ptr<Scene> scene;
    std::unique_ptr<Panel> panel;
    bool quit = false, showing = false, sceneOwnsGpu = false;
    double hiddenAt = 0, lastFrame = 0, lastInput = 0;
    double fps = 0, worst = 0, cpu = 0; int frames = 0; double fpsAt = 0;
    SDL_Cursor *hand = nullptr, *arrow = nullptr;

    bool startVideo() {
        if (video) return true;
        plat::beforeVideo();
        SDL_SetHint(SDL_HINT_APP_ID, "dev.agichaos.utage");
        SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
        SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
        if (!SDL_Init(SDL_INIT_VIDEO)) { SDL_Log("video: %s", SDL_GetError()); return false; }
        wakeEvent = SDL_RegisterEvents(1);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef __APPLE__
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
        SDL_GL_LoadLibrary(nullptr); // hold the driver, or closing the last window invalidates the context
        hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
        arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
        displays();
        { std::lock_guard g(queueLock); video = true; }
        plat::afterVideo();
        return true;
    }
    // Covers are fetched for the sharpest screen attached, so they stay crisp on all of them.
    static void displays() {
        int n = 0; float best = 0;
        SDL_DisplayID* ds = SDL_GetDisplays(&n);
        for (int i = 0; i < n; i++) if (const SDL_DisplayMode* m = SDL_GetDesktopDisplayMode(ds[i])) {
            const float w = float(m->w) * m->pixel_density, h = float(m->h) * m->pixel_density;
            best = std::max(best, kCover * std::max(std::min(w / 1920, h / 1080), std::min(w / 1080, h / 1760)));
        }
        SDL_free(ds);
        if (best > 0) app.art.setLargest(int(best));
    }
    bool es = false, again = false;
    bool startGl(SDL_Window* w) {
        if (context) return SDL_GL_MakeCurrent(w, context);
        context = SDL_GL_CreateContext(w);
        // Without a driver Windows answers with its own OpenGL 1.1.
        if (context && !es) {
            using GetString = const unsigned char* (SDLCALL*)(unsigned);
            const auto get = reinterpret_cast<GetString>(SDL_GL_GetProcAddress("glGetString"));
            const char* v = get ? reinterpret_cast<const char*>(get(0x1F02 /* GL_VERSION */)) : nullptr;
            if (!v || atof(v) < 3.3) { SDL_GL_DestroyContext(context); context = nullptr; }
        }
        if (!context) { // older or embedded drivers
            const bool first = !es; es = true;
            plat::otherGl();
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
            context = SDL_GL_CreateContext(w);
#ifdef _WIN32
            // The driver is switched now, but this window belongs to the old one and has to be made again.
            if (first && context) { SDL_GL_DestroyContext(context); context = nullptr; again = true; return false; }
#endif
            (void)first;
        }
        if (!context) {
            SDL_Log("OpenGL 3.3 or OpenGL ES 3.0 is needed: %s", SDL_GetError());
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kName, "Utage could not start drawing. It needs a graphics driver with OpenGL 3.3 or OpenGL ES 3.0; updating the driver may help.", nullptr);
            return false;
        }
        gfx = std::make_unique<Gfx>();
        if (!gfx->init()) return false;
        text = std::make_unique<Text>(*gfx);
        if (!text->init()) { SDL_Log("The built-in typeface is missing"); return false; }
        return true;
    }
    static float dpr(SDL_Window* w) { const float s = SDL_GetWindowDisplayScale(w); return s > 0 ? s : 1; }

    // The desktop is only looked at for the see-through style, right before it is covered.
    std::vector<plat::Snapshot> shots; SDL_DisplayID shotOf = 0;
    void look() {
        shots.clear(); shotOf = 0;
        if (S.backdrop > 1.5f) shots = plat::snapshots();
        if (!shots.empty()) { shotOf = shots[0].display; Scene::setDesktop(shots[0].px, shots[0].w, shots[0].h); }
    }
    void show() {
        if (showing) return;
        askedOpen = now();
        if (!startVideo()) return;
        if (!overlay) { look(); overlay = plat::openOverlay(int(S.screen)); fresh = 6; }
        if (overlay && !startGl(overlay) && again) { again = false; plat::closeOverlay(overlay); overlay = plat::openOverlay(int(S.screen)); }
        if (!overlay || !startGl(overlay)) { SDL_Log("overlay: %s", SDL_GetError()); if (overlay) plat::closeOverlay(overlay); overlay = nullptr; return; }
        SDL_GL_SetSwapInterval(1);
        if (!scene) { scene = std::make_unique<Scene>(*gfx, *text, false); scene->exit = [this] { hide(); }; scene->settings = [this] { hide(); openWindow(); }; }
        if (!sceneOwnsGpu) { scene->loseGpu(); sceneOwnsGpu = true; }
        plat::veil(overlay);
        SDL_ShowWindow(overlay);
        plat::focusOverlay(overlay);
        Clock::t = now(); lastFrame = 0;
        showing = true;
        scene->open();
    }
    double askedOpen = 0; bool rest = false;
    int fresh = 0; // first pictures of a new overlay
    void hide() { if (showing) { showing = false; scene->close(); SDL_ShowCursor(); } }
    void openWindow() {
        if (!startVideo()) return;
        if (window) { SDL_RaiseWindow(window); return; }
        window = SDL_CreateWindow(kName, 1360, 840, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
        if (!window) { SDL_Log("window: %s", SDL_GetError()); return; }
        const float k = dpr(window) / std::max(0.1f, SDL_GetWindowPixelDensity(window)); // Windows and X11 count real pixels
        int ww = int(1360 * k), wh = int(840 * k);
        SDL_Rect room; // small screens get a window that fits
        if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &room) && room.w > 0) { ww = std::min(ww, room.w * 94 / 100); wh = std::min(wh, room.h * 92 / 100); }
        if (ww != 1360 || wh != 840) { SDL_SetWindowSize(window, ww, wh); SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED); }
        SDL_SetWindowMinimumSize(window, std::min(ww, int(1040 * k)), std::min(wh, int(620 * k)));
        if (!startGl(window)) { SDL_DestroyWindow(window); window = nullptr; if (again) { again = false; openWindow(); } return; }
        SDL_GL_SetSwapInterval(1);
        Clock::t = now();
        panel = std::make_unique<Panel>(*gfx, *text);
        panel->openPlayer = [this] { show(); };
        panel->close = [this] { closeWindow(); };
        panel->hotkeyChanged = [this] { hotkey(); };
        hotkey();
        sceneOwnsGpu = false;
        app.art.setPixels(480);
        plat::presence(true);
        plat::dress(window, 0.07f, 0.07f, 0.08f);
        if (!overlay) look();
        plat::veil(window);
        SDL_ShowWindow(window);
        SDL_RaiseWindow(window);
        SDL_StartTextInput(window);
    }
    void closeWindow() {
        if (!window) return;
        SDL_GL_MakeCurrent(window, context);
        panel.reset();
        SDL_DestroyWindow(window);
        window = nullptr;
        plat::presence(false);
        hiddenAt = now();
    }
    void hotkey() {
        const auto r = plat::setHotkey(S.hotkey, [this] { showing ? hide() : show(); });
        if (panel) panel->hotkeyNote = r == plat::Hotkey::Manual ? "Bind “utage --toggle” in your desktop's shortcut settings" : r == plat::Hotkey::Taken ? "Another app already uses this shortcut" : "";
    }

    void frame() {
        SDL_Window* w = overlay && (showing || !scene->closed() || !window) ? overlay : window; // without a window, one more frame lets the overlay close itself
        const double start = now();
        // Frames start at slightly uneven moments but are shown at even ones. Moving
        // by whole refreshes, gently pulled towards real time, keeps motion even.
        double at = start;
        if (const double T = refresh(w); T > 0 && lastFrame) {
            const double n = std::round((start - lastFrame) / T);
            if (n >= 1 && n <= 6) { const double even = Clock::t + n * T, off = start - even; at = std::fabs(off) > 1.5 * T ? start : even + off * 0.06; }
        }
        at = std::max(at, Clock::t);
        Clock::dt = lastFrame ? clampf(float(at - Clock::t), 0, 0.1f) : 1 / 60.f;
        lastFrame = start;
        Clock::t = Clock::frame = at;
        Clock::moving = false;
        Clock::reduce = S.reduce > 0.5f || plat::reduceMotion();
        Clock::speed = S.motionSpeed / 100;
        if (w == overlay && shots.size() > 1) if (const SDL_DisplayID d = SDL_GetDisplayForWindow(w); d != shotOf)
            for (auto& s : shots) if (s.display == d) { shotOf = d; Scene::setDesktop(s.px, s.w, s.h); }
        SDL_GL_MakeCurrent(w, context);
        plat::beforeFrame(w);
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(w, &pw, &ph);
        const float s = dpr(w);
        gfx->begin(pw, ph, s);
        if (w == overlay) {
            if (!sceneOwnsGpu) { scene->loseGpu(); sceneOwnsGpu = true; }
            scene->draw(pw / s, ph / s);
            cursor(scene->wantsHand, scene->pointerHidden);
        } else {
            if (sceneOwnsGpu) { panel->loseGpu(); sceneOwnsGpu = false; }
            panel->draw(pw / s, ph / s);
            cursor(panel->wantsHand, false);
        }
        gfx->end();
        Clock::frame = 0;
        if (w == overlay) plat::setOpaque(overlay, scene->opaque());
        const double spent = now() - start;
        cpu = cpu ? cpu * 0.95 + spent * 0.05 : spent;
        worst = std::max(worst, spent);
        SDL_GL_SwapWindow(w);
        plat::afterFrame(w);
        // The first pictures prepare the graphics and can take longer than the opening itself, which must still be seen.
        if (w == overlay && showing && fresh) { fresh--; if (now() - start > 0.05 && now() - askedOpen < 0.7) { Clock::t = now(); lastFrame = 0; scene->reopen(); } }
        trace[traceAt] = {start, at, spent, now() - start - spent, w == overlay ? double(scene->lyricOffset()) : 0}; traceAt = (traceAt + 1) % trace.size();
        if (++frames, start - fpsAt >= 1) { fps = frames / (start - fpsAt); frames = 0; fpsAt = start; }
        if (overlay && !showing && scene->closed()) {
            SDL_GL_MakeCurrent(window, window ? context : nullptr);
            plat::closeOverlay(overlay);
            overlay = nullptr; hiddenAt = now();
            shots.clear();
            if (!window) Scene::setDesktop({}, 0, 0);
        }
    }
    std::array<std::array<double, 5>, 900> trace{}; size_t traceAt = 0;
    double refresh(SDL_Window* w) {
        static double period = 0, asked = -10; static SDL_Window* last = nullptr;
        if (w != last || now() - asked > 2) {
            last = w; asked = now();
            const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(w));
            period = m && m->refresh_rate > 20 ? 1 / double(m->refresh_rate) : 0;
        }
        return period;
    }
    void cursor(bool point, bool hidden) {
        static int last = -1;
        const int want = hidden ? 2 : point;
        if (want == last) return;
        last = want;
        if (hidden) SDL_HideCursor(); else { SDL_ShowCursor(); SDL_SetCursor(point ? hand : arrow); }
    }
    bool visible() const {
        if (overlay) return true;
        return window && !(SDL_GetWindowFlags(window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED | SDL_WINDOW_HIDDEN));
    }
    // Longest gap to leave before the next frame; 0 follows the display.
    double pace() const {
        double cap = S.fps == 1 ? 1 / 60.0 : S.fps == 2 ? 1 / 30.0 : 0;
        const bool calm = !Clock::moving && now() - lastInput > 1.2 && !app.player.playing;
        if (calm && S.bgFps != 1) cap = std::max(cap, S.bgFps == 2 ? 1.0 : 1 / 30.0);
        if (!overlay && window && !(SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS)) cap = std::max(cap, 1 / 30.0);
        return cap;
    }
    void handle(const SDL_Event& e) {
        if (e.type == wakeEvent) return;
        if (e.type >= SDL_EVENT_DISPLAY_FIRST && e.type <= SDL_EVENT_DISPLAY_LAST) displays();
        const bool over = overlay && e.window.windowID == SDL_GetWindowID(overlay);
        const bool pan = window && panel && e.window.windowID == SDL_GetWindowID(window);
        SDL_Window* w = over ? overlay : window;
        auto scaleOf = [&] { return SDL_GetWindowPixelDensity(w) / dpr(w); };
        switch (e.type) {
        case SDL_EVENT_QUIT:
#ifdef __APPLE__
            quit = true; // Cmd+Q, or the system is logging out
#else
            closeWindow(); hide();
#endif
            break;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: if (over) hide(); else if (pan) closeWindow(); break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: if (over) scene->leave(); else if (pan) panel->move(-1e6f, -1e6f); break;
        case SDL_EVENT_MOUSE_MOTION: { lastInput = now(); const float k = scaleOf(); if (over) scene->move(e.motion.x * k, e.motion.y * k); else if (pan) panel->move(e.motion.x * k, e.motion.y * k); break; }
        case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: {
            lastInput = now();
            if (e.button.button != SDL_BUTTON_LEFT) break;
            const float k = scaleOf();
            if (over) { scene->move(e.button.x * k, e.button.y * k); scene->button(e.button.down); }
            else if (pan) { panel->move(e.button.x * k, e.button.y * k); panel->button(e.button.down, e.button.clicks); }
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL: { lastInput = now(); const float f = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f; if (over) scene->wheel(e.wheel.x * f, e.wheel.y * f); else if (pan) panel->wheel(e.wheel.y * f); break; }
        case SDL_EVENT_TEXT_INPUT: if (pan) panel->typed(e.text.text); break;
        case SDL_EVENT_KEY_DOWN: {
            lastInput = now();
            const auto m = e.key.mod;
            if (over) scene->key(int(e.key.key), m & (SDL_KMOD_ALT | SDL_KMOD_CTRL | SDL_KMOD_GUI));
            else if (pan) panel->key(int(e.key.key), m & SDL_KMOD_CTRL, m & SDL_KMOD_ALT, m & SDL_KMOD_SHIFT, m & SDL_KMOD_GUI, SDL_GetKeyName(e.key.key));
            break;
        }
        default: break;
        }
    }
    // Where the process must stay alive, give back everything graphical instead.
    void dropGpu() {
        if (!context) return;
        // Drivers need a window behind the context while things are deleted.
        SDL_Window* w = overlay ? overlay : window, *spare = w ? nullptr : SDL_CreateWindow("", 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        SDL_GL_MakeCurrent(w ? w : spare, context);
        scene.reset(); panel.reset(); text.reset(); gfx.reset();
        SDL_GL_MakeCurrent(nullptr, nullptr);
        SDL_GL_DestroyContext(context);
        if (spare) SDL_DestroyWindow(spare);
        context = nullptr; sceneOwnsGpu = false;
    }
    void release() {
        dropGpu();
        app.art.release();
        plat::trimMemory();
    }
    void stop() {
        dropGpu();
        if (overlay) plat::closeOverlay(overlay);
        overlay = nullptr;
    }
};

static const char* help =
    "Usage: utage [option]\n"
    "  (none)         open the settings window\n"
    "  --settings [Page]\n"
    "  --toggle       open or close the player\n"
    "  --show, --hide\n"
    "  --background   stay ready without a window\n"
    "  --status       print what the running copy is doing\n"
    "  --update       look for a new version now and install it\n"
    "  --quit         stop the running copy\n"
    "  --version\n";

int main(int argc, char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--spell") { // how a line reads in Latin letters
        LyricLine l; l.text = argv[2];
        puts(lyr::romanised({l}, true)[0].text.c_str());
        return 0;
    }
    if (argc >= 4 && std::string_view(argv[1]) == "--cover") { // which cover a song would get; a reply on stdin is judged, without one the searches are printed
        TrackInfo t; t.title = argv[2]; t.artist = argv[3]; t.length = argc > 4 ? atof(argv[4]) : 0;
        std::string body; if (argc > 5) for (char b[4096]; const size_t n = fread(b, 1, sizeof b, stdin);) body.append(b, n);
        coverReport(t, body, argc > 5 ? size_t(atoi(argv[5])) : 0);
        return 0;
    }
    if (argc >= 3 && std::string_view(argv[1]) == "--tune") { tuneReport(argc - 2, argv + 2); return 0; } // saved lyrics: is anything moved, and does damage get repaired
    if (argc >= 2 && std::string_view(argv[1]) == "--tidy") { loadSettings(); trimCache(false); std::this_thread::sleep_for(std::chrono::seconds(2)); net::stop(); return 0; }
    if (argc >= 5 && std::string_view(argv[1]) == "--art") { // both covers of a song, as the player gets them: "title" "artist" seconds ["album"]
        loadSettings(); app.art.setPixels(800);
        app.art.track({argv[2], argv[3], argc > 5 ? argv[5] : "", "", atof(argv[4])}, "");
        for (const double t0 = now(); now() - t0 < 30;) { drain(); app.art.tick(); if (now() - t0 > 2 && app.art.settled()) break; std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
        printf("%s | still %s | moving %s\n", argv[2], app.art.cover ? fs::path(app.art.cover->path).filename().string().c_str() : "none", app.art.video.empty() ? "none" : fs::path(app.art.video).filename().string().c_str());
        net::stop(); return 0;
    }
    if (argc >= 5 && std::string_view(argv[1]) == "--dial") { // the ruler: "title" "artist" seconds [source=seconds | source | reset | play]…
        loadSettings(); S.romanise = 0;
        auto wait = [] { for (const double until = now() + 25; now() < until;) { drain(); lyricTick(app.lyrics); if (app.lyrics.settled()) break; std::this_thread::sleep_for(std::chrono::milliseconds(10)); } drain(); };
        auto play = [&](const char* title) { app.saveTiming(); app.player.title = title; app.player.artist = argv[3]; app.player.length = atof(argv[4]); app.loadTiming(); app.lyrics.track({title, argv[3], "", "", app.player.length}); app.sourceShown(); wait(); };
        auto tell = [](const char* what) { const auto* c = app.lyrics.current(); printf("%-18s %-13s dial %+.1f  first line %7.2f%s\n", what, app.timingSource.c_str(), double(S.offset), app.lyrics.lines.empty() ? -1 : app.lyrics.lines[0].time, c && c->fitted ? "  fitted" : ""); };
        play(argv[2]); tell("open");
        for (int i = 5; i < argc; i++) {
            const std::string a = argv[i]; const size_t eq = a.find('=');
            if (a == "play") { play("something else"); play(argv[2]); }
            else if (a == "reload") { app.lyrics.refetch(); wait(); }
            else { app.lyrics.select(a.substr(0, eq), true); wait(); if (eq != a.npos) { S.offset = float(atof(a.c_str() + eq + 1)); app.saveTiming(); } }
            tell(argv[i]);
        }
        net::stop(); return 0;
    }
    if (argc >= 6 && std::string_view(argv[1]) == "--captions") { loadSettings(); captionReport(argv[2], argv[3], atof(argv[4]), argv[5]); net::stop(); return 0; }
    if (argc >= 5 && std::string_view(argv[1]) == "--lyrics") { // the whole search for one song: "title" "artist" seconds ["album"]
        loadSettings(); if (argc < 7) S.romanise = 0; // a seventh word keeps the spelling settings
        TrackInfo t; t.title = argv[2]; t.artist = argv[3]; t.length = atof(argv[4]); if (argc > 5) t.album = argv[5];
        app.lyrics.track(t);
        for (const double until = now() + 50; now() < until;) { drain(); lyricTick(app.lyrics); if (app.lyrics.settled()) break; std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
        for (const double until = now() + 1; now() < until;) { drain(); std::this_thread::sleep_for(std::chrono::milliseconds(10)); } // the shown text is still being prepared
        const LyricSource* c = app.lyrics.current();
        printf("%zu sources, shown: %s (%.0f s), known as: %s\n", app.lyrics.sources.size(), c ? c->name.c_str() : "none", c ? c->length : 0, app.lyrics.knownAs().c_str());
        for (auto& l : app.lyrics.lines) printf("%7.2f %5.2f  %s\n", l.time, l.dur, l.text.c_str());
        net::stop();
        return 0;
    }
    std::string cmd = "settings";
    if (argc > 1) {
        cmd = argv[1];
        while (!cmd.empty() && cmd[0] == '-') cmd.erase(0, 1);
        if (cmd == "version") { printf("%s %s\n", kName, kVersion); return 0; }
        static const std::vector<std::string> known{"toggle", "show", "hide", "background", "status", "trace", "quit", "settings", "update", "rest", "next", "previous", "play-pause"};
        if (std::find(known.begin(), known.end(), cmd) == known.end()) { fputs(help, cmd == "help" || cmd == "h" ? stdout : stderr); return cmd == "help" || cmd == "h" ? 0 : 2; }
    }
    if (cmd == "settings" && argc > 2) cmd = std::string("page ") + argv[2];
    std::string reply;
    if (plat::send(cmd, reply)) { if (!reply.empty() && reply != "ok") puts(reply.c_str()); return 0; }
    if (cmd == "quit" || cmd == "hide" || cmd == "status" || cmd == "trace") { fputs("Utage is not running\n", stderr); return cmd == "status"; }

    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1"); // a stop request from the system stops the app
    loadSettings();
    static Shell shell;
    auto run = [&](const std::string& c) -> std::string {
        if (c == "toggle") { if (shell.showing) shell.hide(); else shell.show(); }
        else if (c == "show") shell.show();
        else if (c == "hide") shell.hide();
        else if (c == "settings") shell.openWindow();
        else if (c.rfind("page ", 0) == 0) { shell.openWindow(); if (shell.panel) shell.panel->go(c.substr(5)); }
        else if (c == "next") media::next(app.player.id);
        else if (c == "previous") media::previous(app.player.id);
        else if (c == "play-pause") app.toggle();
        else if (c == "update") { if (!updates::possible()) return "This copy was not installed from a download, so it does not update itself"; updates::now(); return updates::help(); }
        else if (c == "rest") { if (shell.window || shell.overlay) return "Utage is open"; shell.rest = true; } // give the memory back now instead of in a while
        else if (c == "quit") shell.quit = true;
        else if (c == "trace") { // recent frames: start, shown time, work, swap, lyric position
            std::string o;
            char b[128];
            for (size_t i = 0; i < shell.trace.size(); i++) { const auto& r = shell.trace[(shell.traceAt + i) % shell.trace.size()]; if (r[0] > 0) { snprintf(b, sizeof b, "%.2f %.2f %.2f %.2f %.2f\n", r[0] * 1000, r[1] * 1000, r[2] * 1000, r[3] * 1000, r[4]); o += b; } }
            return o;
        }
        else if (c == "status") {
            Json j = Json::object();
            j.set("version", std::string(kVersion)); if (updates::possible()) { j.set("update", updates::label()); j.set("update_note", updates::help()); } j.set("showing", shell.showing); j.set("settings", shell.window != nullptr);
            j.set("player", app.player.name); j.set("title", app.player.title); j.set("position", app.position()); j.set("playing", app.player.playing);
            j.set("lyrics", double(app.lyrics.lines.size())); j.set("source", app.lyrics.selected); j.set("cover", app.art.cover != nullptr); j.set("video", !app.art.video.empty()); j.set("moving", shell.scene && shell.scene->moving()); j.set("cover_changes", double(shell.scene ? shell.scene->swaps : 0));
            j.set("fps", shell.fps); j.set("frame_ms", shell.cpu * 1000); j.set("gpu_ms", double(shell.gfx ? shell.gfx->gpuMs : 0)); j.set("worst_ms", shell.worst * 1000); shell.worst = 0;
            j.set("draw_calls", double(shell.gfx ? shell.gfx->calls : 0)); j.set("quads", double(shell.gfx ? shell.gfx->instances : 0));
#ifdef __APPLE__
            j.set("menu_icon", plat::iconShown());
#endif
            j.set("memory_mb", double(plat::residentMemory()) / 1048576);
            return j.dump();
        }
        return "ok";
    };
    if (!plat::listen(run)) {
        if (plat::send(cmd, reply)) return 0; // another copy won the race to start
        fputs("Utage could not open its control socket\n", stderr); return 1; }
    media::start();
    if (plat::needsEvents()) shell.startVideo();
    S.autostart = plat::startAtLogin();
    shell.hotkey();
    updates::start();
    run(cmd);
    bool drew = false, renew = false, reopen = false;
    const double started = now();
    double tidyAt = started + 90; // well after the first song has loaded, then once a day
    while (!shell.quit) {
        // The driver can wait forever on a connection that is gone, so leave without touching it. The next start gets a new one.
        if (video && plat::displayLost()) {
            SDL_Log("The connection to the desktop was lost");
            if (app.settingsDirty) { saveSettings(); app.saveTiming(); }
            plat::stopListening(); media::stop(); net::stop();
            std::_Exit(1);
        }
        drain();
        if (shell.quit) break;
        lyricTick(app.lyrics); app.art.tick(); app.tick(); plat::pumpHotkeys(); updates::tick();
        const bool away = !shell.window && !shell.overlay && now() - std::max(shell.hiddenAt, started) > 600;
        if (updates::wanted() || (updates::ready() && S.autoUpdate > 0.5f && away)) { renew = true; reopen = shell.window != nullptr; break; }
        if (now() > tidyAt) { tidyAt = now() + 86400; trimCache(false); }
        if (app.settingsDirty && now() - app.settingsAt > 0.5) { app.settingsDirty = false; saveSettings(); app.saveTiming(); }
        if (!video) {
            std::unique_lock g(queueLock);
            const bool busy = app.lyrics.loading || app.art.looking || app.between();
            if (busy) queueWake.wait_for(g, std::chrono::milliseconds(200), [] { return !queue.empty(); });
            else queueWake.wait_for(g, std::chrono::minutes(10), [] { return !queue.empty(); }); // a look at the calendar costs nothing
            continue;
        }
        SDL_Event e;
        if (shell.visible()) {
            const double due = shell.lastFrame + shell.pace();
            for (;;) { // sleep out the rest of a capped frame, but answer input at once
                const double left = due - now();
                if (left <= 0.0008) break;
                if (SDL_WaitEventTimeout(&e, std::max(1, int(left * 1000)))) { shell.handle(e); if (e.type != wakeEvent && e.type >= SDL_EVENT_KEY_DOWN && e.type < SDL_EVENT_FINGER_DOWN) break; if (e.type == wakeEvent) break; }
            }
            while (SDL_PollEvent(&e)) shell.handle(e);
            if (shell.visible()) { shell.frame(); drew = true; }
        } else {
            if (shell.rest) { shell.rest = false; drew = true; shell.hiddenAt = -1e9; }
            const bool idle = drew && !shell.window && !shell.overlay;
            const double left = idle ? shell.hiddenAt + S.keepReady - now() : 1;
            if (idle && left <= 0 && !app.settingsDirty) { drew = false; if (!plat::restarts()) shell.release(); else { media::stop(); net::stop(); plat::freshBackground(); shell.quit = true; } }
            // Without a window SDL would look for events a thousand times a second.
            if (!shell.window && !shell.overlay) {
                const bool busy = app.lyrics.loading || app.art.looking || app.between() || app.settingsDirty;
                const double nap = busy ? 0.2 : idle ? std::clamp(left, 0.05, 60.0) : 60;
                std::unique_lock g(queueLock);
                if (queue.empty()) {
                    if (plat::needsEvents()) { g.unlock(); plat::waitEvents(nap); }
                    else queueWake.wait_for(g, std::chrono::duration<double>(nap), [] { return !queue.empty(); });
                }
                if (g.owns_lock()) g.unlock();
                while (SDL_PollEvent(&e)) shell.handle(e);
            } else if (SDL_WaitEventTimeout(&e, 1000)) shell.handle(e);
        }
    }
    if (app.settingsDirty) { saveSettings(); app.saveTiming(); }
    plat::stopListening();
    media::stop();
    net::stop();
    shell.stop();
    if (video) SDL_Quit();
    if (renew && !updates::install(reopen)) plat::freshBackground();
    return 0;
}
