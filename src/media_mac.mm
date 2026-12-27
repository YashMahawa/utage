// macOS: follows whatever Control Center shows as playing, through nowplaying_mac.m.
#include "media.hpp"
#include "json.hpp"
#include "sysvolume.hpp"
#include "util.hpp"
#include <atomic>
#include <fcntl.h>
#include <mutex>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
extern char** environ;

namespace media {
namespace {
std::vector<Player> shown; // main thread
Player live;               // m
double volume = -1;        // m
std::mutex m;
std::thread thread;
std::atomic<int> toChild{-1};
std::atomic<bool> quit{false};

void publish() {
    std::vector<Player> list;
    { std::lock_guard l(m); if (!live.title.empty()) { list.push_back(live); list.back().volume = volume; } }
    runOnMain([list = std::move(list)]() mutable { shown = std::move(list); onChange(); });
}
double unixNow() { using namespace std::chrono; return duration<double>(system_clock::now().time_since_epoch()).count(); }

void take(const std::string& line) {
    const Json j = Json::parse(line);
    {
        std::lock_guard l(m);
        Player p;
        p.id = j["id"].str("now"); p.name = j["name"].str("Player"); p.title = j["title"].str(); p.artist = j["artist"].str(); p.album = j["album"].str();
        p.length = j["length"].num(0); p.track = j["track"].str();
        if (const std::string a = j["art"].str(); !a.empty()) { p.art = "file://"; for (char c : a) if (c == '%') p.art += "%25"; else p.art += c; }
        p.playing = j["playing"].num(0) > 0;
        const double rate = j.has("rate") && j["rate"].num(1) > 0 ? j["rate"].num(1) : 1, t = now();
        double pos = j["elapsed"].num(0);
        if (p.playing && j.has("at")) pos += std::clamp(unixNow() - j["at"].num(0), 0.0, 86400.0) * rate; // it says where the song was, and when
        if (p.length > 0) pos = std::min(pos, p.length);
        const bool same = p.id == live.id && p.title == live.title && p.artist == live.artist;
        if (same && p.playing == live.playing) { // a steady clock looks better than a corrected one
            const double expected = live.position + (live.playing ? t - live.stamp : 0);
            if (std::fabs(pos - expected) < 0.08 || !j.has("elapsed")) pos = expected;
        }
        if (same && p.art.empty()) p.art = live.art;
        p.position = pos; p.stamp = t;
        p.started = p.playing && !(same && live.playing) ? t : live.started;
        p.canSeek = p.length > 0; p.canNext = p.canPrev = true;
        if (j.has("shuffle")) p.shuffle = j["shuffle"].num(1) > 1;
        if (j.has("repeat")) { const int r = int(j["repeat"].num(1)); p.repeat = r == 2 ? 2 : r == 3 ? 1 : 0; }
        live = p;
    }
    publish();
}
void loop() {
    const fs::path covers = cacheDir() / "playing";
    std::error_code ec;
    fs::remove_all(covers, ec); fs::create_directories(covers, ec);
    fs::path lib = assetPath("").parent_path() / "../Frameworks/libutage-nowplaying.dylib";
    if (!fs::exists(lib, ec)) lib = fs::path(UTAGE_BUILD_DIR) / "libutage-nowplaying.dylib";
    lib = fs::weakly_canonical(lib, ec);
    const std::string script = assetPath("nowplaying.pl").string(), l = lib.string(), env = "UTAGE_COVERS=" + covers.string();
    while (!quit) {
        int in[2], out[2];
        if (pipe(in)) return;
        if (pipe(out)) { close(in[0]); close(in[1]); return; }
        for (int f : {in[0], in[1], out[0], out[1]}) fcntl(f, F_SETFD, FD_CLOEXEC);
        fcntl(in[1], F_SETNOSIGPIPE, 1);
        posix_spawn_file_actions_t a;
        posix_spawn_file_actions_init(&a);
        posix_spawn_file_actions_adddup2(&a, in[0], 0); posix_spawn_file_actions_adddup2(&a, out[1], 1);
        std::vector<char*> e;
        for (char** p = environ; *p; p++) e.push_back(*p);
        e.push_back(const_cast<char*>(env.c_str())); e.push_back(nullptr);
        const char* argv[] = {"/usr/bin/perl", script.c_str(), l.c_str(), nullptr};
        pid_t pid = 0;
        const int bad = posix_spawn(&pid, argv[0], &a, nullptr, const_cast<char**>(argv), e.data());
        posix_spawn_file_actions_destroy(&a);
        close(in[0]); close(out[1]);
        const double began = now();
        if (!bad) {
            toChild = in[1];
            std::string buf; char b[4096]; ssize_t n;
            while ((n = read(out[0], b, sizeof b)) > 0) {
                buf.append(b, size_t(n));
                for (size_t p; (p = buf.find('\n')) != buf.npos;) { take(buf.substr(0, p)); buf.erase(0, p + 1); }
            }
        }
        { std::lock_guard g(m); toChild = -1; close(in[1]); }
        close(out[0]);
        if (!bad) { int st; waitpid(pid, &st, 0); }
        if (quit) return;
        { std::lock_guard g(m); live = {}; }
        publish();
        for (double until = now() + (now() - began > 10 ? 1 : 15); now() < until && !quit;) usleep(100000); // never in a tight loop
    }
}
void tell(const std::string& s) {
    std::lock_guard l(m);
    const std::string line = s + "\n";
    if (toChild >= 0) { [[maybe_unused]] auto n = write(toChild, line.data(), line.size()); }
}
}
void start() {
    if (thread.joinable()) return;
    quit = false;
    sysvolume::watch([](double v) { { std::lock_guard l(m); volume = v; } publish(); });
    thread = std::thread(loop);
}
void stop() {
    if (!thread.joinable()) return;
    quit = true;
    // Closing our end tells the reader to finish, which in turn ends the thread.
    { std::lock_guard l(m); if (toChild >= 0) { const int null = open("/dev/null", O_WRONLY); dup2(null, toChild); close(null); } }
    thread.join();
    sysvolume::stop();
}
const std::vector<Player>& players() { return shown; }
void playPause(const std::string&) { tell("toggle"); }
void next(const std::string&) { tell("next"); }
void previous(const std::string&) { tell("previous"); }
void seek(const std::string&, const std::string&, double s) {
    { std::lock_guard l(m); live.position = s; live.stamp = now(); }
    char b[64]; snprintf(b, sizeof b, "seek %.3f", s);
    tell(b); publish();
}
void setVolume(const std::string&, double v) { { std::lock_guard l(m); volume = v; } sysvolume::set(v); }
void setShuffle(const std::string&, bool on) { tell(on ? "shuffle 3" : "shuffle 1"); }
void setRepeat(const std::string&, int mode) { tell(mode == 2 ? "repeat 2" : mode == 1 ? "repeat 3" : "repeat 1"); }
}
