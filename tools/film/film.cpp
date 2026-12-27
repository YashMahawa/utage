// Renders Utage frame by frame on a scripted clock and mouse, for films and screenshots.
// The drawing code is the app's own; only the clock, the pointer and the player are pretend.
//   SDL_VIDEODRIVER=offscreen utage-film script.txt out.mp4|out.png
// Script lines:
//   size W H SCALE        view scene|panel        pre SECONDS       end SECONDS
//   set KEY VALUE         preset NAME             song ARTIST|TITLE|ALBUM|LENGTH|POSITION|COVER FILE
//   at T move X Y [DUR]   at T down | up | wheel N | key NAME | song … | set … | preset … | open | close
#include "app.hpp"
#include "net.hpp"
#include "panel.hpp"
#include "platform.hpp"
#include "sysvolume.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <condition_variable>
#include <mutex>
#include <sstream>
#include <thread>

double filmClock = 1000;
static std::mutex lock_; static std::vector<std::function<void()>> todo_;
void runOnMain(std::function<void()> f) { std::lock_guard g(lock_); todo_.push_back(std::move(f)); }
static void drain() { std::vector<std::function<void()>> t; { std::lock_guard g(lock_); t.swap(todo_); } for (auto& f : t) f(); }
bool openUrl(const std::string&) { return false; }

static std::vector<Player> ps;
namespace media {
void start() {} void stop() {}
const std::vector<Player>& players() { return ps; }
void onChange() { app.playersChanged(); }
static void at(double s) { ps[0].position = s; ps[0].stamp = now(); onChange(); }
void playPause(const std::string&) { const double p = ps[0].position + (ps[0].playing ? now() - ps[0].stamp : 0); ps[0].playing = !ps[0].playing; at(p); }
void next(const std::string&) {} void previous(const std::string&) {}
void seek(const std::string&, const std::string&, double s) { at(s); }
void setVolume(const std::string&, double v) { ps[0].volume = v; onChange(); }
void setShuffle(const std::string&, bool on) { ps[0].shuffle = on; onChange(); }
void setRepeat(const std::string&, int m) { ps[0].repeat = m; onChange(); }
}

static void setValue(const std::string& k, float v) { for (auto& s : settingTable()) if (s.value && k == s.key) { *s.value = v; return; } fprintf(stderr, "no setting %s\n", k.c_str()); }
static void song(const std::string& line) {
    std::vector<std::string> f; std::stringstream in(line); for (std::string x; std::getline(in, x, '|');) f.push_back(trim(x));
    f.resize(6);
    Player p; p.id = "film"; p.name = "Chrome"; p.artist = f[0]; p.title = f[1]; p.album = f[2]; p.track = f[1]; p.length = atof(f[3].c_str());
    p.position = atof(f[4].c_str()); p.art = f[5]; // a cover from disk, when the song has none saved
    p.stamp = now(); p.started = now(); p.volume = 0.8; p.playing = p.canSeek = p.canNext = p.canPrev = true; p.shuffle = 0; p.repeat = 0;
    ps = {p};
    Player q = p; q.id = "film2"; q.name = "Spotify"; q.title = "Paused"; q.artist = ""; q.playing = false; ps.push_back(q);
    media::onChange();
}
// The clock stands still while lyrics and covers come off the disk.
static void settle() {
    for (int i = 0; i < 500; i++) {
        drain(); lyricTick(app.lyrics); app.art.tick(); app.tick();
        if (app.art.cover && !app.lyrics.lines.empty() && !app.lyrics.loading && i > 12) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    fprintf(stderr, "still missing: %s%s\n", app.art.cover ? "" : "cover ", app.lyrics.lines.empty() ? "lyrics" : "");
}

int main(int argc, char** argv) {
    if (argc < 3) { fputs("utage-film script out\n", stderr); return 2; }
    struct Cue { double t; std::string cmd, rest; bool done = false; };
    std::vector<Cue> cues; std::vector<std::string> setup;
    int w = 1920, h = 1080; float scale = 1; bool panelView = false, alpha = false; double pre = 1, end = 3;
    std::stringstream in(readFile(argv[1]));
    for (std::string l; std::getline(in, l);) {
        l = trim(l); if (l.empty() || l[0] == '#') continue;
        std::stringstream s(l); std::string c; s >> c;
        if (c == "alpha") alpha = true; else if (c == "size") s >> w >> h >> scale; else if (c == "view") { s >> c; panelView = c == "panel"; } else if (c == "pre") s >> pre; else if (c == "end") s >> end;
        else if (c == "at") { Cue q; s >> q.t >> q.cmd; std::getline(s, q.rest); q.rest = trim(q.rest); cues.push_back(q); }
        else setup.push_back(l);
    }
    std::stable_sort(cues.begin(), cues.end(), [](auto& a, auto& b) { return a.t < b.t; });
    loadSettings();
    if (!SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_Window* win = SDL_CreateWindow("film", w, h, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    SDL_GLContext gl = win ? SDL_GL_CreateContext(win) : nullptr;
    if (!gl) { fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
    Gfx gfx; if (!gfx.init()) return 1;
    Text text(gfx); if (!text.init()) return 1;
    auto readPixels = reinterpret_cast<void (APIENTRY*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)>(SDL_GL_GetProcAddress("glReadPixels"));
    Clock::t = now();
    app.art.setLargest(1400);
    std::unique_ptr<Scene> scene; std::unique_ptr<Panel> panel;
    float mx = -1e6f, my = -1e6f, fx = 0, fy = 0, tx = 0, ty = 0; double m0 = 0, md = 0; bool moving = false;
    auto run = [&](const std::string& c, const std::string& r) {
        std::stringstream a(r);
        if (c == "set") { std::string k; float v; a >> k >> v; setValue(k, v); if (scene) scene->invalidate(); }
        else if (c == "offset") a >> S.offset;
        else if (c == "source") app.lyrics.select(r, true);
        else if (c == "preset") { for (auto& p : presets()) if (p.name == r) applyPreset(p); if (scene) scene->invalidate(); }
        else if (c == "song") { song(r); settle(); }
        else if (c == "open") scene->open(); else if (c == "close") scene->close();
        else if (c == "page") panel->go(r);
        else if (c == "move") { double d = 0; a >> tx >> ty; a >> d; if (mx < -1e5f) { mx = tx - 1; my = ty; } fx = mx; fy = my; m0 = Clock::t; md = d; moving = true; }
        else if (c == "down" || c == "up") { if (scene) scene->button(c == "down"); else panel->button(c == "down", 1); }
        else if (c == "wheel") { float d; a >> d; if (scene) scene->wheel(0, d); else panel->wheel(d); }
        else if (c == "key") { if (scene) scene->key(int(SDL_GetKeyFromName(r.c_str())), false); }
        else fprintf(stderr, "unknown: %s\n", c.c_str());
    };
    for (auto& l : setup) { const auto sp = l.find(' '); run(l.substr(0, sp), sp == l.npos ? "" : trim(l.substr(sp))); }
    S.motionCover = 0; app.touchSettings(); app.settingsDirty = false;
    if (panelView) panel = std::make_unique<Panel>(gfx, text); else { scene = std::make_unique<Scene>(gfx, text, false); scene->exit = [&] { scene->close(); }; scene->open(); }
    settle();
    const std::string out = argv[2]; const bool still = out.size() > 4 && out.substr(out.size() - 4) == ".png";
    const std::string enc = "ffmpeg -v error -y -f rawvideo -pix_fmt rgba -s " + std::to_string(w) + "x" + std::to_string(h) + " -r 60 -i - -vf vflip,format=" + (still ? "rgb24 -frames:v 1 '" : "yuv444p -c:v libx264 -preset ultrafast -crf 8 -color_range tv '") + out + "'";
    // The overlay's transparency goes to a second, grey film: out.mp4.alpha.mp4
    const std::string grey = "ffmpeg -v error -y -f rawvideo -pix_fmt rgba -s " + std::to_string(w) + "x" + std::to_string(h) + " -r 60 -i - -vf vflip,alphaextract,format=gray -c:v libx264 -preset ultrafast -crf 8 '" + out + ".alpha.mp4'";
    if (out == "bench") { // how long the graphics chip needs per frame; nothing is written
        auto finish = reinterpret_cast<void (APIENTRY*)()>(SDL_GL_GetProcAddress("glFinish"));
        auto name = reinterpret_cast<const GLubyte* (APIENTRY*)(GLenum)>(SDL_GL_GetProcAddress("glGetString"));
        std::vector<double> all, own;
        const double zero = filmClock;
        for (int f = 0; f < int(end * 60); f++) {
            filmClock = zero + f / 60.0;
            Clock::dt = 1 / 60.f; Clock::t = Clock::frame = now(); Clock::moving = false; Clock::speed = S.motionSpeed / 100;
            const Uint64 a = SDL_GetTicksNS();
            drain(); lyricTick(app.lyrics); app.art.tick(); app.tick();
            gfx.begin(w, h, scale);
            if (scene) scene->draw(w / scale, h / scale); else panel->draw(w / scale, h / scale);
            gfx.end(); Clock::frame = 0;
            const Uint64 b = SDL_GetTicksNS();
            finish();
            if (f > 5) { own.push_back(double(b - a) / 1e6); all.push_back(double(SDL_GetTicksNS() - a) / 1e6); }
        }
        std::sort(all.begin(), all.end()); std::sort(own.begin(), own.end());
        auto at = [](const std::vector<double>& v, double q) { return v[size_t(q * double(v.size() - 1))]; };
        printf("%s, %dx%d: typical %.2f ms, slowest 1%% %.2f ms, processor part %.2f ms (%zu frames)\n", reinterpret_cast<const char*>(name(GL_RENDERER)), w, h, at(all, 0.5), at(all, 0.99), at(own, 0.5), all.size());
        const double mb = 1048576, open = double(plat::residentMemory()) / mb;
        scene.reset(); panel.reset(); app.art.release();
        text.~Text(); gfx.~Gfx();
        SDL_GL_MakeCurrent(nullptr, nullptr); SDL_GL_DestroyContext(gl); SDL_DestroyWindow(win); plat::trimMemory(); SDL_Delay(1500);
        printf("memory while drawing %.0f MB, given back to %.0f MB\n", open, double(plat::residentMemory()) / mb);
        fflush(nullptr); _Exit(0);
    }
    FILE* seen = alpha && !still ? popen(grey.c_str(), "w") : nullptr;
    FILE* pipe = popen(enc.c_str(), "w"); FILE* track = still ? nullptr : fopen((out + ".mouse").c_str(), "w");
    std::vector<uint8_t> px(size_t(w) * h * 4);
    const double zero = filmClock + pre; const int first = -int(std::lround(pre * 60)), last = int(std::lround(end * 60));
    bool held = false;
    for (int f = first; f < last; f++) {
        filmClock = zero + f / 60.0;
        Clock::dt = 1 / 60.f; Clock::t = Clock::frame = now(); Clock::moving = false; Clock::reduce = false; Clock::speed = S.motionSpeed / 100;
        for (auto& c : cues) if (!c.done && c.t * 60 <= f + 0.01) { c.done = true; if (c.cmd == "down") held = true; if (c.cmd == "up") held = false; run(c.cmd, c.rest); }
        if (moving) {
            const float u = md > 0 ? clampf(float((Clock::t - m0) / md), 0, 1) : 1, e = u * u * u * (u * (u * 6 - 15) + 10), bow = 0.06f * std::sin(float(M_PI) * e);
            mx = mixf(fx, tx, e) + (held ? 0 : (ty - fy) * bow); my = mixf(fy, ty, e) - (held ? 0 : (tx - fx) * bow);
            if (scene) scene->move(mx, my); else panel->move(mx, my);
            if (u >= 1) moving = false;
        }
        drain(); lyricTick(app.lyrics); app.art.tick(); app.tick();
        gfx.begin(w, h, scale);
        if (scene) scene->draw(w / scale, h / scale); else panel->draw(w / scale, h / scale);
        gfx.end(); Clock::frame = 0;
        if (f >= 0 && (!still || f == last - 1)) { readPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data()); fwrite(px.data(), 1, px.size(), pipe); if (seen) fwrite(px.data(), 1, px.size(), seen); if (track) fprintf(track, "%.2f %.2f %d %d\n", mx, my, held, scene ? scene->wantsHand : panel->wantsHand); }
        SDL_GL_SwapWindow(win);
    }
    if (track) fclose(track);
    if (seen) pclose(seen);
    const int bad = pclose(pipe);
    scene.reset(); panel.reset();
    net::stop();
    fflush(nullptr); _Exit(bad != 0);
}
