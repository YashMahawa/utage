// Linux: a layer-shell surface where the desktop offers one, a borderless
// full-screen window everywhere else.
#include "platform.hpp"
#include "util.hpp"
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <SDL3/SDL.h>
#include <sys/stat.h>
#include <poll.h>
#include <unistd.h>
#include <wayland-client.h>
#define namespace namespace_ // the generated C header uses it as a name
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace
#include "wlr-screencopy-unstable-v1-client-protocol.h"
#include <sys/mman.h>
#include <unistd.h>

namespace plat {
static zwlr_layer_shell_v1* shell;
static zwlr_layer_surface_v1* layer;
static SDL_Window* overlay;
static bool configured, looked;

void beforeVideo() {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
    SDL_SetHint(SDL_HINT_VIDEO_WAYLAND_SCALE_TO_DISPLAY, "0");
}
static void bindShell(wl_display* d) {
    if (looked) return;
    looked = true;
    static const wl_registry_listener l = {
        [](void*, wl_registry* r, uint32_t name, const char* iface, uint32_t version) {
            if (!strcmp(iface, zwlr_layer_shell_v1_interface.name)) shell = static_cast<zwlr_layer_shell_v1*>(wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, std::min(version, 4u)));
        }, [](void*, wl_registry*, uint32_t) {}};
    // A private queue keeps this round trip out of SDL's own event handling.
    wl_event_queue* q = wl_display_create_queue(d);
    auto* wrapped = static_cast<wl_display*>(wl_proxy_create_wrapper(d));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapped), q);
    wl_registry* reg = wl_display_get_registry(wrapped);
    wl_proxy_wrapper_destroy(wrapped);
    wl_registry_add_listener(reg, &l, nullptr);
    wl_display_roundtrip_queue(d, q);
    wl_registry_destroy(reg);
    if (shell) wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(shell), nullptr);
    wl_event_queue_destroy(q);
}
static void* bindGlobal(wl_display* d, const wl_interface* want, uint32_t version) {
    struct Ask { const wl_interface* want; uint32_t version; void* got; } ask{want, version, nullptr};
    static const wl_registry_listener l = {
        [](void* u, wl_registry* r, uint32_t name, const char* iface, uint32_t) { auto* a = static_cast<Ask*>(u); if (!a->got && !strcmp(iface, a->want->name)) a->got = wl_registry_bind(r, name, a->want, a->version); },
        [](void*, wl_registry*, uint32_t) {}};
    wl_event_queue* q = wl_display_create_queue(d);
    auto* wrapped = static_cast<wl_display*>(wl_proxy_create_wrapper(d));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapped), q);
    wl_registry* reg = wl_display_get_registry(wrapped);
    wl_proxy_wrapper_destroy(wrapped);
    wl_registry_add_listener(reg, &l, &ask);
    wl_display_roundtrip_queue(d, q);
    wl_registry_destroy(reg);
    if (ask.got) wl_proxy_set_queue(static_cast<wl_proxy*>(ask.got), nullptr);
    wl_event_queue_destroy(q);
    return ask.got;
}
static const zwlr_layer_surface_v1_listener layerListener = {
    [](void*, zwlr_layer_surface_v1* s, uint32_t serial, uint32_t w, uint32_t h) {
        zwlr_layer_surface_v1_ack_configure(s, serial);
        configured = true;
        if (w && h && overlay) SDL_SetWindowSize(overlay, int(w), int(h));
    },
    [](void*, zwlr_layer_surface_v1*) { SDL_Event e{}; e.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED; e.window.windowID = overlay ? SDL_GetWindowID(overlay) : 0; SDL_PushEvent(&e); }};

// wl_display_dispatch_queue_timeout(), which only newer systems have.
static bool dispatchSoon(wl_display* d, wl_event_queue* q, int ms) {
    if (wl_display_prepare_read_queue(d, q)) return wl_display_dispatch_queue_pending(d, q) >= 0;
    wl_display_flush(d);
    pollfd p{wl_display_get_fd(d), POLLIN, 0};
    if (poll(&p, 1, ms) <= 0) { wl_display_cancel_read(d); return false; }
    return wl_display_read_events(d) >= 0 && wl_display_dispatch_queue_pending(d, q) >= 0;
}
std::vector<Snapshot> snapshots() {
    std::vector<Snapshot> out;
    if (strcmp(SDL_GetCurrentVideoDriver(), "wayland")) return out;
    auto* d = static_cast<wl_display*>(SDL_GetPointerProperty(SDL_GetGlobalProperties(), SDL_PROP_GLOBAL_VIDEO_WAYLAND_WL_DISPLAY_POINTER, nullptr));
    static wl_display* from; static zwlr_screencopy_manager_v1* mgr; static wl_shm* shm;
    if (!d) return out;
    if (from != d) { from = d; mgr = static_cast<zwlr_screencopy_manager_v1*>(bindGlobal(d, &zwlr_screencopy_manager_v1_interface, 1)); shm = static_cast<wl_shm*>(bindGlobal(d, &wl_shm_interface, 1)); }
    if (!mgr || !shm) return out;
    struct Shot { SDL_DisplayID id; zwlr_screencopy_frame_v1* frame; wl_buffer* buffer; void* map; size_t size; uint32_t format, w, h, stride; bool flip, done, failed; };
    std::vector<std::unique_ptr<Shot>> shots;
    wl_event_queue* q = wl_display_create_queue(d);
    auto* m = static_cast<zwlr_screencopy_manager_v1*>(wl_proxy_create_wrapper(mgr));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(m), q);
    static const zwlr_screencopy_frame_v1_listener listener = {
        [](void* u, zwlr_screencopy_frame_v1* f, uint32_t format, uint32_t w, uint32_t h, uint32_t stride) {
            auto* s = static_cast<Shot*>(u);
            if (s->buffer || (format != WL_SHM_FORMAT_ARGB8888 && format != WL_SHM_FORMAT_XRGB8888 && format != WL_SHM_FORMAT_ABGR8888 && format != WL_SHM_FORMAT_XBGR8888)) { s->failed = !s->buffer; return; }
            s->format = format; s->w = w; s->h = h; s->stride = stride; s->size = size_t(stride) * h;
            const int fd = memfd_create("utage-snapshot", MFD_CLOEXEC);
            if (fd < 0 || ftruncate(fd, off_t(s->size))) { if (fd >= 0) close(fd); s->failed = true; return; }
            s->map = mmap(nullptr, s->size, PROT_READ, MAP_SHARED, fd, 0);
            wl_shm_pool* pool = wl_shm_create_pool(shm, fd, int32_t(s->size));
            s->buffer = wl_shm_pool_create_buffer(pool, 0, int32_t(w), int32_t(h), int32_t(stride), format);
            wl_shm_pool_destroy(pool); close(fd);
            if (s->map == MAP_FAILED) { s->map = nullptr; s->failed = true; return; }
            s->failed = false;
            zwlr_screencopy_frame_v1_copy(f, s->buffer);
        },
        [](void* u, zwlr_screencopy_frame_v1*, uint32_t flags) { static_cast<Shot*>(u)->flip = flags & ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT; },
        [](void* u, zwlr_screencopy_frame_v1*, uint32_t, uint32_t, uint32_t) { static_cast<Shot*>(u)->done = true; },
        [](void* u, zwlr_screencopy_frame_v1*) { static_cast<Shot*>(u)->failed = true; },
        [](void*, zwlr_screencopy_frame_v1*, uint32_t, uint32_t, uint32_t, uint32_t) {},
        [](void*, zwlr_screencopy_frame_v1*, uint32_t, uint32_t, uint32_t) {},
        [](void*, zwlr_screencopy_frame_v1*) {}};
    int n = 0;
    SDL_DisplayID* ds = SDL_GetDisplays(&n);
    for (int i = 0; i < n; i++) {
        auto* o = static_cast<wl_output*>(SDL_GetPointerProperty(SDL_GetDisplayProperties(ds[i]), SDL_PROP_DISPLAY_WAYLAND_WL_OUTPUT_POINTER, nullptr));
        if (!o) continue;
        auto s = std::make_unique<Shot>(Shot{});
        s->id = ds[i]; s->frame = zwlr_screencopy_manager_v1_capture_output(m, 0, o);
        zwlr_screencopy_frame_v1_add_listener(s->frame, &listener, s.get());
        shots.push_back(std::move(s));
    }
    SDL_free(ds);
    // Never holds the player back for long: a slow answer means no picture.
    const double until = now() + 0.15;
    auto waiting = [&] { for (auto& s : shots) if (!s->done && !s->failed) return true; return false; };
    while (waiting() && now() < until) {
        timespec wait{0, long(std::max(0.001, until - now()) * 1e9)};
        if (!dispatchSoon(d, q, int(wait.tv_sec * 1000 + wait.tv_nsec / 1000000))) break;
    }
    for (auto& s : shots) {
        if (s->done && s->map) {
            Snapshot shot; shot.display = s->id; shot.w = 480; shot.h = std::max(16, int(480ll * s->h / s->w)); shot.px.resize(size_t(shot.w) * size_t(shot.h) * 4);
            const auto* src = static_cast<const uint8_t*>(s->map);
            const bool bgr = s->format == WL_SHM_FORMAT_ARGB8888 || s->format == WL_SHM_FORMAT_XRGB8888;
            for (int y = 0; y < shot.h; y++) for (int x = 0; x < shot.w; x++) { // average of a few samples per block
                int sum[3] = {};
                for (int b = 0; b < 3; b++) for (int a = 0; a < 3; a++) {
                    const uint32_t sx = uint32_t((x * 3 + a + 0.5f) * float(s->w) / float(shot.w * 3)), sy0 = uint32_t((y * 3 + b + 0.5f) * float(s->h) / float(shot.h * 3)), sy = s->flip ? s->h - 1 - sy0 : sy0;
                    const uint8_t* p = src + size_t(sy) * s->stride + size_t(sx) * 4;
                    for (int k = 0; k < 3; k++) sum[k] += p[bgr ? 2 - k : k];
                }
                uint8_t* o = &shot.px[(size_t(y) * size_t(shot.w) + size_t(x)) * 4];
                for (int k = 0; k < 3; k++) o[k] = uint8_t(sum[k] / 9);
                o[3] = 255;
            }
            out.push_back(std::move(shot));
        }
        zwlr_screencopy_frame_v1_destroy(s->frame);
        if (s->buffer) wl_buffer_destroy(s->buffer);
        if (s->map) munmap(s->map, s->size);
    }
    wl_proxy_wrapper_destroy(m);
    wl_event_queue_destroy(q);
    return out;
}

SDL_Window* openOverlay(int choice) {
    int n = 0;
    SDL_DisplayID* ds = SDL_GetDisplays(&n);
    SDL_DisplayID wanted = choice > 0 && choice <= n ? ds[choice - 1] : 0;
    SDL_free(ds);
    const SDL_WindowFlags base = SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_TRANSPARENT | SDL_WINDOW_BORDERLESS;
    SDL_Rect area{0, 0, 1920, 1080};
    SDL_GetDisplayBounds(wanted ? wanted : SDL_GetPrimaryDisplay(), &area);
    if (!strcmp(SDL_GetCurrentVideoDriver(), "wayland")) {
        auto* d = static_cast<wl_display*>(SDL_GetPointerProperty(SDL_GetGlobalProperties(), SDL_PROP_GLOBAL_VIDEO_WAYLAND_WL_DISPLAY_POINTER, nullptr));
        if (d) bindShell(d);
        if (shell) {
            SDL_PropertiesID p = SDL_CreateProperties();
            SDL_SetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Utage");
            SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, area.w);
            SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, area.h);
            SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, Sint64(base | SDL_WINDOW_RESIZABLE));
            SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_WAYLAND_SURFACE_ROLE_CUSTOM_BOOLEAN, true);
            overlay = SDL_CreateWindowWithProperties(p);
            SDL_DestroyProperties(p);
            if (!overlay) return nullptr;
            auto* surface = static_cast<wl_surface*>(SDL_GetPointerProperty(SDL_GetWindowProperties(overlay), SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr));
            auto* out = wanted ? static_cast<wl_output*>(SDL_GetPointerProperty(SDL_GetDisplayProperties(wanted), SDL_PROP_DISPLAY_WAYLAND_WL_OUTPUT_POINTER, nullptr)) : nullptr;
            configured = false;
            layer = zwlr_layer_shell_v1_get_layer_surface(shell, surface, out, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "utage");
            zwlr_layer_surface_v1_add_listener(layer, &layerListener, nullptr);
            zwlr_layer_surface_v1_set_anchor(layer, 15);
            zwlr_layer_surface_v1_set_exclusive_zone(layer, -1);
            zwlr_layer_surface_v1_set_keyboard_interactivity(layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
            wl_surface_commit(surface);
            for (int i = 0; i < 8 && !configured; i++) wl_display_roundtrip(d);
            SDL_SyncWindow(overlay);
            return overlay;
        }
    }
    overlay = SDL_CreateWindow("Utage", area.w, area.h, base | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_ALWAYS_ON_TOP);
    if (overlay && wanted) SDL_SetWindowPosition(overlay, area.x, area.y);
    return overlay;
}
void closeOverlay(SDL_Window* w) {
    if (layer) { zwlr_layer_surface_v1_destroy(layer); layer = nullptr; }
    overlay = nullptr;
    SDL_DestroyWindow(w);
}
void beforeFrame(SDL_Window*) {}
void veil(SDL_Window*) {} // Wayland shows nothing before the first picture
void afterFrame(SDL_Window*) {}
void otherGl() {}
void setOpaque(SDL_Window* w, bool solid) {
    static SDL_Window* last; static bool was; static int lw, lh;
    int ww = 0, hh = 0;
    SDL_GetWindowSize(w, &ww, &hh);
    if (w == last && was == solid && ww == lw && hh == lh) return;
    last = w; was = solid; lw = ww; lh = hh;
    if (strcmp(SDL_GetCurrentVideoDriver(), "wayland")) return;
    auto* d = static_cast<wl_display*>(SDL_GetPointerProperty(SDL_GetGlobalProperties(), SDL_PROP_GLOBAL_VIDEO_WAYLAND_WL_DISPLAY_POINTER, nullptr));
    auto* s = static_cast<wl_surface*>(SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr));
    static wl_compositor* comp; static wl_display* from;
    if (!d || !s) return;
    if (from != d) { from = d; comp = static_cast<wl_compositor*>(bindGlobal(d, &wl_compositor_interface, 1)); }
    if (!comp) return;
    wl_region* r = solid ? wl_compositor_create_region(comp) : nullptr;
    if (r) wl_region_add(r, 0, 0, ww, hh);
    wl_surface_set_opaque_region(s, r); // takes effect with the next frame
    if (r) wl_region_destroy(r);
}
void focusOverlay(SDL_Window* w) { if (!layer) SDL_RaiseWindow(w); }

static fs::path autostart() { return configDir().parent_path() / "autostart" / "utage.desktop"; }
bool startAtLogin() { std::error_code ec; return fs::exists(autostart(), ec); }
void setStartAtLogin(bool on) {
    std::error_code ec;
    const std::string self = fs::read_symlink("/proc/self/exe", ec).string(); // sessions may not look in ~/.local/bin
    if (on) writeFile(autostart(), "[Desktop Entry]\nType=Application\nName=Utage\nExec=\"" + (self.empty() ? "utage" : self) + "\" --background\nX-GNOME-Autostart-enabled=true\n");
    else fs::remove(autostart(), ec);
}
bool needsEvents() { return false; }
bool displayLost() {
    const char* v = SDL_GetCurrentVideoDriver();
    if (!v || strcmp(v, "wayland")) return false;
    auto* d = static_cast<wl_display*>(SDL_GetPointerProperty(SDL_GetGlobalProperties(), SDL_PROP_GLOBAL_VIDEO_WAYLAND_WL_DISPLAY_POINTER, nullptr));
    return d && wl_display_get_error(d);
}
bool restarts() { return true; }
void afterVideo() {}
void waitEvents(double) {}
void wakeEvents() {}
void presence(bool) {}
void dress(SDL_Window*, float, float, float) {}
bool freshBackground() {
    stopListening();
    char self[4096];
    const ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) return false;
    self[n] = 0;
    // After an update the running file is gone and Linux says so in its name; the new one is at the same path.
    if (std::string path = self; path.size() > 10 && path.compare(path.size() - 10, 10, " (deleted)") == 0) snprintf(self, sizeof self, "%s", path.substr(0, path.size() - 10).c_str());
    execl(self, "utage", "--background", nullptr);
    return false;
}
bool reduceMotion() { return false; }
std::vector<Reading> japanese(const std::string&) { return {}; }
void trimMemory() {
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}
size_t residentMemory() {
    std::istringstream in(readFile("/proc/self/statm"));
    size_t total = 0, rss = 0;
    in >> total >> rss;
    return rss * size_t(sysconf(_SC_PAGESIZE));
}
}
