#include "scene.hpp"
#include "icons.hpp"
#include "net.hpp"
#include "video.hpp"
#include <SDL3/SDL_keycode.h>
#include <ctime>

constexpr double kLead = 0.1; // letters light up a touch early, like the ear expects

static Style ui(float size, int weight = 460, bool tab = false) { return {size, weight, 30, 0, tab}; }

Scene::Scene(Gfx& g, Text& t, bool p) : preview(p), gfx(g), text(t), lyricView(g, t) {
    lyricView.seek = [](double s) { app.seek(s + S.offset - kLead); }; // undo what the lyric clock adds
    fluidT = double(uint64_t(now() * 1000) % 400000) / 1000;
    deckLight = Spring(0);
}
Scene::~Scene() { *alive = false; }

// Opening reads the file, so it happens away from the frame being drawn.
void Scene::openClip(const std::string& path) {
    clipPath = path;
    if (path.empty() || preview || !S.motionCover) return;
    clipAsked = path;
    const int side = int((W >= H * 1.12f ? kCover : 466) * std::max(0.5f, U) * S.coverSize / 100 * gfx.scale);
    net::work([this, path, side, ok = alive]() -> MainFn {
        std::shared_ptr<VideoClip> c = VideoClip::open(path, side);
        return [this, path, c, ok] { if (*ok && path == clipPath) { clip = c; if (!c) clipPath.clear(); } };
    });
}

// Shuffle never repeats itself twice in a row.
int Scene::chooseWay(int option) {
    if (option < 7) return option;
    static int last = -1;
    int n = int(uint64_t(now() * 1000) % 7);
    if (n == last) n = (n + 1) % 7;
    return last = n;
}
// Preview: leaves, waits a moment, and returns.
void Scene::showWay(int w, bool leaving) { way = chooseWay(w); wayAt = Clock::t; wayLeaves = leaving; }
float Scene::wayProgress() {
    if (wayAt < 0) return 1;
    const float t = float(Clock::t - wayAt), in = S.openMs / 1000, out = wayLeaves ? in * 0.58f : 0.22f, hold = 0.16f;
    if (t >= out + hold + in || Clock::reduce) { wayAt = -1; return 1; }
    Clock::moving = true;
    if (t < out) return 1 - ease(Ease::InOutSine, t / out);
    return t < out + hold ? 0 : ease(way ? Ease::Sweep : Ease::Expo, (t - out - hold) / in);
}

void Scene::open() {
    active = true;
    // Pressed again half-way: turn back along the same path instead of jumping to another.
    if (enter.at() <= 0.001f) way = chooseWay(int(S.opening));
    enter.go(1, S.openMs, way ? Ease::Sweep : Ease::Expo);
    lyricView.arrive();
    coverIn.set(0.86f); coverIn.go(1, 1100, Ease::Expo, 40);
    activity();
}
void Scene::reopen() { enter.set(0); open(); }
void Scene::close() { active = false; menu.clear(); if (enter.at() >= 0.999f && S.closing > 0.5f) way = int(S.closing) - 1; enter.go(0, S.openMs * (way ? 0.58f : 0.42f), Ease::InOutSine); }
bool Scene::closed() const { return !active && enter.at() <= 0.001f; }
void Scene::activity() { lastMove = Clock::t; chrome.go(1, 280); }
void Scene::loseGpu() { haveCover = haveThumb = false; seenArt = -1; coverAlpha.set(0); lyricView.invalidate(); clip.reset(); clipPath.clear(); clipAsked.clear(); clipLive = false; shownArt.reset(); coverDue = -1; coverLost = Clock::t; }
bool Scene::still() const { return !pl().playing && enter.at() >= 1 && Clock::t - lastMove > 1.5; }

Hot& Scene::hot(const std::string& id, Rect r, bool enabled) {
    Hot& h = hots[id];
    h.r = r; h.on = enabled;
    const bool inside = enabled && active && r.has(mx, my) && (grabbed.empty() || grabbed == id);
    h.over = inside;
    h.down = pressed && grabbed == id;
    h.hover.target = inside || h.down; h.press.target = h.down;
    h.hover.step(20, 0.85f); h.press.step(34, 0.55f);
    if (inside) wantsHand = true;
    return h;
}

// ---- state from the app -----------------------------------------------------

// While the view hands over to the clock, the song that just ended stays as it was.
Player& Scene::pl() const { return demo ? demoPlayer : app.idle() ? lastPlayer : app.player; }
bool Scene::isIdle() const { return showIdle || (!demo && app.idle()); }
double Scene::pos() const { return freeze >= 0 ? freeze : !demo && app.idle() ? lastPos : demo ? std::fmod(Clock::t - demoStart, demoPlayer.length) : app.position(); }
void Scene::togglePlay() { if (!demo) app.toggle(); }

void Scene::adopt(const Scene& o, double at) {
    const Player real = o.pl();
    setDemo(true);
    demoPlayer.title = real.title.empty() ? demoPlayer.title : real.title;
    demoPlayer.artist = real.artist.empty() ? demoPlayer.artist : real.artist;
    title = nextTitle = demoPlayer.title; artist = nextArtist = demoPlayer.artist; swapAt = -1;
    seenTrack = app.trackRevision; seenArt = -7;
    coverSlot = o.coverSlot; thumbSlot = o.thumbSlot;
    coverMix.set(1); thumbMix.set(float(thumbSlot)); coverAlpha.set(1); coverIn.set(1);
    haveCover = o.haveCover; haveThumb = o.haveThumb;
    fluidT = o.fluidT; freeze = at;
}

// The settings preview needs something to show when no player is open.
void Scene::setDemo(bool on) {
    if (on == demo) return;
    demo = on;
    demoStart = Clock::t;
    seenLyrics = seenTrack = seenArt = -1; swapAt = -1; coverIn.set(1);
    fillReady = false;
    if (!on) return;
    demoPlayer = {};
    demoPlayer.id = "demo"; demoPlayer.name = "Preview"; demoPlayer.title = "Paper Lanterns"; demoPlayer.artist = "Your music here";
    demoPlayer.length = 26; demoPlayer.playing = true; demoPlayer.canSeek = demoPlayer.canNext = demoPlayer.canPrev = true;
    demoPlayer.volume = 0.6; demoPlayer.shuffle = 0; demoPlayer.repeat = 1;
    static const char* words[] = {"Light the street with paper lanterns", "Let the evening come in slowly", "Every window hums a little", "Hold the last note till the morning", "Then we carry it home"};
    demoLines.clear();
    double t = 0.6;
    for (const char* w : words) {
        LyricLine l; l.time = t; l.text = w;
        std::istringstream in(w); std::string one; std::vector<std::string> all;
        while (in >> one) all.push_back(one);
        for (size_t i = 0; i < all.size(); i++) {
            const bool last = i + 1 == all.size();
            const double d = last ? 1.35 : 0.2 + 0.05 * double(all[i].size());
            l.words.push_back({t, d, all[i] + (last ? "" : " ")}); t += d + (i == 2 ? 0.12 : 0);
        }
        l.dur = t - l.time; t += demoLines.size() == 2 ? 6.5 : 0.75; // room for a break
        demoLines.push_back(l);
    }
    demoPlayer.length = t + 1.5;
}

// Two files can hold the same sleeve in different sizes.
static bool alike(const Cover& a, const Cover& b) {
    if (a.path == b.path) return true;
    if (a.card || b.card || a.thumb.size() != b.thumb.size() || a.thumb.empty()) return false;
    double d = 0;
    for (size_t i = 0; i < a.thumb.size(); i++) d += std::abs(int(a.thumb[i]) - int(b.thumb[i]));
    return d / double(a.thumb.size()) < 2.5;
}
void Scene::sync() {
    if (!demo && !app.idle()) { lastPlayer = app.player; lastPos = app.position(); }
    else if (!demo) { lastPlayer.playing = false; lastPlayer.id.clear(); }
    const Player& p = pl();
    playing.go(p.playing, 420);
    if (seenTrack != app.trackRevision) {
        const bool first = seenTrack < 0;
        seenTrack = app.trackRevision;
        swapAt = Clock::t + (first ? 0 : 0.26);
        // Without lyrics from the new song yet, the old ones must go at once.
    }
    if (!isIdle() && (p.title != nextTitle || p.artist != nextArtist)) { nextTitle = p.title; nextArtist = p.artist; if (swapAt < 0) swapAt = Clock::t + 0.26; }
    if (swapAt >= 0 && Clock::t >= swapAt) {
        if (title.empty() || enter.at() < 0.08f || (title == nextTitle && artist == nextArtist)) { title = nextTitle; artist = nextArtist; titleAt = Clock::t; swapAt = -1; meta.go(1, 360); }
        else { meta.go(0, 160, Ease::InCubic); if (meta.at() <= 0.01f) { title = nextTitle; artist = nextArtist; titleAt = Clock::t; swapAt = -1; meta.go(1, 360); } }
    }
    if (swapAt >= 0) Clock::moving = true;
    idleA.go(isIdle(), isIdle() ? 1100 : 800, Ease::InOutSine);
    if (const int r = demo ? -7 : app.lyrics.revision; seenLyrics != r && (demo || !app.idle())) { seenLyrics = r; lyricView.setLines(demo ? demoLines : app.lyrics.lines); menuScroll = 0; }

    if (demo && seenArt != -7) {
        // A paper lantern in the colours of the last song.
        seenArt = -7;
        const auto t = lastThumb();
        const int n = 480;
        std::vector<uint8_t> px(size_t(n) * n * 4);
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
            const float u = (x + 0.5f) / n * 2 - 1, v = (y + 0.5f) / n * 2 - 1, r = std::sqrt(u * u + v * v * 1.25f);
            const float in = clampf((0.62f - r) * n / 2, 0, 1), rib = 0.86f + 0.14f * std::cos(std::asin(clampf(v / 0.56f, -1, 1)) * 15);
            const uint8_t* c = &t[size_t((y * kThumb / n) * kThumb + x * kThumb / n) * 4];
            const float lamp[3] = {255, 226 - 60 * r, 176 - 120 * r};
            for (int k = 0; k < 3; k++) px[size_t(y * n + x) * 4 + size_t(k)] = uint8_t(clampf(mixf(c[k] * 0.8f, lamp[k] * rib, in), 0, 255));
            px[size_t(y * n + x) * 4 + 3] = 255;
        }
        gfx.coverTexture(coverSlot, px.data(), n, n);
        coverMix.set(1); haveCover = true; nextThumb = t; thumbWaiting = true;
        coverAlpha.set(1);
    }
    if (!demo && !app.idle() && seenArt != app.art.revision) {
        seenArt = app.art.revision;
        const auto& c = app.art.cover;
        if (c) coverLost = -1; else if (coverLost < 0) coverLost = Clock::t;
        coverAlpha.go(c || app.art.looking ? 1 : 0, 380);
        // While the next cover is being fetched the last one stays exactly as it is, still or moving.
        // Its clip often opens before the picture is decoded and must not appear ahead of it.
        if (c || !app.art.looking) {
            const bool twin = c && shownArt && haveCover && alike(*c, *shownArt);
            if (twin) { // the same sleeve: another song of the album, or the same file decoded again
                if (c->image && c != shownArt && c->path == shownArt->path && !clipLive && coverDue < 0 && coverMix.at() == coverMix.to)
                    gfx.coverTexture(coverSlot, c->image->px.data(), c->image->w, c->image->h);
                if (c->image) shownArt = c;
                coverTrack = app.trackRevision;
                if (!clipLive && !app.art.video.empty() && app.art.video != clipPath) { clip.reset(); openClip(app.art.video); }
            } else {
                if (app.art.video != clipPath) { clip.reset(); clipLive = false; openClip(app.art.video); }
                if (c && c->image && c != shownArt) {
                    shownArt = c; coverDue = Clock::t;
                    nextThumb = c->thumb; thumbWaiting = true;
                }
            }
        }
    }
    if (!clip && S.motionCover && !clipPath.empty() && clipAsked != clipPath) openClip(clipPath);
    static std::vector<uint8_t> frame;
    const bool animated = !clipPath.empty() && S.motionCover && !preview;
    // A new cover enters once. If it is animated it waits a moment for its first
    // frame and slides in already alive, instead of being replaced on arrival.
    if (coverDue >= 0 && shownArt) {
        int w = 0, h = 0;
        const bool moves = animated && clip && clip->frame(frame, w, h);
        if (moves || !animated || Clock::t - coverDue > 1.3) {
            coverDue = -1;
            coverSlot ^= haveCover ? 1 : 0;
            if (moves) gfx.coverFrame(coverSlot, frame.data(), w, h);
            else gfx.coverTexture(coverSlot, shownArt->image->px.data(), shownArt->image->w, shownArt->image->h);
            // A new song slides in from the side it was asked for; a sharper copy just fades.
            const bool newSong = coverTrack != app.trackRevision;
            coverTrack = app.trackRevision;
            coverDir = !newSong || !haveCover ? 0 : Clock::t - prevAt < 6 && prevAt > nextAt ? -1 : 1;
            if (haveCover && enter.at() >= 0.08f) { swaps++; coverMix.set(0); coverMix.go(1, coverDir ? 1000 : 500, coverDir ? Ease::Expo : Ease::OutCubic); } else { coverMix.set(1); coverIn.set(0.90f); coverIn.go(1, 1000, Ease::Expo); }
            haveCover = true; clipLive = moves;
        }
        Clock::moving = true;
    }
    if (!haveThumb) {
        auto t = nextThumb.empty() ? lastThumb() : nextThumb;
        gfx.thumb(0, t.data(), kThumb); gfx.thumb(1, t.data(), kThumb);
        haveThumb = true; thumbWaiting = false; thumbSlot = 0; thumbMix.set(0);
    }
    if (thumbWaiting && thumbMix.at() == thumbMix.to) { // finish one colour change before the next
        thumbSlot ^= 1;
        gfx.thumb(thumbSlot, nextThumb.data(), kThumb);
        // The song may have changed while the view was away: open in its colours, don't fade from the last ones.
        if (enter.at() < 0.08f) thumbMix.set(float(thumbSlot)); else thumbMix.go(float(thumbSlot), 1400, Ease::InOutSine);
        thumbWaiting = false;
    }
    if (animated) {
        // A clip that missed the entrance waits for it to finish, then takes over softly.
        if (clip && haveCover && coverDue < 0 && (clipLive || coverMix.at() == coverMix.to)) {
            clip->pause(!p.playing && clipLive);
            int w, h;
            if (clip->frame(frame, w, h)) {
                if (!clipLive) { coverSlot ^= 1; coverDir = 0; swaps++; coverMix.set(0); coverMix.go(1, 1800, Ease::InOutSine); clipLive = true; }
                gfx.coverFrame(coverSlot, frame.data(), w, h);
                if (S.liveColour && Clock::t - thumbAt > 0.12 && !thumbWaiting) {
                    // Ease the colours towards the moving picture instead of cutting to it.
                    thumbAt = Clock::t;
                    auto t = blurThumb(frame.data(), w, h, w * 4);
                    if (nextThumb.size() == t.size()) for (size_t i = 0; i < t.size(); i++) t[i] = uint8_t(nextThumb[i] + (t[i] - nextThumb[i]) * 0.12f + 0.5f);
                    nextThumb = t;
                    if (thumbMix.at() == thumbMix.to) gfx.thumb(thumbSlot, nextThumb.data(), kThumb);
                }
            }
            Clock::moving = true;
        }
    } else if (clip) { clip.reset(); clipAsked.clear(); clipLive = false; }
}

// ---- drawing ----------------------------------------------------------------

static struct { std::vector<uint8_t> px; int w = 0, h = 0; float blurred = -1; } desk;
void Scene::setDesktop(std::vector<uint8_t> rgba, int w, int h) { desk.px = std::move(rgba); desk.w = w; desk.h = h; desk.blurred = -1; }
bool Scene::hasDesktop() { return !desk.px.empty(); }
// Three passes of a box blur, close enough to a gaussian.
static std::vector<uint8_t> soften(const std::vector<uint8_t>& in, int w, int h, float sigma) {
    std::vector<float> a(in.begin(), in.end()), b(a.size());
    const int r = int(std::lround(sigma));
    for (int pass = 0; r > 0 && pass < 3; pass++)
        for (int axis = 0; axis < 2; axis++) {
            const int n = axis ? h : w, m = axis ? w : h, step = axis ? w * 4 : 4, row = axis ? 4 : w * 4;
            for (int j = 0; j < m; j++) for (int k = 0; k < 3; k++) {
                const float* s = &a[size_t(j) * size_t(row) + size_t(k)]; float* d = &b[size_t(j) * size_t(row) + size_t(k)];
                auto at = [&](int i) { return s[size_t(std::clamp(i, 0, n - 1)) * size_t(step)]; };
                float sum = 0;
                for (int i = -r; i <= r; i++) sum += at(i);
                for (int i = 0; i < n; i++) { d[size_t(i) * size_t(step)] = sum / float(2 * r + 1); sum += at(i + r + 1) - at(i - r); }
            }
            std::swap(a, b);
        }
    std::vector<uint8_t> out(in.size(), 255);
    for (size_t i = 0; i < out.size(); i++) if (i % 4 != 3) out[i] = uint8_t(clampf(a[i] + 0.5f, 0, 255));
    return out;
}
void Scene::backdrop(float in) {
    if (S.backdrop > 1.5f && (desk.px.empty() ? gfx.hasDesktop : !gfx.hasDesktop || desk.blurred != S.seeBlur)) {
        desk.blurred = S.seeBlur;
        gfx.desktop(desk.px.empty() ? desk.px : soften(desk.px, desk.w, desk.h, S.seeBlur * 0.16f), desk.w, desk.h);
    }
    const double dt = lastDraw ? std::min(0.1, Clock::t - lastDraw) : 0;
    lastDraw = Clock::t;
    flowSpeed.go(pl().playing || isIdle() ? 1.6f : 0.55f, 1600, Ease::InOutSine);
    fluidT += dt * flowSpeed.at() * S.flow / 100 * (Clock::reduce ? 0.35 : 1);
    FluidLook f;
    f.time = float(std::fmod(fluidT, 100000)); f.mix = thumbMix.at();
    f.saturation = S.saturation / 100; f.brightness = 1.02f * S.brightness / 100;
    f.vignette = S.vignette / 100; f.zoom = mixf(1.08f, 1, in); f.style = int(S.backdrop);
    f.see = f.style == 2 ? S.seeThrough / 100 : 0;
    f.alpha = f.style == 2 && !gfx.hasDesktop ? 1 - f.see : 1;
    const Vec4 a = app.art.cover ? app.art.cover->accent : Vec4{0.3f, 0.36f, 0.5f, 1};
    f.flat = {a.r * 0.24f * S.brightness / 100, a.g * 0.24f * S.brightness / 100, a.b * 0.24f * S.brightness / 100, 1};
    look = f;
    gfx.fluid(f, W, H, (preview ? 12 : 6) / (f.style == 2 ? 1.5f : 1));
    gfx.present(f);
}

void Scene::coverArt(Rect r, float alpha) {
    breathe.go(S.breathe && !pl().playing ? 0.92f : 1, 650, Ease::Back);
    const float base = breathe.at() * coverIn.at();
    r = r.scaled(base);
    if (base == 1) { const float s = gfx.scale; r = {std::round(r.x * s) / s, std::round(r.y * s) / s, std::round(r.w * s) / s, std::round(r.h * s) / s}; }
    const float radius = S.record ? r.w / 2 : r.w * S.coverRadius / 100, show = coverAlpha.at() * alpha;
    // The last cover stays until the next one is ready; only a long search shows a shimmer.
    const bool missing = !demo && !app.idle() && !app.art.cover && (!app.art.looking || Clock::t - coverLost > 3);
    if (!haveCover && !missing && Clock::t - coverLost < 0.5) { Clock::moving = true; return; }
    if (missing || !haveCover) {
        const float phase = float(std::fmod(Clock::t, 1.6) / 1.6);
        gfx.push(ShShimmer, r, white(0.09f * alpha), white(app.art.looking ? 0.10f * alpha : 0), {radius, ease(Ease::InOutSine, phase)});
        if (app.art.looking) Clock::moving = true;
        else text.put("♪", ui(r.w * 0.28f, 300), r.x, r.cy() - r.w * 0.19f, white(0.5f * alpha), r.w, 0.5f);
        return;
    }
    if (S.record) { // runs up and down like a platter
        platter.target = pl().playing || demo ? 1 : 0; platter.step(2.6f, 1);
        if (!Clock::reduce && platter.x > 0.002f) { spin = float(std::fmod(spin + Clock::dt * platter.x * 2 * M_PI / 9, 2 * M_PI)); Clock::moving = true; }
    }
    const float m = coverMix.at(), d = float(coverDir) * r.w;
    auto one = [&](Rect c, int slot, float a) {
        if (a <= 0.003f) return;
        const float rad = S.record ? c.w / 2 : c.w * S.coverRadius / 100;
        gfx.softRect({c.x + c.w * 0.03f, c.y + c.h * 0.07f, c.w * 0.94f, c.h * 0.95f}, rad, c.w * 0.075f, {0, 0, 0, 0.30f * a});
        if (S.record) gfx.record(c, spin, slot, a); else gfx.cover(c, rad, slot, a);
    };
    if (m < 1 && coverDir) {
        Rect out = r.scaled(1 - 0.16f * m), in = r.scaled(0.84f + 0.16f * m);
        out.x -= d * 0.42f * m; in.x += d * 0.42f * (1 - m);
        one(out, coverSlot ^ 1, show * (1 - smooth(m * 1.35f)));
        one(in, coverSlot, show * smooth(m * 1.5f - 0.12f));
    } else if (m < 1) { one(r, coverSlot ^ 1, show); gfx.cover(r, radius, coverSlot, show * m); }
    else one(r, coverSlot, show);
}

void Scene::progressBar(Rect r, float alpha) {
    const Player& p = pl();
    const double len = std::max(1.0, p.length);
    const Rect hit{r.x - 4, r.y, r.w + 8, r.h};
    Hot& h = hot("bar", hit, p.canSeek && p.length > 0);
    barRect = r;
    const bool held = h.down, engaged = h.over || held;
    const float want = float(clampf(float(pos() / len), 0, 1));
    if (!fillReady) { fill.snap(want); fillReady = true; }
    fill.target = held ? clampf(drag, 0, 1) : want;
    // Track changes and seeks glide; normal playback follows the clock exactly.
    if (std::fabs(fill.x - fill.target) < 0.0025f && !held) fill.snap(fill.target); else fill.step(held ? 48 : 17, 1);
    // Pulling past either end stretches the bar, then it springs back.
    stretch.target = held ? (drag < 0 ? -std::tanh(-drag * 3) : drag > 1 ? std::tanh((drag - 1) * 3) : 0) : 0;
    stretch.step(30, 0.5f);
    const float pull = stretch.x * 14 * U;
    r.x += std::min(0.f, pull); r.w += std::fabs(pull);
    barThick.target = held ? S.barHover * 1.18f : engaged ? S.barHover : S.barHeight;
    if (barThick.x == 0) barThick.snap(S.barHeight);
    barThick.step(26, 0.62f);
    barThumb.target = held ? 1.25f : engaged ? 1 : 0;
    barThumb.step(28, 0.55f);
    const float th = std::max(1.5f, barThick.x) * U * (1 - 0.12f * std::fabs(stretch.x)), e = clampf(h.hover.x, 0, 1), cy = r.cy();
    const float x = r.w * clampf(fill.x, 0, 1), glow = S.barGlow / 100;
    const float dimA = p.canSeek ? 1 : 0.6f;
    alpha *= dimA;
    glowPulse += Clock::dt;
    const float beat = p.playing && !Clock::reduce ? 0.5f + 0.5f * std::sin(glowPulse * 2.4f) : 0;
    const int style = int(S.barStyle);
    if (style == 2) { // a row of cells that swell under the pointer
        const float gap = 3 * U; const int n = std::max(8, int(r.w / (9 * U)));
        const float cw = (r.w - gap * (n - 1)) / n;
        for (int i = 0; i < n; i++) {
            const float cx = r.x + i * (cw + gap), lit = clampf((x - (cx - r.x)) / cw, 0, 1);
            const float d = (cx + cw / 2 - mx) / (34 * U), close = std::exp(-d * d) * e;
            const float hh = th * (0.95f + close * 0.9f);
            gfx.rect({cx, cy - hh / 2, cw, hh}, std::min(cw, hh) / 2, white(alpha * mixf(0.2f + 0.08f * e, 0.96f, lit)));
        }
    } else {
        const Rect track{r.x, cy - th / 2, r.w, th};
        const float amp = style == 1 ? playing.at() * (1 - e * 0.55f) * 4.2f * U * (Clock::reduce ? 0 : 1) : 0;
        if (style == 1) {
            const float hx = std::min(r.w, x + 5 * U);
            if (hx < r.w - th) gfx.rect({r.x + hx, cy - th / 2, r.w - hx, th}, th / 2, white((0.20f + 0.06f * e) * alpha));
        } else gfx.rect(track, th / 2, white((0.22f + 0.07f * e) * alpha), white((0.13f + 0.04f * e) * alpha));
        if (engaged && !held) { // where a click would land
            const float hx = clampf(mx - r.x, 0, r.w);
            if (hx > x) gfx.rect({r.x, cy - th / 2, std::max(th, hx), th}, th / 2, white(0.13f * e * alpha));
        }
        const float w = std::max(th, x);
        if (glow > 0) gfx.softRect({r.x + 2 * U, cy - th * 0.42f, std::max(1.f, w - 4 * U), th * 0.84f}, th / 2, (5 + 6 * e) * U, white(alpha * glow * (0.16f + 0.42f * e)));
        if (style == 1) {
            const float hh = std::max(22 * U, th * 2);
            gfx.push(ShWave, {r.x, cy - hh / 2, w, hh}, white(0.8f * alpha), white(alpha), {float(std::fmod(-Clock::t * 3.4, 2 * M_PI)), amp, th});
        } else gfx.rect({r.x, cy - th / 2, w, th}, th / 2, white(mixf(0.86f, 0.96f, e) * alpha));
        // The head carries a soft light that breathes with playback.
        if (glow > 0) gfx.softRect({r.x + w - th * 1.1f, cy - th * 0.55f, th * 1.2f, th * 1.1f}, th, (8 + 3 * beat) * U, white(alpha * glow * (0.22f + 0.2f * beat + 0.3f * e)));
        if (barThumb.x > 0.02f) {
            const float k = barThumb.x, tw = (13 + 9 * k) * U * std::min(1.f, k * 1.5f), hh = (S.barHover + 9 * k) * U * std::min(1.f, k * 1.5f), tx = r.x + clampf(x, tw * 0.3f, r.w - tw * 0.3f);
            gfx.softRect({tx - tw / 2, cy - hh / 2 + 2 * U, tw, hh}, tw / 2, 6 * U, {0, 0, 0, 0.28f * alpha * std::min(1.f, k)});
            gfx.rect({tx - tw / 2, cy - hh / 2, tw, hh}, tw / 2, white(alpha));
        }
    }
    // The time bubble chases the pointer with a little weight.
    const float aim = held ? r.x + r.w * clampf(drag, 0, 1) : clampf(mx, r.x, r.x + r.w);
    bubble.target = engaged; bubble.step(24, 0.62f);
    if (bubble.x < 0.02f) bubbleX.snap(aim); else if (engaged) { bubbleX.target = aim; bubbleX.step(32, 0.72f); }
    if (bubble.x > 0.02f) {
        const std::string t = ::clockText(clampf((bubbleX.x - r.x) / r.w, 0, 1) * len);
        const Style st = ui(16 * U, 600, true);
        const float w = text.width(t, st) + 24 * U, hh = 34 * U, k = clampf(bubble.x, 0, 1.2f);
        const float lean = clampf(bubbleX.v * 0.004f, -5 * U, 5 * U), bx = clampf(bubbleX.x - w / 2, r.x - 20 * U, r.x + r.w - w + 20 * U) - lean;
        const Rect b{bx, cy - th / 2 - (18 + 27 * k) * U, w, hh};
        const Rect s = b.scaled(0.7f + 0.3f * k);
        gfx.softRect({s.x, s.y + 3 * U, s.w, s.h}, s.h / 2, 9 * U, {0, 0, 0, 0.22f * std::min(1.f, k) * alpha});
        gfx.rect(s, s.h / 2, white(0.95f * std::min(1.f, k) * alpha));
        text.put(t, st, b.x, b.cy() - text.height(st) / 2, {0.09f, 0.08f, 0.1f, std::min(1.f, k * k) * alpha}, b.w, 0.5f);
    }
}

void Scene::transport(Rect r, float alpha, bool compact) {
    const Player& p = pl();
    const float big = 58 * U, mid = r.cy();
    // Icons lean towards the pointer a touch, and settle back when it leaves.
    auto lean = [&](Hot& h, float cx, float cy, float& ox, float& oy) { const float k = clampf(h.hover.x, 0, 1) * 0.07f; ox = clampf(mx - cx, -big, big) * k; oy = clampf(my - cy, -big, big) * k; if (!h.r.has(mx, my)) ox = oy = 0; };
    auto halo = [&](Hot& h, float cx, float cy, float size, float base = 0) {
        const float v = clampf(h.hover.x, 0, 1.2f), a = base + 0.13f * v + 0.10f * clampf(h.press.x, 0, 1);
        const float s = size * (0.78f + 0.22f * v) * (1 - 0.07f * h.press.x);
        if (a > 0.004f) gfx.rect({cx - s / 2, cy - s / 2, s, s}, s / 2, white(a * alpha));
    };
    const float cx = r.cx();
    { // play and pause
        Hot& h = hot("play", {cx - big / 2, mid - big / 2, big, big}, p.canControl);
        halo(h, cx, mid, big + 6 * U);
        morph.target = p.playing; morph.step(24, 0.7f);
        float ox, oy; lean(h, cx, mid, ox, oy);
        const float s = 33 * U * (1 + 0.09f * h.hover.x - 0.17f * h.press.x);
        gfx.push(ShPlay, {cx - s / 2 + ox + 1.5f * U * (1 - morph.x), mid - s / 2 + oy, s, s}, white(alpha), white(alpha), {clampf(morph.x, -0.05f, 1.05f)});
    }
    const float gap = r.w * (compact ? 0.33f : 0.222f);
    for (int dir : {-1, 1}) {
        const bool can = dir > 0 ? p.canNext : p.canPrev;
        const float bx = cx + dir * gap;
        Hot& h = hot(dir > 0 ? "next" : "prev", {bx - big / 2, mid - big / 2, big, big}, can);
        halo(h, bx, mid, big);
        float ox, oy; lean(h, bx, mid, ox, oy);
        const float s = 21 * U * (1 + 0.09f * h.hover.x - 0.12f * h.press.x), a = alpha * (can ? 1 : 0.32f);
        // A click passes the arrows along: one leaves, one arrives.
        const float t = clampf(float((Clock::t - (dir > 0 ? nextAt : prevAt)) / 0.42), 0, 1), e = Clock::reduce ? 1 : ease(Ease::Expo, t);
        if (t < 1) Clock::moving = true;
        const float step = s * 0.80f;
        for (int i = -1; i <= 1; i++) {
            const float slot = i - 0.5f + e; // -1.5 .. 1.5 while sliding
            const float vis = t >= 1 ? (i == 1 ? 0 : 1) : clampf(1.5f - std::fabs(slot), 0, 1);
            const float at = t >= 1 ? (i + 0.5f) : slot;
            if (vis <= 0.01f) continue;
            const float k = s * (0.6f + 0.4f * vis);
            gfx.push(ShTriangle, {bx + dir * at * step - k / 2 + ox, mid - k / 2 + oy, k, k}, white(a * vis), white(a * vis), {float(dir)});
        }
    }
    if (S.showModes && !compact) {
        const float edge = r.w * 0.5f - 21 * U, sz = 44 * U;
        if (p.shuffle >= 0) {
            Hot& h = hot("shuffle", {cx - edge - sz / 2, mid - sz / 2, sz, sz});
            halo(h, cx - edge, mid, sz, p.shuffle > 0 ? 0.17f : 0);
            icon::draw(text, icon::Shuffle, cx - edge, mid, 23 * U, white(alpha * (p.shuffle > 0 ? 1 : 0.66f + 0.3f * clampf(h.hover.x, 0, 1))), 1.8f, 1 + 0.08f * h.hover.x - 0.14f * h.press.x);
        }
        if (p.repeat >= 0) {
            Hot& h = hot("repeat", {cx + edge - sz / 2, mid - sz / 2, sz, sz});
            halo(h, cx + edge, mid, sz, p.repeat > 0 ? 0.17f : 0);
            icon::draw(text, p.repeat == 2 ? icon::RepeatOne : icon::Repeat, cx + edge, mid, 23 * U, white(alpha * (p.repeat > 0 ? 1 : 0.66f + 0.3f * clampf(h.hover.x, 0, 1))), 1.8f, 1 + 0.08f * h.hover.x - 0.14f * h.press.x);
        }
    }
}

// Long names glide instead of being cut off.
void Scene::running(const std::string& s, const Style& st, float left, float y, float inner, float al, Vec4 c) {
    const Shaped& sh = text.shape(s, st);
    if (sh.width <= inner) { text.draw(sh, st, left + (inner - sh.width) * al, y + text.ascent(st), c); return; }
    const float gap = 56 * U, cycle = sh.width + gap, speed = 34 * U;
    const double wait = 2.4, period = wait + cycle / speed, t = std::fmod(Clock::t - titleAt, period);
    const float off = Clock::reduce ? 0 : float(std::max(0.0, t - wait) * speed);
    if (!Clock::reduce) Clock::moving = true;
    const Shaped copy = sh;
    for (float x : {left - off, left - off + cycle}) for (auto& g : copy.glyphs) {
        const float gx = x + g.x, f = std::min(off > 0 ? clampf((gx + g.adv - left) / (18 * U), 0, 1) : gx + g.adv > left ? 1.f : 0.f, clampf((left + inner - gx - g.adv) / (26 * U), 0, 1));
        if (f > 0) text.glyph(g, st, x, y + text.ascent(st), fade(c, f), fade(c, f));
    }
}

void Scene::deck(Rect r, float alpha) {
    const int box = int(S.box);
    const bool over = active && r.has(mx, my) && grabbed.empty() && menu.empty();
    deckLight.target = over && S.follow ? 1 : 0; deckLight.step(9, 1);
    deckLift.target = over || grabbed == "bar"; deckLift.step(16, 0.8f);
    if (over) { const float k = 1 - std::exp(-Clock::dt * 16); lightX = deckLight.x < 0.03f ? mx : mixf(lightX, mx, k); lightY = deckLight.x < 0.03f ? my : mixf(lightY, my, k); }
    const float radius = S.boxRadius * U;
    if (box < 3) {
        gfx.softRect({r.x + 6 * U, r.y + 12 * U, r.w - 12 * U, r.h - 4 * U}, radius, 22 * U, {0, 0, 0, 0.13f * alpha});
        if (box == 2) gfx.rect(r, radius, {0.07f, 0.07f, 0.08f, 0.72f * alpha});
        else gfx.glassPanel(r, radius, alpha, lightX, lightY, deckLight.x, false, clampf(deckLift.x, 0, 1) * 0.35f);
    }
    const float pad = 26 * U, inner = r.w - 2 * pad, m = meta.at() * alpha;
    const float left = r.x + pad, al = S.titleAlign ? 0 : 0.5f;
    const Style big = ui(28 * U, 640), small = ui(22 * U, 460);
    const float rise = (1 - meta.at()) * 8 * U;
    auto line = [&](const std::string& s, const Style& st, float y, Vec4 c) { running(s, st, left, y, inner, al, c); };
    const float th = text.height(big), ah = text.height(small);
    // The words step back while the time bubble passes over them.
    const float under = 1 - 0.72f * clampf(bubble.x, 0, 1);
    line(title, big, r.y + 19 * U + rise, white(m));
    line(artist, small, r.y + 19 * U + th + rise, white(0.76f * m * under));
    const float railY = r.y + 19 * U + th + ah + 11 * U, railH = 38 * U;
    float bx = left, bw = inner;
    if (S.times) {
        const Style ts = ui(16 * U, 580, true);
        const double len = pl().length;
        const float slotW = text.width(len >= 3600 ? "-0:00:00" : "-00:00", ts);
        const double at = grabbed == "bar" ? clampf(drag, 0, 1) * len : pos();
        const float a = alpha * (0.86f + 0.14f * clampf(deckLift.x, 0, 1)), y = railY + (railH - text.height(ts)) / 2;
        text.put(::clockText(at), ts, left, y, white(a));
        text.put(len > 0 ? (S.timeRight ? ::clockText(len) : "−" + ::clockText(len - at)) : "–:––", ts, left, y, white(a), inner, 1);
        bx += slotW + 12 * U; bw -= 2 * (slotW + 12 * U);
    }
    progressBar({bx, railY, bw, railH}, alpha);
    transport({left, railY + railH + 3 * U, inner, 66 * U}, alpha);
}

// ---- controls that turn into menus --------------------------------------------

void Scene::openMenu(const std::string& name) {
    if (menu == name) { menu.clear(); return; }
    menu = name; menuShown = name; menuA.snap(0); menuScroll = 0; menuRow.snap(-1);
    menuFrom = name == "lyrics" ? cluster : playerPill;
    autoKnob.snap(name == "lyrics" ? !app.lyrics.pinned : S.player.empty());
    rulerX.snap(S.offset);
}

// Three bars that dance while something plays and rest when it stops.
void Scene::equaliser(float cx, float cy, float size, float alpha, bool on) {
    static const float rate[] = {7.1f, 9.4f, 8.2f};
    size *= 0.86f;
    const float w = size * 0.17f, gap = size * 0.31f, live = on && !Clock::reduce ? 1 : 0;
    for (int i = 0; i < 3; i++) {
        const float t = float(std::fmod(Clock::t, 1000));
        const float v = live ? 0.42f + 0.24f * (0.5f + 0.5f * std::sin(t * rate[i] + i * 1.9f)) + 0.24f * (0.5f + 0.5f * std::sin(t * rate[i] * 0.61f + i)) : 0.26f;
        const float h = std::max(w, size * v);
        gfx.rect({cx + (i - 1) * gap - w / 2, cy - h / 2, w, h}, w / 2, white(alpha));
    }
}

void Scene::topBar(float alpha) {
    const float k = std::max(0.86f, U), h = 54 * k, y0 = 30 * k, side = 44 * k;
    const float hidden = clampf(menuA.x * 1.8f, 0, 1);
    auto shell = [&](Rect r, float a) {
        gfx.softRect({r.x + 4 * k, r.y + 8 * k, r.w - 8 * k, r.h - 4 * k}, r.h / 2, 13 * k, {0, 0, 0, 0.16f * a});
        gfx.glassPanel(r, r.h / 2, a, mx, my, r.grow(30 * k).has(mx, my) && S.follow ? 0.8f : 0, false, 0, true);
    };
    if (S.showPlayer && !media::players().empty() && !preview) {
        const bool away = menuShown == "players";
        const float a = alpha * (away ? 1 - hidden : 1);
        const Style st = ui(17 * k, 560);
        const std::string name = pl().name.empty() ? "Choose a player" : pl().name;
        const float w = std::min(320 * k, text.width(name, st) + 86 * k);
        playerPill = {side, y0, w, h};
        Hot& b = hot("players", playerPill, a > 0.05f && menu.empty());
        const Rect r = playerPill.scaled(1 + 0.02f * b.hover.x - 0.045f * b.press.x);
        shell(r, a);
        const float e = clampf(b.hover.x, 0, 1);
        if (e > 0.01f) gfx.rect(r.grow(-5 * k), (r.h - 10 * k) / 2, white(0.10f * e * a));
        equaliser(r.x + 29 * k, r.cy(), 20 * k, a, pl().playing);
        text.put(name, st, r.x + 50 * k, r.cy() - text.height(st) / 2, white(a), w - 80 * k);
        icon::draw(text, icon::Down, r.x + r.w - 23 * k, r.cy() + (1 + 2 * e) * k, 19 * k, white(0.62f * a), 2.1f);
    }
    // One piece of glass holds everything on the right.
    const bool song = !isIdle(), vol = S.showVolume && pl().volume >= 0 && song;
    const float cell = 46 * k, pad = 4 * k, volW = vol ? 150 * k : 0;
    const float w = pad * 2 + volW + (song ? cell : 0) + cell;
    cluster = {W - side - w, y0, w, h};
    const float a = alpha * (menuShown == "lyrics" ? 1 - hidden : 1);
    if (a <= 0.003f) return;
    const bool live = a > 0.05f && menu.empty();
    shell(cluster, a);
    float x = cluster.x + pad;
    Rect target{}; bool any = false;
    auto item = [&](const char* id, float iw, bool on) -> Hot& { Hot& b = hot(id, {x, y0 + pad, iw, h - 2 * pad}, live && on); if (b.over || b.down) { target = b.r; any = true; } x += iw; return b; };
    Hot* v = vol ? &item("volume", volW, true) : nullptr;
    Hot* l = song ? &item("lyrics", cell, true) : nullptr;
    Hot* c = &item("close", cell, !preview);
    // A single highlight flows from one control to the next.
    static Spring bw;
    if (any) { if (blobA.x < 0.05f) { blob.snap(target.cx()); bw.snap(target.w * 0.8f); } blob.target = target.cx(); bw.target = target.w; }
    blobA.target = any; blobA.step(22, 1); blob.step(26, 0.78f); bw.step(26, 0.8f);
    const float press = std::max({v ? v->press.x : 0, l ? l->press.x : 0, c->press.x});
    if (blobA.x > 0.01f) { const Rect b{blob.x - bw.x / 2, y0 + pad, bw.x, h - 2 * pad}; gfx.rect(b.scaled(1 - 0.05f * press), b.h / 2, white((0.13f + 0.07f * press) * clampf(blobA.x, 0, 1) * a)); }
    if (v) {
        const Rect r = v->r;
        const float value = volumeDrag >= 0 ? volumeDrag : Clock::t - volumeAt < 0.6 ? float(volumeWant) : float(clampf(float(pl().volume), 0, 1));
        static Spring shown; shown.target = value; if (volumeDrag >= 0) shown.snap(value); else shown.step(26, 1);
        volumeRect = {r.x + 46 * k, r.y, r.w - 62 * k, r.h};
        icon::draw(text, value < 0.005f ? icon::Volume0 : value < 0.5f ? icon::Volume1 : icon::Volume2, r.x + 25 * k, r.cy(), 22 * k, white(a), 1.9f);
        volumeLift.target = Clock::t - volumeAt < 0.9; volumeLift.step(20, 0.8f);
        const float e = clampf(std::max(v->hover.x, volumeLift.x), 0, 1.3f), th = (5 + 7 * e) * k, fx = volumeRect.w * shown.x;
        gfx.rect({volumeRect.x, r.cy() - th / 2, volumeRect.w, th}, th / 2, white(0.24f * a));
        gfx.rect({volumeRect.x, r.cy() - th / 2, std::max(th, fx), th}, th / 2, white(0.96f * a));
    }
    if (l) icon::draw(text, icon::Lyrics, l->r.cx(), l->r.cy(), 22 * k, white(a), 2, 1 + 0.10f * l->hover.x - 0.12f * l->press.x);
    icon::draw(text, icon::Close, c->r.cx(), c->r.cy(), 22 * k, white(a), 2, 1 + 0.10f * c->hover.x - 0.12f * c->press.x);
}

void Scene::drawMenu() {
    menuA.target = !menu.empty(); menuA.step(menu.empty() ? 26 : 17, menu.empty() ? 1 : 0.72f);
    if (menuA.x < 0.004f || menuShown.empty()) return;
    const float k = std::max(0.86f, U), room = H - 60 * k;
    const bool ly = menuShown == "lyrics";
    const float w = (ly ? 470 : 430) * k;
    const float rows = ly ? std::max<size_t>(1, app.lyrics.sources.size()) * 78 * k : media::players().size() * 72 * k;
    const float want = std::min(room, 76 * k + 62 * k + rows + (ly ? 142 * k : 0) + 18 * k);
    menuH = menuA.x < 0.05f || menuH == 0 ? want : menuH + (want - menuH) * (1 - std::exp(-Clock::dt * 16)); // grows as sources arrive
    if (std::fabs(menuH - want) > 0.5f) Clock::moving = true;
    const Rect to{ly ? menuFrom.x + menuFrom.w - w : menuFrom.x, menuFrom.y, w, menuH};
    menuRect = to;
    menuPanel(to, clampf(menuA.x, 0, 1));
}

void Scene::menuPanel(const Rect& to, float a) {
    const float k = std::max(0.86f, U), t = menuA.x;
    // The control itself stretches into the panel, then the content arrives.
    auto lerp = [&](float p, float q) { return mixf(p, q, t); };
    const Rect r{lerp(menuFrom.x, to.x), lerp(menuFrom.y, to.y), lerp(menuFrom.w, to.w), lerp(menuFrom.h, to.h)};
    const float radius = mixf(menuFrom.h / 2, 38 * k, clampf(t, 0, 1)), show = smooth(a / 0.22f);
    gfx.captureBackdrop(r.grow(50 * k));
    gfx.softRect({r.x + 8 * k, r.y + 22 * k, r.w - 16 * k, r.h - 12 * k}, radius, 38 * k, {0, 0, 0, 0.34f * a});
    gfx.glassPanel(r, radius, show, mx, my, S.follow && r.has(mx, my) ? 0.55f : 0, true, 0, true);
    const float in = smooth((a - 0.42f) / 0.58f);
    if (in <= 0.003f) return;
    gfx.clip(r);
    const Style head = ui(27 * k, 680);
    const bool ly = menuShown == "lyrics";
    text.put(ly ? "Lyrics" : "Playing from", head, to.x + 28 * k, to.y + 24 * k, white(in));
    auto round = [&](const char* id, icon::Id ic, float cx, float spin) {
        Hot& b = hot(id, {cx - 21 * k, to.y + 19 * k, 42 * k, 42 * k}, !menu.empty() && a > 0.6f);
        gfx.rect(b.r.scaled(1 + 0.05f * b.hover.x - 0.08f * b.press.x), 21 * k, white((0.09f + 0.11f * clampf(b.hover.x, 0, 1)) * in));
        icon::draw(text, ic, b.r.cx(), b.r.cy(), 21 * k, white(in), 2.1f, 1 - 0.1f * b.press.x, spin);
    };
    round("menu:close", icon::Close, to.x + to.w - 39 * k, 0);
    // Turns while it looks, and always finishes the turn it is on.
    if (ly && app.lyrics.loading && refreshTurn >= 1) refreshTurn = 0;
    if (refreshTurn < 1) {
        refreshTurn += Clock::dt * 1.15f; Clock::moving = true;
        if (refreshTurn >= 1) refreshTurn = app.lyrics.loading ? refreshTurn - 1 : 1;
    }
    if (ly) round("refresh", icon::Refresh, to.x + to.w - 89 * k, app.lyrics.loading ? refreshTurn : ease(Ease::InOutSine, refreshTurn));
    if (ly) lyricMenu(to, in); else playerMenu(to, in);
    gfx.unclip();
}

// "Automatic" is a switch above the list; the list always shows what is in use.
static void autoRow(Gfx& gfx, Text& text, Hot& b, Spring& knob, const Rect& r, const char* label, const char* help, bool on, float k, float a) {
    knob.target = on; knob.step(24, 0.7f);
    gfx.rect(r, 20 * k, white(0.07f * clampf(b.hover.x, 0, 1) * a));
    const Style st = ui(17.5f * k, 580), sub = ui(15 * k, 440);
    const float hh = text.height(st) + text.height(sub), y = r.cy() - hh / 2;
    text.put(label, st, r.x + 14 * k, y, white(a));
    text.put(help, sub, r.x + 14 * k, y + text.height(st), white(0.66f * a));
    const float w = 54 * k, h = 32 * k, v = clampf(knob.x, 0, 1), d = mixf(20, 25, v) * k, sq = 4 * k * clampf(b.press.x, 0, 1);
    const Rect t{r.x + r.w - 14 * k - w, r.cy() - h / 2, w, h};
    gfx.rect(t, h / 2, white(mixf(0.20f, 0.96f, v) * a));
    const float cx = mixf(t.x + h / 2, t.x + w - h / 2, knob.x), dark = mixf(1, 0.10f, v);
    gfx.rect({cx - (d + sq) / 2, r.cy() - d / 2, d + sq, d}, d / 2, {dark, dark, dark * 1.04f, a});
}

void Scene::lyricMenu(const Rect& r, float a) {
    const float k = std::max(0.86f, U), pad = 14 * k, rowH = 78 * k;
    const auto& src = app.lyrics.sources;
    Hot& au = hot("src:auto", {r.x + pad, r.y + 74 * k, r.w - 2 * pad, 60 * k}, !menu.empty());
    autoRow(gfx, text, au, autoKnob, au.r, "Automatic", "Keeps the closest match in time", !app.lyrics.pinned, k, a);
    const float top = r.y + 138 * k, listH = r.h - 138 * k - 142 * k - 10 * k, maxS = std::max(0.f, src.size() * rowH - listH);
    menuScroll = clampf(menuScroll, 0, maxS);
    const Style name = ui(17.5f * k, 600), sub = ui(15.5f * k, 460), tag = ui(14 * k, 460);
    if (src.empty()) text.put(app.lyrics.loading ? "Looking for lyrics" : "Nothing found for this song", sub, r.x, top + rowH / 2 - text.height(sub) / 2, white(0.7f * a), r.w, 0.5f);
    int over = -1, chosen = -1;
    std::vector<Hot*> rows;
    for (size_t i = 0; i < src.size(); i++) {
        const Rect c{r.x + pad, top + i * rowH - menuScroll, r.w - 2 * pad, rowH - 4 * k};
        Hot& b = hot("src:" + src[i].id, c, !menu.empty() && c.cy() > top && c.cy() < top + listH);
        if (b.over) over = int(i);
        if (src[i].id == app.lyrics.selected) chosen = int(i);
        rows.push_back(&b);
    }
    // The selection is one tile that travels.
    if (chosen >= 0) { if (menuRow.x < 0) menuRow.snap(float(chosen)); menuRow.target = float(chosen); menuRow.step(20, 0.78f); const Rect c{r.x + pad, top + menuRow.x * rowH - menuScroll, r.w - 2 * pad, rowH - 4 * k}; gfx.rect(c, 22 * k, white(0.15f * a)); }
    const double t = pos() - S.offset + 0.1;
    for (size_t i = 0; i < src.size(); i++) {
        const Rect c = rows[i]->r;
        const float f = std::min(clampf((c.y + c.h - top) / rowH, 0, 1), clampf((top + listH - c.y) / rowH, 0, 1)), e = clampf(rows[i]->hover.x, 0, 1), va = a * f * f;
        if (va <= 0.003f) continue;
        if (int(i) != chosen) gfx.rect(c, 22 * k, white(0.07f * e * va));
        const float x = c.x + 14 * k, ty = c.y + 13 * k;
        text.put(src[i].name, name, x, ty, white(va), c.w * 0.55f);
        text.put(src[i].words ? "Word by word" : "Line by line", tag, c.x + c.w * 0.5f, ty + 2 * k, white(0.60f * va), c.w * 0.5f - 14 * k, 1);
        // What this source thinks is being sung right now, so timing can be compared by eye.
        const auto& ls = src[i].lines;
        auto it = std::upper_bound(ls.begin(), ls.end(), t, [](double v, const LyricLine& l) { return v < l.time; });
        const float ly = ty + text.height(name) + 3 * k, lw = c.w - 28 * k;
        if (it == ls.begin()) { text.put(ls.empty() ? "" : ls.front().text, sub, x, ly, white(0.42f * va), lw); continue; }
        const LyricLine& l = *--it;
        if (l.words.empty()) { text.put(l.text, sub, x, ly, white(0.88f * va), lw); continue; }
        float wx = x;
        for (auto& w : l.words) {
            const float ww = text.width(w.text, sub), lit = smooth(float((t - w.time) / std::max(0.08, w.dur)));
            if (wx + ww > x + lw) { text.put("…", sub, wx, ly, white(0.42f * va)); break; }
            text.put(w.text, sub, wx, ly, white(mixf(0.42f, 0.95f, lit) * va));
            wx += ww;
        }
    }
    (void)over;
    ruler({r.x + pad, r.y + r.h - 146 * k, r.w - 2 * pad, 132 * k}, a);
}

// A ruler you drag. It has weight, snaps to tenths, and reads in plain words.
void Scene::ruler(const Rect& r, float a) {
    const float k = std::max(0.86f, U), step = 15 * k;
    gfx.rect(r, 24 * k, {0, 0, 0, 0.17f * a});
    const Style st = ui(17.5f * k, 580, true), sub = ui(15 * k, 460, true);
    char v[48];
    if (std::fabs(S.offset) < 0.05f) snprintf(v, sizeof v, "In time"); else snprintf(v, sizeof v, "%.1f s %s", double(std::fabs(S.offset)), S.offset > 0 ? "later" : "earlier");
    text.put("Timing", st, r.x + 16 * k, r.y + 15 * k, white(a));
    const bool off = std::fabs(S.offset) >= 0.05f;
    Hot& z = hot("off0", {r.x + r.w - 88 * k, r.y + 9 * k, 76 * k, 34 * k}, off && !menu.empty());
    static Spring zA; zA.target = off; zA.step(22, 1);
    const float zx = clampf(zA.x, 0, 1);
    if (zx > 0.01f) { gfx.rect(z.r.scaled(1 - 0.05f * z.press.x), 17 * k, white((0.10f + 0.10f * clampf(z.hover.x, 0, 1)) * zx * a)); text.put("Reset", sub, z.r.x, z.r.cy() - text.height(sub) / 2, white(0.92f * zx * a), z.r.w, 0.5f); }
    text.put(v, sub, r.x + 16 * k, r.y + 17 * k, white(0.72f * a), r.w - 32 * k - 88 * k * zx, 1);
    const Rect tape{r.x, r.y + 50 * k, r.w, r.h - 54 * k};
    Hot& b = hot("tape", tape, !menu.empty());
    rulerX.target = S.offset;
    if (b.down) rulerX.snap(clampf(rulerStart - (mx - rulerGrab) / (step * 10), -10, 10)); else rulerX.step(20, 0.8f);
    const float cx = tape.cx(), base = tape.y + 34 * k;
    const int mid = int(std::lround(rulerX.x * 10)), span = int(r.w / 2 / step) + 1;
    for (int i = std::max(-100, mid - span); i <= std::min(100, mid + span); i++) {
        const float x = cx + (i - rulerX.x * 10) * step, d = std::fabs(x - cx) / (r.w / 2), f = clampf(1 - d * d, 0, 1);
        if (f <= 0.01f) continue;
        const bool big = i % 10 == 0, half = i % 5 == 0;
        const float close = std::exp(-std::pow((x - cx) / (22 * k), 2.f)), h = ((big ? 24 : half ? 18 : 11) + 9 * close) * k, w = 2.6f * k;
        gfx.rect({x - w / 2, base - h / 2, w, h}, w / 2, white((big ? 0.80f : half ? 0.52f : 0.30f) * f * a));
        if (big) { snprintf(v, sizeof v, "%d", i / 10); text.put(v, ui(13 * k, 500, true), x - 20 * k, base + 18 * k, white(0.55f * f * (1 - close) * a), 40 * k, 0.5f); }
    }
    const float w = (4 + 2 * clampf(b.press.x, 0, 1)) * k, h = (44 + 6 * clampf(b.hover.x, 0, 1)) * k;
    gfx.softRect({cx - w / 2, base - h / 2, w, h}, w / 2, 8 * k, white(0.35f * a));
    gfx.rect({cx - w / 2, base - h / 2, w, h}, w / 2, white(a));
}

void Scene::playerMenu(const Rect& r, float a) {
    const float k = std::max(0.86f, U), pad = 14 * k, rowH = 72 * k;
    Hot& au = hot("ply:", {r.x + pad, r.y + 74 * k, r.w - 2 * pad, 60 * k}, !menu.empty());
    autoRow(gfx, text, au, autoKnob, au.r, "Automatic", "Follows whatever starts playing", S.player.empty(), k, a);
    const auto& ps = media::players();
    const float top = r.y + 138 * k, listH = r.h - 138 * k - 14 * k;
    menuScroll = clampf(menuScroll, 0, std::max(0.f, ps.size() * rowH - listH));
    const Style name = ui(17.5f * k, 600), sub = ui(15.5f * k, 460);
    int chosen = -1;
    for (size_t i = 0; i < ps.size(); i++) if (ps[i].id == pl().id) chosen = int(i);
    if (chosen >= 0) { if (menuRow.x < 0) menuRow.snap(float(chosen)); menuRow.target = float(chosen); menuRow.step(20, 0.78f); gfx.rect({r.x + pad, top + menuRow.x * rowH - menuScroll, r.w - 2 * pad, rowH - 4 * k}, 22 * k, white(0.15f * a)); }
    for (size_t i = 0; i < ps.size(); i++) {
        const Rect c{r.x + pad, top + i * rowH - menuScroll, r.w - 2 * pad, rowH - 4 * k};
        Hot& b = hot("ply:" + ps[i].id, c, !menu.empty() && c.cy() > top && c.cy() < top + listH);
        const float f = std::min(clampf((c.y + c.h - top) / rowH, 0, 1), clampf((top + listH - c.y) / rowH, 0, 1)), va = a * f * f, e = clampf(b.hover.x, 0, 1);
        if (int(i) != chosen) gfx.rect(c, 22 * k, white(0.07f * e * va));
        equaliser(c.x + 32 * k, c.cy(), 24 * k, va * (ps[i].playing ? 1 : 0.5f), ps[i].playing);
        const float hh = text.height(name) + text.height(sub), y = c.cy() - hh / 2, x = c.x + 62 * k, w = c.w - 78 * k;
        text.put(ps[i].name, name, x, y, white(va), w);
        text.put(ps[i].title.empty() ? "Nothing playing" : ps[i].artist.empty() ? ps[i].title : ps[i].title + ", " + ps[i].artist, sub, x, y + text.height(name), white(0.66f * va), w);
    }
}

// The slim player used when only the words are on screen.
void Scene::dock(Rect r, float alpha) {
    if (alpha <= 0.003f) return;
    const bool over = active && r.has(mx, my) && menu.empty();
    deckLight.target = over && S.follow; deckLight.step(9, 1);
    if (over) { lightX = mx; lightY = my; }
    gfx.captureBackdrop(r.grow(40 * U));
    gfx.softRect({r.x + 10 * U, r.y + 16 * U, r.w - 20 * U, r.h - 8 * U}, 44 * U, 30 * U, {0, 0, 0, 0.26f * alpha});
    gfx.glassPanel(r, r.h / 2, alpha, lightX, lightY, deckLight.x, true, 0, true);
    const float c = r.h - 28 * U;
    if (haveCover) gfx.cover({r.x + 14 * U, r.y + 14 * U, c, c}, c / 2, coverSlot, alpha);
    const Style big = ui(21 * U, 620), small = ui(17 * U, 460), ts = ui(15.5f * U, 560, true);
    const float tx = r.x + c + 34 * U, tw = 250 * U, hh = text.height(big) + text.height(small), m = meta.at() * alpha;
    running(title, big, tx, r.cy() - hh / 2, tw, 0, white(m));
    running(artist, small, tx, r.cy() - hh / 2 + text.height(big), tw, 0, white(0.72f * m));
    transport({tx + tw + 16 * U, r.y, 236 * U, r.h}, alpha, true);
    const float bx = tx + tw + 272 * U, slotW = text.width("-00:00", ts), end = r.x + r.w - 36 * U, ty = r.cy() - text.height(ts) / 2;
    const double len = pl().length, at = grabbed == "bar" ? clampf(drag, 0, 1) * len : pos();
    text.put(::clockText(at), ts, bx, ty, white(0.9f * alpha), slotW, 1);
    text.put(S.timeRight ? ::clockText(len) : "−" + ::clockText(len - at), ts, end - slotW, ty, white(0.9f * alpha));
    progressBar({bx + slotW + 14 * U, r.cy() - 19 * U, end - slotW * 2 - 28 * U - bx, 38 * U}, alpha);
}

// Resting lines where the words will appear.
void Scene::skeleton(Rect pane, float alpha) {
    static const float widths[] = {0.78f, 0.46f, 0.86f, 0.62f, 0.38f};
    const float h = 34 * U;
    float y = pane.y + pane.h * 0.36f;
    const float phase = float(std::fmod(Clock::t, 1.9) / 1.9);
    for (int i = 0; i < 5; i++) {
        const float a = alpha * (1 - i * 0.17f);
        gfx.push(ShShimmer, {pane.x + pane.w * 0.03f, y, pane.w * 0.88f * widths[i], h}, white(0.11f * a), white(0.13f * a), {h / 2, clampf(phase * 1.25f - i * 0.05f, 0, 1)});
        y += (i % 2 ? 108 : 66) * U;
    }
    Clock::moving = true;
}

void Scene::idleScene(float alpha) {
    if (alpha <= 0.002f || S.idle == 2) return;
    const time_t t = time(nullptr);
    const tm lt = *localtime(&t);
    char hm[16], day[64];
    if (S.clock12) snprintf(hm, sizeof hm, "%d:%02d", lt.tm_hour % 12 ? lt.tm_hour % 12 : 12, lt.tm_min);
    else snprintf(hm, sizeof hm, "%02d:%02d", lt.tm_hour, lt.tm_min);
    char wd[24], mo[24];
    strftime(wd, sizeof wd, "%A", &lt); strftime(mo, sizeof mo, "%B", &lt);
    snprintf(day, sizeof day, "%s, %d %s", wd, lt.tm_mday, mo);
    if (clockText != hm) { clockOld = clockText; clockText = hm; if (!clockOld.empty()) { clockSwap.set(0); clockSwap.go(1, 900, Ease::Expo); } }
    const float size = std::min(H * 0.56f, W * 0.315f);
    const Style big{size, S.idle == 0 ? 620 : 240, 100, 144, true};
    const float total = text.width(clockText, big), cx = W / 2, base = H * 0.46f + size * 0.35f - (1 - alpha) * H * 0.045f;
    float x = cx - total / 2;
    const float sw = clockSwap.at();
    const auto now32 = toU32(clockText), old32 = toU32(clockOld);
    for (size_t i = 0; i < now32.size(); i++) {
        std::string g; putCode(g, now32[i]);
        const float w = text.width(g, big);
        const bool changed = old32.size() == now32.size() && old32[i] != now32[i] && sw < 1;
        auto put = [&](const std::string& s, float dy, float a) {
            if (a <= 0.01f) return;
            if (S.idle == 0) text.glassText(s, big, x, base + dy, alpha * a); else text.draw(text.shape(s, big), big, x, base + dy, white(alpha * a));
        };
        // Changed digits trade places vertically; the rest hold still.
        if (changed) { std::string o; putCode(o, old32[i]); put(o, -size * 0.22f * sw, 1 - std::min(1.f, sw * 1.6f)); put(g, size * 0.22f * (1 - sw), smooth(sw)); }
        else put(g, 0, 1);
        x += w;
    }
    const Style d = ui(size * 0.078f, 560), n = ui(size * 0.046f, 460);
    float y = base + size * 0.115f;
    if (S.showDate) { text.put(day, d, 0, y, white(0.96f * alpha), W, 0.5f); y += size * 0.115f; }
    text.put("Press play in any app", n, 0, y, white(0.70f * alpha), W, 0.5f);
}

void Scene::draw(float w, float h) {
    W = w; H = h;
    const bool wide = W >= H * 1.12f;
    U = wide ? std::min(W / 1920, H / 1080) : std::min(W / 1080, H / 1760);
    wantsHand = false;
    if (barThick.x == 0) barThick.snap(S.barHeight);
    sync();
    const float in = preview ? wayProgress() : enter.at();
    const int mode = way;
    gfx.glass = {S.refraction / 100, S.box == 1 ? std::max(0.75f, S.frost / 100) : S.frost / 100, S.rim / 100, S.tint / 100 * (S.box == 1 ? 1.5f : 1)};
    gfx.reveal = {mode, in, wide ? 0.255f : 0.5f, 0.36f};
    if (S.side && wide) gfx.reveal.cx = 1 - gfx.reveal.cx;
    backdrop(in);

    const float idle = smooth(idleA.at() * 1.8f - 0.8f), live = smooth(1 - idleA.at() * 1.8f); // one leaves before the other arrives
    const bool both = S.layout == 0, coverOn = S.layout != 1, wordsOn = S.layout != 2;
    const float travel = mode == 2 ? 0.10f : 0.035f;
    if (live > 0.002f) {
        const float deckW = (wide ? 640 : 570) * U * S.playerWidth / 100, deckH = 226 * U, gap = (wide ? 44 : 50) * U;
        // Side by side, cover and player fill the height of the screen together; however large, both stay on it.
        const float coverS = wide ? std::min({kCover * U * S.coverSize / 100, H * 0.93f - gap - deckH, W * 0.42f}) : 466 * U * S.coverSize / 100;
        // A song without words does not leave half the screen empty: the player moves to the middle.
        const bool wordless = !demo && !app.idle() && app.lyrics.lines.empty() && !app.lyrics.loading;
        if (!wordless) wordlessAt = -1; else if (wordlessAt < 0) wordlessAt = Clock::t;
        const bool alone = wordless && Clock::t - wordlessAt > 0.35;
        if (wordless && !alone) Clock::moving = true;
        const bool full = coverOn || alone;
        centre.target = !wordsOn || alone || !wide ? 1 : 0;
        if (!centreReady) { centre.snap(centre.target); centreReady = true; }
        centre.step(7.5f, 0.92f);
        const float sideX = S.side ? W * 0.745f : W * 0.255f, cx = mixf(sideX, W / 2, centre.x);
        const float top = wide ? std::max(H * 0.035f, (H - coverS - gap - deckH) * mixf(0.47f, 0.5f, centre.x)) : H * 0.075f;
        const float drop = (1 - in) * H * travel + (1 - live) * H * 0.05f;
        Rect pane = !wide ? Rect{W * 0.07f, H * 0.56f, W * 0.86f, H * 0.44f} : both ? Rect{S.side ? W * 0.05f : W * 0.5f, 0, W * 0.44f, H} : Rect{W * 0.12f, 0, W * 0.76f, H};
        const float slide = (1 - in) * W * 0.03f * (S.side ? -1 : 1);
        dockA.target = !full && (chrome.at() > 0.5f || grabbed == "bar"); dockA.step(16, 0.9f);
        const float dw = 1120 * U, dh = 108 * U;
        const Rect dockR{W / 2 - dw / 2, H - dh - 38 * U + (1 - dockA.x) * (dh + 60 * U), dw, dh};
        if (wordsOn && !alone) {
            const bool blocked = (!menu.empty() && menuRect.has(mx, my)) || (!full && dockR.has(mx, my));
            lyricView.hover(active && !blocked ? mx : -1e6f, my);
            lyricView.update(pane, pos() - S.offset + kLead, active && !preview, preview || in < 0.2f);
            const float ox = gfx.ox; gfx.ox += slide * gfx.scale;
            lyricView.cover = full || !wide ? 0 : clampf(dockA.x, 0, 1) * (dh + 38 * U);
            lyricView.draw(live);
            if (!demo && !app.idle() && app.lyrics.lines.empty()) skeleton(pane, live * in);
            gfx.ox = ox;
            if (lyricView.hoveringLine() && !preview) wantsHand = true;
        }
        if (full) {
            const Rect c{cx - coverS / 2, top + drop, coverS, coverS};
            coverArt(c.scaled(0.94f + 0.06f * in), live);
            if (!preview && !Clock::reduce) app.art.setPixels(int(std::lround(coverS * gfx.scale)));
            deck({cx - deckW / 2, top + coverS + gap + drop * 1.5f, deckW, deckH}, live);
        } else if (wide) dock(dockR, clampf(dockA.x, 0, 1) * live);
        else deck({cx - deckW / 2, H - deckH - 40 * U + (1 - dockA.x) * (deckH + 60 * U), deckW, deckH}, clampf(dockA.x, 0, 1) * live);
    }
    idleScene(idle * smooth(in));

    const bool held = !grabbed.empty() || !menu.empty();
    if (held) { lastMove = Clock::t; chrome.go(1, 280); }
    else if (Clock::t - lastMove > S.hideAfter) chrome.go(0, 420, Ease::InOutSine);
    pointerHidden = S.hideCursor && !held && Clock::t - lastMove > S.hideAfter;
    if (!preview) topBar(std::max(chrome.at(), menu.empty() ? 0.f : 1.f));
    drawMenu();
}

// ---- input ------------------------------------------------------------------

void Scene::move(float x, float y) {
    if (std::fabs(x - mx) + std::fabs(y - my) > 1 && active) activity();
    mx = x; my = y;
    if (grabbed == "bar") drag = (x - barRect.x) / std::max(1.f, barRect.w);
    if (grabbed == "tape") { const float v = clampf(std::round((rulerStart - (x - rulerGrab) / (150 * std::max(0.86f, U))) * 10) / 10, -10, 10); if (v != S.offset) { S.offset = v; app.touchSettings(); } }
    if (grabbed == "volume") { volumeDrag = barValue(x, volumeRect); if (now() - volumeSent > 0.03) { volumeSent = now(); media::setVolume(pl().id, volumeDrag); } }
}
void Scene::button(bool down) {
    if (!active) return;
    activity();
    if (down) {
        pressed = true; grabbed.clear();
        // Menu rows are checked first because they sit above everything else.
        const bool inMenu = !menu.empty() && menuRect.has(mx, my);
        for (int pass = 0; pass < 2 && grabbed.empty(); pass++)
            for (auto& [id, h] : hots) {
                const bool mine = id.find(':') != id.npos || id == "off0" || id == "tape" || id == "refresh";
                if (h.on && h.r.has(mx, my) && mine == (pass == 0) && (!inMenu || mine) && (!mine || !menu.empty())) { grabbed = id; break; }
            }
        if (grabbed.empty() && !inMenu) {
            if (!menu.empty()) menu.clear();
            else lyricView.click(mx, my);
        }
        if (grabbed == "bar" || grabbed == "volume") move(mx, my);
        if (grabbed == "tape") { rulerGrab = mx; rulerStart = S.offset; }
        if (grabbed == "volume" && mx < volumeRect.x - 6 * U) { // the speaker toggles mute
            static double before = 0.6;
            const double v = pl().volume;
            if (v > 0.005) before = v;
            media::setVolume(pl().id, v > 0.005 ? 0 : before);
            grabbed.clear(); volumeDrag = -1;
        }
        return;
    }
    pressed = false;
    const std::string id = grabbed;
    grabbed.clear();
    if (id == "bar") { const double s = clampf(drag, 0, 1) * pl().length; app.seek(s); fill.target = clampf(drag, 0, 1); drag = -1; return; }
    if (id == "volume") { if (volumeDrag >= 0) { media::setVolume(pl().id, volumeDrag); pl().volume = volumeDrag; } volumeDrag = -1; return; }
    if (!id.empty() && hots[id].r.has(mx, my)) act(id);
}
void Scene::act(const std::string& id) {
    if (id == "play") togglePlay();
    else if (id == "next") { nextAt = Clock::t; media::next(pl().id); }
    else if (id == "prev") { prevAt = Clock::t; if (pos() > 4 && pl().canSeek) app.seek(0); else media::previous(pl().id); }
    else if (id == "shuffle") { pl().shuffle = !pl().shuffle; media::setShuffle(pl().id, pl().shuffle); }
    else if (id == "repeat") { pl().repeat = (pl().repeat + 1) % 3; media::setRepeat(pl().id, pl().repeat); }
    else if (id == "close") { if (exit) exit(); }
    else if (id == "lyrics" || id == "players") openMenu(id);
    else if (id == "refresh") app.lyrics.refetch();
    else if (id == "off-" || id == "off+") { S.offset = clampf(std::round((S.offset + (id == "off+" ? 0.1f : -0.1f)) * 10) / 10, -10, 10); app.touchSettings(); }
    else if (id == "off0") { S.offset = 0; app.touchSettings(); }
    else if (id == "menu:close") menu.clear();
    else if (id == "src:auto") { if (app.lyrics.pinned) app.lyrics.automatic(); else if (!app.lyrics.selected.empty()) app.lyrics.select(app.lyrics.selected, true); }
    else if (!id.rfind("src:", 0)) app.lyrics.select(id.substr(4), true);
    else if (id == "ply:") app.pick(S.player.empty() ? pl().id : "");
    else if (!id.rfind("ply:", 0)) app.pick(id.substr(4));
}
void Scene::wheel(float, float dy) {
    if (!active) return;
    activity();
    if (!menu.empty() && menuRect.has(mx, my)) { if (hots["tape"].over && menu == "lyrics") { S.offset = clampf(std::round((S.offset + (dy > 0 ? 0.1f : -0.1f)) * 10) / 10, -10, 10); app.touchSettings(); } else menuScroll -= dy * 40; Clock::moving = true; return; }
    if (hots.count("volume") && hots["volume"].over) { nudgeVolume(dy * 0.04); return; }
    if (hots.count("bar") && hots["bar"].over) { app.seek(pos() + dy * 3); return; }
    if (S.layout != 2) lyricView.wheel(dy * lyricView.fontSize() * 1.6f);
}
// Repeated steps build on what was asked for, not on the player's late echo.
void Scene::nudgeVolume(double by) {
    if (pl().volume < 0 || isIdle()) return;
    const double from = Clock::t - volumeAt < 0.6 ? volumeWant : pl().volume;
    volumeWant = clampf(float(from + by), 0, 1); volumeAt = Clock::t;
    media::setVolume(pl().id, volumeWant);
}
bool Scene::key(int k, bool alt) {
    if (alt) return false;
    switch (k) {
    case SDLK_ESCAPE: if (!menu.empty()) menu.clear(); else if (exit) exit(); return true;
    case SDLK_SPACE: case SDLK_K: togglePlay(); activity(); return true;
    case SDLK_LEFT: app.seek(pos() - 5); return true;
    case SDLK_RIGHT: app.seek(pos() + 5); return true;
    case SDLK_N: act("next"); return true;
    case SDLK_P: act("prev"); return true;
    case SDLK_L: activity(); openMenu("lyrics"); return true;
    case SDLK_UP: case SDLK_DOWN:
        nudgeVolume(k == SDLK_UP ? 0.05 : -0.05); activity();
        return true;
    case SDLK_LEFTBRACKET: act("off-"); return true;
    case SDLK_RIGHTBRACKET: act("off+"); return true;
    case SDLK_COMMA: if (settings) settings(); return true;
    }
    return false;
}
