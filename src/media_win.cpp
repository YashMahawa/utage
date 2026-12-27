// Windows: follows the system's media controls, which Spotify, browsers and most players feed.
#include "win.hpp"
#include "media.hpp"
#include "sysvolume.hpp"
#include "util.hpp"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::Storage::Streams;
using Session = GlobalSystemMediaTransportControlsSession;
using Manager = GlobalSystemMediaTransportControlsSessionManager;

namespace media {
namespace {
std::vector<Player> shown;                  // main thread
std::mutex m;
std::condition_variable wake;
std::deque<std::function<void()>> commands; // m
bool stale = true;                          // m
double volume = -1;                         // m
std::atomic<bool> quit{false};
std::thread thread;

struct Known { Session session{nullptr}; Player p; winrt::event_token a, b, c; std::string cover; double coverAt = 0; int coverTries = 0; };
std::map<std::string, Known> live;          // media thread

void poke() { { std::lock_guard l(m); stale = true; } wake.notify_one(); }
void run(std::function<void()> f) { { std::lock_guard l(m); commands.push_back(std::move(f)); } wake.notify_one(); }

std::string friendly(std::string id) { // "Spotify.exe", "SpotifyAB.SpotifyMusic_x!Spotify", "MSEdge"
    if (auto p = id.rfind('!'); p != id.npos && p + 1 < id.size() && lower(id.substr(p + 1)) != "app") id = id.substr(p + 1);
    else if (p != id.npos) { id = id.substr(0, id.find('_')); if (auto d = id.rfind('.'); d != id.npos) id = id.substr(d + 1); }
    if (auto p = id.find_last_of("\\/"); p != id.npos) id = id.substr(p + 1);
    if (id.size() > 4 && lower(id.substr(id.size() - 4)) == ".exe") id.resize(id.size() - 4);
    const std::string l = lower(id);
    static const std::pair<const char*, const char*> names[] = {{"msedge", "Microsoft Edge"}, {"chrome", "Google Chrome"}, {"firefox", "Firefox"}, {"308046b0af4a39cb", "Firefox"}, {"brave", "Brave"}, {"zunemusic", "Media Player"}, {"applemusic", "Apple Music"}, {"spotify", "Spotify"}};
    for (auto& [k, v] : names) if (l.find(k) != l.npos) return v;
    if (!id.empty()) id[0] = char(toupper(static_cast<unsigned char>(id[0])));
    return id;
}
// Covers come as a stream, often a moment after the title.
std::string cover(const IRandomAccessStreamReference& ref, const std::string& id) {
    if (!ref) return {};
    auto s = ref.OpenReadAsync().get();
    const uint32_t n = uint32_t(std::min<uint64_t>(s.Size(), 24u << 20));
    if (n < 64) return {};
    DataReader r(s);
    r.LoadAsync(n).get();
    std::string b(r.UnconsumedBufferLength(), 0);
    r.ReadBytes({reinterpret_cast<uint8_t*>(b.data()), uint32_t(b.size())});
    std::error_code ec;
    const std::string mine = hex(hash64(id)).substr(8), name = mine + "-" + hex(hash64(b));
    const fs::path dir = cacheDir() / "playing", f = dir / name;
    if (!fs::exists(f, ec)) {
        for (auto& e : fs::directory_iterator(dir, ec)) if (e.path().filename().string().rfind(mine, 0) == 0) { std::error_code x; fs::remove(e.path(), x); }
        if (!writeFile(f, b)) return {};
    }
    std::string url = "file:///";
    for (char c : f.generic_string()) if (c == '%') url += "%25"; else url += c;
    return url;
}
void read(Known& k) {
    Player p = k.p;
    const auto info = k.session.GetPlaybackInfo();
    const auto c = info.Controls();
    const auto line = k.session.GetTimelineProperties();
    const auto props = k.session.TryGetMediaPropertiesAsync().get();
    if (!props) return;
    const double t = now();
    p.title = winrt::to_string(props.Title()); p.artist = winrt::to_string(props.Artist()); p.album = winrt::to_string(props.AlbumTitle());
    if (p.artist.empty()) p.artist = winrt::to_string(props.AlbumArtist());
    // Apple Music joins the album to the artist with a long dash.
    if (k.p.name == "Apple Music") if (auto d = p.artist.find(" \xE2\x80\x94 "); d != p.artist.npos) { if (p.album.empty()) p.album = p.artist.substr(d + 5); p.artist.resize(d); }
    const bool same = p.title == k.p.title && p.artist == k.p.artist;
    if (!same) { k.coverTries = 0; k.coverAt = 0; p.art.clear(); }
    if (k.coverTries < 4 && t >= k.coverAt) { // twice at first, since the first answer can still be the last song's
        k.coverTries++; k.coverAt = t + 0.7 * k.coverTries;
        try { if (std::string a = cover(props.Thumbnail(), p.id); !a.empty()) p.art = a; } catch (...) {}
    }
    p.playing = info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
    const auto sec = [](winrt::Windows::Foundation::TimeSpan s) { return std::chrono::duration<double>(s).count(); };
    p.length = std::max(0.0, sec(line.EndTime() - line.StartTime()));
    double pos = sec(line.Position() - line.StartTime());
    double rate = 1;
    if (auto r = info.PlaybackRate(); r && r.Value() > 0) rate = r.Value();
    const double age = std::chrono::duration<double>(winrt::clock::now() - line.LastUpdatedTime()).count();
    if (p.playing && age > 0 && age < 86400) pos += age * rate; // it says where the song was, and when
    if (p.length > 0) pos = std::clamp(pos, 0.0, p.length);
    if (same && p.playing == k.p.playing) { // a steady clock looks better than a corrected one
        const double expected = k.p.position + (p.playing ? t - k.p.stamp : 0);
        if (std::fabs(pos - expected) < 0.08) pos = expected;
    }
    p.position = pos; p.stamp = t;
    if (p.playing && !(same && k.p.playing)) p.started = t;
    p.canSeek = c.IsPlaybackPositionEnabled() && p.length > 0; p.canNext = c.IsNextEnabled(); p.canPrev = c.IsPreviousEnabled();
    p.shuffle = -1; p.repeat = -1;
    if (auto s = info.IsShuffleActive(); s && c.IsShuffleEnabled()) p.shuffle = s.Value();
    if (auto r = info.AutoRepeatMode(); r && c.IsRepeatEnabled()) p.repeat = r.Value() == winrt::Windows::Media::MediaPlaybackAutoRepeatMode::Track ? 2 : r.Value() == winrt::Windows::Media::MediaPlaybackAutoRepeatMode::List ? 1 : 0;
    k.p = p;
}
void publish() {
    std::vector<Player> list;
    double v; { std::lock_guard l(m); v = volume; }
    for (auto& [_, k] : live) if (!k.p.title.empty()) { list.push_back(k.p); list.back().volume = v; }
    runOnMain([list = std::move(list)]() mutable { shown = std::move(list); onChange(); });
}
void drop(Known& k) { try { k.session.MediaPropertiesChanged(k.a); k.session.PlaybackInfoChanged(k.b); k.session.TimelinePropertiesChanged(k.c); } catch (...) {} }
void refresh(const Manager& mgr) {
    std::map<std::string, Session> have;
    for (auto const& s : mgr.GetSessions()) have.emplace(winrt::to_string(s.SourceAppUserModelId()), s);
    for (auto it = live.begin(); it != live.end();) {
        auto h = have.find(it->first);
        if (h == have.end() || h->second != it->second.session) { drop(it->second); it = live.erase(it); } else ++it;
    }
    for (auto& [id, s] : have) {
        Known& k = live[id];
        if (!k.session) {
            k.session = s; k.p.id = id; k.p.name = friendly(id);
            k.a = s.MediaPropertiesChanged([](auto&&, auto&&) { poke(); });
            k.b = s.PlaybackInfoChanged([](auto&&, auto&&) { poke(); });
            k.c = s.TimelinePropertiesChanged([](auto&&, auto&&) { poke(); });
        }
        try { read(k); } catch (...) {} // it closed while being asked
    }
    publish();
}
void loop() {
    winrt::init_apartment();
    std::error_code ec;
    fs::remove_all(cacheDir() / "playing", ec); fs::create_directories(cacheDir() / "playing", ec);
    Manager mgr{nullptr};
    while (!quit && !mgr) {
        try { mgr = Manager::RequestAsync().get(); mgr.SessionsChanged([](auto&&, auto&&) { poke(); }); }
        catch (...) { std::unique_lock l(m); wake.wait_for(l, std::chrono::seconds(5), [] { return quit.load(); }); }
    }
    while (!quit) {
        std::deque<std::function<void()>> todo; bool look = false;
        {
            bool playing = false, waiting = false;
            for (auto& [_, k] : live) { playing |= k.p.playing; waiting |= k.coverTries < 4 && !k.p.title.empty(); }
            std::unique_lock l(m);
            const auto ready = [] { return stale || !commands.empty() || quit.load(); };
            if (waiting) look = !wake.wait_for(l, std::chrono::milliseconds(400), ready);
            else if (playing) look = !wake.wait_for(l, std::chrono::seconds(4), ready);
            else wake.wait(l, ready);
            look |= stale; stale = false; todo.swap(commands);
        }
        for (auto& c : todo) try { c(); } catch (...) {}
        if (quit) break;
        if (look) try { refresh(mgr); } catch (...) {}
        else publish();
    }
    for (auto& [_, k] : live) drop(k);
    live.clear();
    mgr = nullptr;
}
template <class F> void on(const std::string& id, F f) { run([id, f] { if (auto it = live.find(id); it != live.end()) f(it->second); }); }
}
void start() {
    if (thread.joinable()) return;
    quit = false;
    sysvolume::watch([](double v) { run([v] { std::lock_guard l(m); volume = v; }); });
    thread = std::thread(loop);
}
void stop() {
    if (!thread.joinable()) return;
    { std::lock_guard l(m); quit = true; }
    wake.notify_one();
    thread.join();
    sysvolume::stop();
}
const std::vector<Player>& players() { return shown; }
void playPause(const std::string& id) { on(id, [](Known& k) { k.session.TryTogglePlayPauseAsync(); }); }
void next(const std::string& id) { on(id, [](Known& k) { k.session.TrySkipNextAsync(); }); }
void previous(const std::string& id) { on(id, [](Known& k) { k.session.TrySkipPreviousAsync(); }); }
void seek(const std::string& id, const std::string&, double s) {
    on(id, [s](Known& k) { k.p.position = s; k.p.stamp = now(); k.session.TryChangePlaybackPositionAsync(int64_t(s * 1e7)); });
}
void setVolume(const std::string&, double v) { { std::lock_guard l(m); volume = v; } sysvolume::set(v); }
void setShuffle(const std::string& id, bool v) { on(id, [v](Known& k) { k.session.TryChangeShuffleActiveAsync(v); }); }
void setRepeat(const std::string& id, int mode) {
    using R = winrt::Windows::Media::MediaPlaybackAutoRepeatMode;
    on(id, [mode](Known& k) { k.session.TryChangeAutoRepeatModeAsync(mode == 2 ? R::Track : mode == 1 ? R::List : R::None); });
}
}
