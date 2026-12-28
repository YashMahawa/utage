#include "app.hpp"
App app;
#include "json.hpp"

constexpr double kGap = 6;

static fs::path timingFile() { return configDir() / "timing.json"; }
// {song: {source: {by, fitted}}}. Up to 0.1.2 it was {song: by}, whichever source was shown.
App::App() {
    lyrics.changed = [this] { sourceShown(); };
    lyrics.held = [this](const LyricSource& s) {
        if (songKey.empty()) return false;
        const Json one = Json::parse(readFile(timingFile()))[songKey];
        const double by = s.id == timingSource ? S.offset : one[s.id]["by"].num(one.num(0));
        return std::fabs(by) >= 0.05 && (!one.has(s.id) || one[s.id]["fitted"].truth() == s.fitted);
    };
}
void App::loadTiming() {
    songKey = hex(hash64(lyr::normalise(player.title) + "\n" + lyr::normalise(player.artist)));
    timingSource.clear(); S.offset = 0;
}
void App::sourceShown() {
    if (songKey.empty() || lyrics.onScreen == timingSource) return;
    saveTiming();
    timingSource = lyrics.onScreen; S.offset = 0;
    if (timingSource.empty()) return;
    const Json one = Json::parse(readFile(timingFile()))[songKey];
    S.offset = float(one[timingSource]["by"].num(one.num(0)));
    saveTiming();
}
void App::saveTiming() {
    const LyricSource* s = nullptr;
    for (auto& x : lyrics.sources) if (x.id == timingSource) s = &x;
    if (songKey.empty() || timingSource.empty() || !s) return;
    Json j = Json::parse(readFile(timingFile()));
    Json one = j[songKey];
    if (one.type != Json::Object) one = Json();
    const double by = std::round(S.offset * 10) / 10;
    if (j[songKey].num(0) == 0 && std::fabs(one[timingSource]["by"].num(0) - by) < 0.01) return;
    if (std::fabs(by) < 0.05) one.fields.erase(timingSource);
    else { Json o; o.set("by", by); if (s->fitted) o.set("fitted", true); one.set(timingSource, o); }
    if (one.fields.empty()) j.fields.erase(songKey); else j.set(songKey, one);
    writeFile(timingFile(), j.dump() + "\n");
}

void App::playersChanged() {
    const auto& list = media::players();
    const Player* pick = nullptr;
    for (auto& p : list) if (!S.player.empty() && p.id == S.player) pick = &p;
    if (!pick) { // whoever started playing last; otherwise stay where we are
        for (auto& p : list) if (p.playing && !p.title.empty() && (!pick || p.started > pick->started)) pick = &p;
        if (!pick) for (auto& p : list) if (p.id == player.id) pick = &p;
        if (!pick) for (auto& p : list) if (!p.title.empty() && (!pick || p.started > pick->started)) pick = &p;
    }
    // Between songs many players blank their details or vanish for a second or
    // two. Keep the last song up until something new arrives or the wait ends.
    const bool blank = !pick || (pick->title.empty() && pick->artist.empty()) || (pick->id != player.id && !pick->playing && S.player.empty());
    const bool gone = std::none_of(list.begin(), list.end(), [&](const Player& p) { return p.id == player.id && !(p.title.empty() && p.artist.empty()); });
    if (!idle() && blank && gone) {
        if (gapAt < 0) { gapPos = position(); gapAt = now(); }
        if (now() - gapAt < kGap) return;
    }
    gapAt = -1;
    const Player old = player;
    const double before = old.id.empty() ? 0 : position();
    player = pick ? *pick : Player{};
    const std::string key = player.id + "\n" + player.title + "\n" + player.artist + "\n" + player.track;
    const bool fresh = key != trackKey;
    if (fresh) { saveTiming(); loadTiming(); trackKey = key; trackRevision++; slew = 0; seekTarget = -1; }
    else if (player.playing && old.playing) {
        // Absorb small corrections instead of letting the highlight jump.
        slew = 0;
        const double jump = before - position();
        if (std::fabs(jump) < 0.35) { slew = jump; slewAt = now(); }
    }
    TrackInfo t{player.title, player.artist, player.album, player.url, player.length};
    lyrics.track(t);
    sourceShown();
    art.track(t, player.art);
}

void App::tick() { if (gapAt >= 0 && now() - gapAt >= kGap) playersChanged(); }

double App::position() const {
    if (player.id.empty()) return 0;
    if (gapAt >= 0) return gapPos;
    const double t = Clock::frame > 0 ? Clock::frame : now(); // one instant for a whole frame
    double p = player.position + (player.playing ? t - player.stamp : 0);
    if (seekTarget >= 0 && t - seekAt < 3) { // trust the seek until the player catches up
        const double want = seekTarget + (player.playing ? t - seekAt : 0);
        if (std::fabs(p - want) > 0.45) return want;
    }
    if (slew != 0) p += slew * std::max(0.0, 1 - (t - slewAt) / 0.8);
    return std::max(0.0, player.length > 0 ? std::min(p, player.length) : p);
}
void App::seek(double s) {
    if (player.id.empty() || !player.canSeek) return;
    s = std::max(0.0, player.length > 0 ? std::min(s, player.length - 0.2) : s);
    seekTarget = s; seekAt = now(); slew = 0;
    media::seek(player.id, player.track, s);
}
void App::toggle() {
    if (player.id.empty()) return;
    // Answer the click at once; the player's own signal confirms it.
    const double p = position();
    player.position = p; player.stamp = now(); player.playing = !player.playing;
    media::playPause(player.id);
}
void App::pick(const std::string& id) { S.player = id; touchSettings(); playersChanged(); }
