#include "video.hpp"
#include <SDL3/SDL_loadso.h>
#include "video_plugin.h"
static const UtageVideoApi* api() {
    static const UtageVideoApi* a = [] () -> const UtageVideoApi* {
#ifdef _WIN32
        const char* n = "utage-video.dll";
#elif defined(__APPLE__)
        const char* n = "libutage-video.dylib";
#else
        const char* n = "libutage-video.so";
#endif
        for (auto p : {assetPath("").parent_path() / n, assetPath("").parent_path() / ".." / n, assetPath("").parent_path() / "../../lib/utage" / n, assetPath("").parent_path() / "../Frameworks" / n, fs::path(UTAGE_BUILD_DIR) / n}) {
            std::error_code ec;
            if (!fs::exists(p, ec)) continue;
            if (SDL_SharedObject* so = SDL_LoadObject(p.string().c_str())) if (auto f = SDL_LoadFunction(so, "utage_video_api")) return reinterpret_cast<const UtageVideoApi* (*)()>(f)();
        }
        return nullptr;
    }();
    return a;
}
std::unique_ptr<VideoClip> VideoClip::open(const std::string& path, int side) {
    if (!api()) return nullptr;
    void* s = api()->open(path.c_str(), side);
    if (!s) return nullptr;
    std::unique_ptr<VideoClip> c(new VideoClip);
    c->state = s;
    return c;
}
VideoClip::~VideoClip() { if (state) api()->close(state); }
bool VideoClip::frame(std::vector<uint8_t>& out, int& w, int& h) {
    const uint8_t* px = api()->frame(state, &w, &h);
    if (!px) return false;
    out.assign(px, px + size_t(w) * size_t(h) * 4);
    api()->done(state);
    return true;
}
void VideoClip::pause(bool p) { api()->pause(state, p); }
