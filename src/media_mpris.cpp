// Linux media sessions over MPRIS. A single thread owns the bus connection;
// it sleeps in poll() and only wakes for signals, commands and, while music is
// playing, a position check every two seconds.
#include "media.hpp"
#include "sysvolume.hpp"
#include <set>
#include "util.hpp"
#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <poll.h>
#include <sys/eventfd.h>
#include <systemd/sd-bus.h>
#include <thread>
#include <unistd.h>

namespace media {
namespace {
constexpr const char* kPrefix = "org.mpris.MediaPlayer2.";
constexpr const char* kPath = "/org/mpris/MediaPlayer2";
constexpr const char* kIface = "org.mpris.MediaPlayer2.Player";
constexpr const char* kProps = "org.freedesktop.DBus.Properties";

std::vector<Player> shown;           // main thread
std::map<std::string, Player> live;  // bus thread
std::map<std::string, std::string> owners; // unique name -> well-known name
std::mutex m;
std::deque<std::function<void(sd_bus*)>> commands;
int wake = -1;
std::thread thread;
std::atomic<bool> quit{false};
bool dirty = false;
std::set<std::string> deaf;          // players that ignore volume changes: use the computer's
double systemVolume = -1;
void run(std::function<void(sd_bus*)> c);

void useSystemVolume(const std::string& id) {
    if (!deaf.insert(id).second) return;
    sysvolume::watch([](double v) { run([v](sd_bus*) { systemVolume = v; dirty = true; }); });
    dirty = true;
}

int ignore(sd_bus_message*, void*, sd_bus_error*) { return 0; }

void publish() {
    std::vector<Player> list;
    for (auto& [_, p] : live) if (!p.title.empty() || p.playing) { list.push_back(p); if (deaf.count(p.id)) list.back().volume = systemVolume; }
    runOnMain([list = std::move(list)]() mutable { shown = std::move(list); onChange(); });
}

std::string readString(sd_bus_message* r) { // string-like variant
    const char *type, *s = "";
    char t;
    if (sd_bus_message_peek_type(r, &t, &type) <= 0 || t != 'v') return {};
    if (strchr("sog", type[0]) && !type[1]) { sd_bus_message_read(r, "v", type, &s); return s ? s : ""; }
    sd_bus_message_skip(r, "v");
    return {};
}
double readNumber(sd_bus_message* r, double d = 0) {
    const char* c;
    char t;
    if (sd_bus_message_peek_type(r, &t, &c) <= 0 || t != 'v') return d;
    std::string sig = c;
    sd_bus_message_enter_container(r, 'v', sig.c_str());
    union { int64_t x; uint64_t t; double d; int32_t i; uint32_t u; int b; } v{};
    if (sig == "x" || sig == "t") { sd_bus_message_read_basic(r, sig[0], &v.x); d = double(v.x); }
    else if (sig == "d") { sd_bus_message_read_basic(r, 'd', &v.d); d = v.d; }
    else if (sig == "i" || sig == "u") { sd_bus_message_read_basic(r, sig[0], &v.i); d = v.i; }
    else if (sig == "b") { sd_bus_message_read_basic(r, 'b', &v.b); d = v.b; }
    else sd_bus_message_skip(r, sig.c_str());
    sd_bus_message_exit_container(r);
    return d;
}

void metadata(sd_bus_message* r, Player& p) {
    if (sd_bus_message_enter_container(r, 'v', "a{sv}") <= 0) { sd_bus_message_skip(r, "v"); return; }
    Player q;
    sd_bus_message_enter_container(r, 'a', "{sv}");
    while (sd_bus_message_enter_container(r, 'e', "sv") > 0) {
        const char* k = "";
        sd_bus_message_read(r, "s", &k);
        std::string key = k;
        if (key == "xesam:title") q.title = readString(r);
        else if (key == "xesam:album") q.album = readString(r);
        else if (key == "xesam:url") q.url = readString(r);
        else if (key == "mpris:artUrl") q.art = readString(r);
        else if (key == "mpris:trackid") q.track = readString(r);
        else if (key == "mpris:length") q.length = readNumber(r) / 1e6;
        else if (key == "xesam:artist") {
            if (sd_bus_message_enter_container(r, 'v', "as") > 0) {
                sd_bus_message_enter_container(r, 'a', "s");
                const char* a;
                while (sd_bus_message_read(r, "s", &a) > 0) { if (!*a) continue; if (!q.artist.empty()) q.artist += ", "; q.artist += a; }
                sd_bus_message_exit_container(r);
                sd_bus_message_exit_container(r);
            } else q.artist = readString(r);
        } else sd_bus_message_skip(r, "v");
        sd_bus_message_exit_container(r);
    }
    sd_bus_message_exit_container(r);
    sd_bus_message_exit_container(r);
    const bool changed = q.title != p.title || q.artist != p.artist || q.track != p.track;
    p.title = q.title; p.artist = q.artist; p.album = q.album; p.url = q.url; p.art = q.art; p.track = q.track; p.length = q.length;
    if (changed) { p.position = 0; p.stamp = now(); }
}

void askPosition(sd_bus* bus, const std::string& id);

// Reads an a{sv} of player properties.
void properties(sd_bus* bus, sd_bus_message* r, Player& p) {
    const std::string track = p.track + p.title;
    bool check = false;
    if (sd_bus_message_enter_container(r, 'a', "{sv}") < 0) return;
    while (sd_bus_message_enter_container(r, 'e', "sv") > 0) {
        const char* k = "";
        sd_bus_message_read(r, "s", &k);
        std::string key = k;
        if (key == "Metadata") metadata(r, p);
        else if (key == "PlaybackStatus") {
            const bool on = readString(r) == "Playing";
            const double t = now();
            if (p.playing != on) {
                p.position += p.playing ? t - p.stamp : 0;
                p.stamp = t;
                if (on) p.started = t;
                check = true;
            }
            p.playing = on;
        }
        else if (key == "Position") { p.position = readNumber(r) / 1e6; p.stamp = now(); }
        else if (key == "Volume") p.volume = readNumber(r, -1);
        else if (key == "Shuffle") p.shuffle = int(readNumber(r));
        else if (key == "LoopStatus") { auto s = readString(r); p.repeat = s == "Track" ? 2 : s == "Playlist" ? 1 : 0; }
        else if (key == "CanSeek") p.canSeek = readNumber(r) != 0;
        else if (key == "CanGoNext") p.canNext = readNumber(r) != 0;
        else if (key == "CanGoPrevious") p.canPrev = readNumber(r) != 0;
        else if (key == "CanControl") p.canControl = readNumber(r) != 0;
        else sd_bus_message_skip(r, "v");
        sd_bus_message_exit_container(r);
    }
    sd_bus_message_exit_container(r);
    if (check || track != p.track + p.title) askPosition(bus, p.id);
    dirty = true;
}

struct Ctx { std::string id; double asked; };
void askPosition(sd_bus* bus, const std::string& id) {
    auto* c = new Ctx{id, now()};
    int r = sd_bus_call_method_async(bus, nullptr, id.c_str(), kPath, kProps, "Get", [](sd_bus_message* msg, void* u, sd_bus_error*) {
        std::unique_ptr<Ctx> c(static_cast<Ctx*>(u));
        auto it = live.find(c->id);
        if (it == live.end() || sd_bus_message_is_method_error(msg, nullptr)) return 0;
        const double t = now(), pos = readNumber(msg, -1e6) / 1e6;
        if (pos < 0) return 0;
        Player& p = it->second;
        // The answer was true roughly half way through the round trip.
        const double at = (c->asked + t) / 2, expected = p.position + (p.playing ? at - p.stamp : 0);
        // Ignore jitter: a steady clock looks better than a corrected one.
        if (std::fabs(pos - expected) > 0.08) { p.position = pos; p.stamp = at; dirty = true; }
        return 0;
    }, c, "ss", kIface, "Position");
    if (r < 0) delete c;
}

void add(sd_bus* bus, const std::string& name, const std::string& owner) {
    if (name.rfind(kPrefix, 0) || name == std::string(kPrefix) + "playerctld") return;
    owners[owner] = name;
    Player& p = live[name];
    p.id = name;
    // Browsers report a volume but never act on it.
    for (const char* b : {"chromium", "chrome", "firefox", "brave", "edge", "vivaldi", "opera"}) if (lower(name).find(b) != name.npos) useSystemVolume(name);
    p.stamp = now();
    auto* id = new std::string(name);
    int r = sd_bus_call_method_async(bus, nullptr, name.c_str(), kPath, kProps, "GetAll", [](sd_bus_message* msg, void* u, sd_bus_error*) {
        std::unique_ptr<std::string> id(static_cast<std::string*>(u));
        auto it = live.find(*id);
        if (it != live.end() && !sd_bus_message_is_method_error(msg, nullptr)) properties(sd_bus_message_get_bus(msg), msg, it->second);
        return 0;
    }, id, "s", kIface);
    if (r < 0) delete id;
    id = new std::string(name);
    r = sd_bus_call_method_async(bus, nullptr, name.c_str(), kPath, kProps, "Get", [](sd_bus_message* msg, void* u, sd_bus_error*) {
        std::unique_ptr<std::string> id(static_cast<std::string*>(u));
        auto it = live.find(*id);
        if (it == live.end()) return 0;
        std::string n = sd_bus_message_is_method_error(msg, nullptr) ? "" : readString(msg);
        if (n.empty()) { n = id->substr(strlen(kPrefix)); n = n.substr(0, n.find('.')); if (!n.empty()) n[0] = char(toupper(n[0])); }
        it->second.name = n;
        dirty = true;
        return 0;
    }, id, "ss", "org.mpris.MediaPlayer2", "Identity");
    if (r < 0) delete id;
}
void removePlayer(const std::string& name) {
    for (auto it = owners.begin(); it != owners.end();) it = it->second == name ? owners.erase(it) : std::next(it);
    if (live.erase(name)) dirty = true;
    deaf.erase(name);
}
Player* sender(sd_bus_message* msg) {
    const char* s = sd_bus_message_get_sender(msg);
    if (!s) return nullptr;
    auto o = owners.find(s);
    if (o == owners.end()) return nullptr;
    auto p = live.find(o->second);
    return p == live.end() ? nullptr : &p->second;
}

void loop() {
    sd_bus* bus = nullptr;
    if (sd_bus_open_user(&bus) < 0) return;
    sd_bus_match_signal_async(bus, nullptr, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameOwnerChanged",
        [](sd_bus_message* msg, void*, sd_bus_error*) {
            const char *n, *o, *w;
            if (sd_bus_message_read(msg, "sss", &n, &o, &w) < 0 || strncmp(n, kPrefix, strlen(kPrefix))) return 0;
            if (*o) removePlayer(n);
            if (*w) add(sd_bus_message_get_bus(msg), n, w);
            return 0;
        }, ignore, nullptr);
    sd_bus_match_signal_async(bus, nullptr, nullptr, kPath, kProps, "PropertiesChanged", [](sd_bus_message* msg, void*, sd_bus_error*) {
        const char* i;
        Player* p = sender(msg);
        if (p && sd_bus_message_read(msg, "s", &i) > 0 && !strcmp(i, kIface)) properties(sd_bus_message_get_bus(msg), msg, *p);
        return 0;
    }, ignore, nullptr);
    sd_bus_match_signal_async(bus, nullptr, nullptr, kPath, kIface, "Seeked", [](sd_bus_message* msg, void*, sd_bus_error*) {
        int64_t us;
        Player* p = sender(msg);
        if (p && sd_bus_message_read(msg, "x", &us) > 0) { p->position = us / 1e6; p->stamp = now(); dirty = true; }
        return 0;
    }, ignore, nullptr);
    sd_bus_message* names = nullptr;
    if (sd_bus_call_method(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "ListNames", nullptr, &names, "") >= 0) {
        sd_bus_message_enter_container(names, 'a', "s");
        const char* n;
        while (sd_bus_message_read(names, "s", &n) > 0) {
            if (strncmp(n, kPrefix, strlen(kPrefix))) continue;
            sd_bus_creds* c = nullptr;
            const char* u = nullptr;
            if (sd_bus_get_name_creds(bus, n, SD_BUS_CREDS_UNIQUE_NAME, &c) >= 0) sd_bus_creds_get_unique_name(c, &u);
            if (u) add(bus, n, u);
            sd_bus_creds_unref(c);
        }
    }
    sd_bus_message_unref(names);
    double polled = now();
    while (!quit) {
        int r;
        while ((r = sd_bus_process(bus, nullptr)) > 0) {}
        if (r < 0) break;
        std::deque<std::function<void(sd_bus*)>> todo;
        { std::lock_guard l(m); todo.swap(commands); }
        for (auto& c : todo) c(bus);
        bool playing = false;
        for (auto& [_, p] : live) playing |= p.playing;
        if (playing && now() - polled > 2) {
            polled = now();
            for (auto& [id, p] : live) if (p.playing) askPosition(bus, id);
        }
        if (dirty) { dirty = false; publish(); }
        if (!todo.empty()) continue;
        pollfd f[2] = {{sd_bus_get_fd(bus), short(sd_bus_get_events(bus)), 0}, {wake, POLLIN, 0}};
        uint64_t until;
        int wait = playing ? 2000 : -1;
        if (sd_bus_get_timeout(bus, &until) >= 0 && until != UINT64_MAX) {
            timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
            const uint64_t t = uint64_t(ts.tv_sec) * 1000000 + ts.tv_nsec / 1000;
            const int ms = until > t ? int((until - t) / 1000) + 1 : 0;
            wait = wait < 0 ? ms : std::min(wait, ms);
        }
        poll(f, 2, wait);
        if (f[1].revents) { uint64_t v; [[maybe_unused]] auto n = read(wake, &v, 8); }
    }
    sd_bus_flush_close_unref(bus);
}
void run(std::function<void(sd_bus*)> c) {
    { std::lock_guard l(m); commands.push_back(std::move(c)); }
    uint64_t one = 1;
    [[maybe_unused]] auto n = write(wake, &one, 8);
}
void call(const std::string& id, const char* method) {
    run([id, method](sd_bus* b) { sd_bus_call_method_async(b, nullptr, id.c_str(), kPath, kIface, method, ignore, nullptr, ""); });
}
}

void start() {
    if (thread.joinable()) return;
    wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    thread = std::thread(loop);
}
void stop() {
    if (!thread.joinable()) return;
    quit = true;
    run([](sd_bus*) {});
    thread.join();
    sysvolume::stop();
}
const std::vector<Player>& players() { return shown; }
void playPause(const std::string& id) { call(id, "PlayPause"); }
void next(const std::string& id) { call(id, "Next"); }
void previous(const std::string& id) { call(id, "Previous"); }
void seek(const std::string& id, const std::string& track, double s) {
    run([=](sd_bus* b) {
        auto it = live.find(id);
        if (it == live.end()) return;
        Player& p = it->second;
        const double t = now();
        if (track.size() > 1 && track[0] == '/')
            sd_bus_call_method_async(b, nullptr, id.c_str(), kPath, kIface, "SetPosition", ignore, nullptr, "ox", track.c_str(), int64_t(s * 1e6));
        else {
            const double cur = p.position + (p.playing ? t - p.stamp : 0);
            sd_bus_call_method_async(b, nullptr, id.c_str(), kPath, kIface, "Seek", ignore, nullptr, "x", int64_t((s - cur) * 1e6));
        }
        p.position = s; p.stamp = t;
        dirty = true;
    });
}
void setVolume(const std::string& id, double v) {
    run([=](sd_bus* b) {
        if (deaf.count(id)) { systemVolume = v; dirty = true; sysvolume::set(v); return; }
        if (auto it = live.find(id); it != live.end()) { it->second.volume = v; dirty = true; }
        auto* c = new std::string(id);
        // A refusal means this player has no volume of its own.
        if (sd_bus_call_method_async(b, nullptr, id.c_str(), kPath, kProps, "Set", [](sd_bus_message* msg, void* u, sd_bus_error*) {
            std::unique_ptr<std::string> id(static_cast<std::string*>(u));
            if (sd_bus_message_is_method_error(msg, nullptr)) useSystemVolume(*id);
            return 0;
        }, c, "ssv", kIface, "Volume", "d", v) < 0) delete c;
    });
}
void setShuffle(const std::string& id, bool on) {
    run([=](sd_bus* b) { sd_bus_call_method_async(b, nullptr, id.c_str(), kPath, kProps, "Set", ignore, nullptr, "ssv", kIface, "Shuffle", "b", int(on)); });
}
void setRepeat(const std::string& id, int mode) {
    run([=](sd_bus* b) { sd_bus_call_method_async(b, nullptr, id.c_str(), kPath, kProps, "Set", ignore, nullptr, "ssv", kIface, "LoopStatus", "s", mode == 2 ? "Track" : mode == 1 ? "Playlist" : "None"); });
}
}
