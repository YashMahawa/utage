#include "panel.hpp"
#include "updates.hpp"
#include "breaks.hpp"
#include "icons.hpp"
#include "platform.hpp"
#include <SDL3/SDL_keycode.h>

static Style st(float size, int weight = 460, bool tab = false) { return {size, weight, 40, 0, tab}; }
static Vec4 ink(float a) { return {0.05f, 0.05f, 0.06f, a}; }

Panel::Panel(Gfx& g, Text& t) : gfx(g), text(t), preview(g, t, true) { preview.open(); openedAt = Clock::t; for (size_t i = 0; i < presets().size(); i++) if (presetActive(presets()[i])) stripShow = int(i); }
void Panel::loseGpu() { preview.loseGpu(); thumbArt = -99; }

Hot& Panel::hot(const std::string& id, Rect r, bool on) {
    Hot& h = hots[id];
    h.r = r; h.on = on;
    const bool top = !fontOpen || id.rfind("font", 0) == 0;
    const bool inside = on && top && r.has(mx, my) && (grabbed.empty() || grabbed == id);
    h.over = inside; h.down = pressed && grabbed == id;
    h.hover.target = inside || h.down; h.press.target = h.down;
    h.hover.step(24, 0.9f); h.press.step(34, 0.6f);
    if (inside) wantsHand = true;
    return h;
}

std::string Panel::format(const Setting& s, float v) {
    char b[32];
    if (s.step < 1) snprintf(b, sizeof b, "%.1f", v); else snprintf(b, sizeof b, "%d", int(std::lround(v)));
    std::string r = b, u = s.unit;
    if (!u.empty()) r += (u == "%" ? "" : " ") + u;
    return r;
}
void Panel::changed(const Setting& s) {
    const std::string k = s.key;
    app.touchSettings();
    // Words on their own belong in the middle; beside the cover they go back to the singers' sides.
    if (k == "layout") { if (S.layout == 1 && S.lyricAlign == 0) S.lyricAlign = 2; else if (S.layout != 1 && S.lyricAlign == 2) S.lyricAlign = 0; preview.invalidate(); }
    if (k.rfind("lyric_", 0) == 0 || k == "line_gap" || k == "word_timing" || k == "font") preview.invalidate();
    if (k == "romanise" || k == "hindi" || k == "abjad" || k == "skip_credits") app.lyrics.reload();
    if (k == "align_words") app.lyrics.retimed();
    if (k.rfind("break_", 0) == 0) preview.showBreak();
    if (k == "backdrop" && S.backdrop > 1.5f && !Scene::hasDesktop()) if (auto shots = plat::snapshots(); !shots.empty()) Scene::setDesktop(shots[0].px, shots[0].w, shots[0].h);
    if (k == "opening" || k == "open_ms") preview.showWay(int(S.opening), false);
    if (k == "closing") preview.showWay(S.closing > 0.5f ? int(S.closing) - 1 : int(S.opening), true);
    if (k == "art_quality" || k == "art_online") app.art.recheck();
    if (k == "autostart") plat::setStartAtLogin(*s.value > 0.5f);
    if (k == "online" || std::string(s.group) == "Lyrics services") app.lyrics.refetch();
}

// Options that change a shape are shown as that shape, not described.
static bool pictured(const std::string& k) { return k == "layout" || k == "side" || k == "title_align" || k == "box" || k == "bar_style" || k == "lyric_align" || k == "backdrop" || k == "opening" || k == "closing" || k == "idle" || k == "break_style"; }

std::string Panel::helpFor(const Setting& s) const { return s.kind == Setting::HotkeyPick && !hotkeyNote.empty() ? hotkeyNote : std::string_view(s.key) == "update" ? updates::help() : s.help; }

float Panel::rowHeight(const Setting& s, float w) {
    const std::string h = helpFor(s);
    const float help = h.empty() ? 0 : 19 * float(text.wrap(h, st(14.5f, 430), w - (s.kind == Setting::Slider || s.kind == Setting::Choice ? 0 : 130)).size());
    if (s.kind == Setting::Slider) return 62 + (help > 0 ? help + 8 : 0);
    if (s.kind == Setting::Choice) return (pictured(s.key) ? s.options.size() > 4 ? 220 : 128 : 84) + (help > 0 ? help + 6 : 0);
    return 48 + help;
}

// The player's own progress bar, reused as every slider in the app.
void Panel::track(Rect r, float v, float mark, Hot& h, float a) {
    const float e = clampf(h.hover.x, 0, 1.3f), p = clampf(h.press.x, 0, 1.3f), th = 5 + 6 * e + 2 * p, cy = r.cy(), x = r.w * clampf(v, 0, 1);
    gfx.rect({r.x, cy - th / 2, r.w, th}, th / 2, white((0.15f + 0.05f * e) * a));
    if (mark > 0.001f && mark < 0.999f) { const float mx0 = r.x + r.w * mark; gfx.rect({mx0 - 1.5f, cy + 9, 3, 3}, 1.5f, white(0.40f * a * std::min(1.f, std::fabs(mark - v) * 30))); }
    const float w = std::max(th, x);
    if (e > 0.01f) gfx.softRect({r.x, cy - th / 2, w, th}, th / 2, 8, white(0.30f * e * a));
    gfx.rect({r.x, cy - th / 2, w, th}, th / 2, white(mixf(0.84f, 1, clampf(e, 0, 1)) * a));
    const float k = e;
    if (k > 0.02f) { const float kw = 5 + 3 * k, kh = th + 11 * std::min(1.f, k); const float kx = r.x + clampf(x, kw / 2, r.w - kw / 2); gfx.softRect({kx - kw / 2, cy - kh / 2 + 1, kw, kh}, kw / 2, 5, {0, 0, 0, 0.35f * a * std::min(1.f, k)}); gfx.rect({kx - kw / 2, cy - kh / 2, kw, kh}, kw / 2, white(a * std::min(1.f, k * 1.6f))); }
}

// Small drawings of each choice, in the same shapes the player uses.
void Panel::picture(const Setting& s, int o, Rect r, float a, float on) {
    const std::string k = s.key;
    const float cx = r.cx(), cy = r.cy(), hi = mixf(0.62f, 1, on) * a, lo = mixf(0.24f, 0.36f, on) * a;
    auto bar = [&](float x, float y, float w, float h, float al) { gfx.rect({x, y, w, h}, h / 2, white(al)); };
    auto lines = [&](float x, float y, float w, int align) { const float ws[] = {1, 0.66f, 0.84f}; for (int i = 0; i < 3; i++) { const float lw = w * ws[i]; bar(align == 1 ? x + (w - lw) / 2 : align == 2 ? x + w - lw : x, y + i * 9 - 11.5f, lw, 4, i == 1 ? hi : lo); } };
    if (k == "layout") {
        if (o != 1) { const float x = o == 0 ? cx - 32 : cx - 12; gfx.rect({x, cy - 18, 24, 24}, 4, white(hi)); gfx.rect({x - 3, cy + 10, 30, 9}, 3, white(lo)); }
        if (o == 0) lines(cx + 6, cy, 30, 0);
        if (o == 1) lines(cx - 26, cy, 52, 1);
    } else if (k == "side") {
        const float x = o ? cx + 10 : cx - 32;
        gfx.rect({x, cy - 18, 24, 24}, 4, white(hi)); gfx.rect({x - 3, cy + 10, 30, 9}, 3, white(lo)); lines(o ? cx - 34 : cx + 6, cy, 30, 0);
    } else if (k == "title_align") {
        const float x = o ? cx - 26 : cx - 17;
        bar(x, cy - 10, 34, 6, hi); bar(o ? cx - 26 : cx - 11, cy + 2, 22, 4, lo); bar(cx - 26, cy + 13, 52, 3, lo);
    } else if (k == "box") {
        const Rect b{cx - 30, cy - 15, 60, 30};
        if (o < 3) { gfx.rect(b, 9, white(o == 0 ? 0.10f * a : o == 1 ? 0.26f * a : 0)); if (o == 2) gfx.rect(b, 9, ink(0.75f * a)); if (o < 2) gfx.ring(b, 9, 1.5f, white((o ? 0.35f : 0.8f) * hi)); }
        bar(cx - 14, cy - 7, 28, 4, hi); bar(cx - 20, cy + 3, 40, 3, lo);
    } else if (k == "bar_style") {
        const float w = 58, x = cx - w / 2;
        if (o == 0) { bar(x, cy - 3, w, 6, lo); bar(x, cy - 3, w * 0.6f, 6, hi); }
        else if (o == 1) { bar(x + w * 0.62f, cy - 2.5f, w * 0.38f, 5, lo); gfx.push(ShWave, {x, cy - 13, w * 0.62f, 26}, white(hi), white(hi), {float(std::fmod(-Clock::t * 3.4, 2 * M_PI)), 4, 5}); if (on > 0.5f) Clock::moving = true; }
        else for (int i = 0; i < 7; i++) gfx.rect({x + i * 8.6f, cy - 6, 5.4f, 12}, 2.7f, white(i < 4 ? hi : lo));
    } else if (k == "lyric_align") {
        if (o == 0) { bar(cx - 28, cy - 11, 34, 4, hi); bar(cx - 28, cy - 2, 24, 4, lo); bar(cx - 2, cy + 7, 30, 4, hi); } else lines(cx - 26, cy, 52, o - 1);
    } else if (k == "backdrop") {
        const Rect b{cx - 30, cy - 18, 60, 36};
        const Vec4 c = accentOf(lastThumb());
        if (o == 0) { gfx.softRect({cx - 28, cy - 14, 26, 22}, 10, 12, {c.r, c.g, c.b, 0.9f * a}); gfx.softRect({cx + 2, cy - 6, 24, 20}, 10, 12, {c.b, c.r, c.g, 0.8f * a}); gfx.softRect({cx - 10, cy + 2, 24, 14}, 8, 10, {c.g, c.b, c.r, 0.7f * a}); }
        else if (o == 1) gfx.rect(b, 9, {c.r, c.g, c.b, mixf(0.6f, 0.95f, on) * a});
        else { gfx.rect({cx - 30, cy - 16, 34, 22}, 4, white(lo)); gfx.rect({cx - 12, cy - 6, 40, 24}, 4, white(lo)); gfx.ring(b, 9, 1.5f, white(hi)); }
    } else if (k == "opening" || k == "closing") {
        // Each loops its own transition while selected or under the pointer.
        const bool leaving = k == "closing";
        const int w = leaving ? o - 1 : o;
        const float t = on > 0.02f ? float(std::fmod(Clock::t, 2.2) / 2.2) : 0.34f, go = smooth(std::min(1.f, t * 1.7f)), e = leaving && on > 0.02f ? 1 - go : go;
        if (on > 0.02f) Clock::moving = true;
        const Rect b{cx - 30, cy - 18, 60, 36};
        gfx.rect(b, 8, white(0.10f * a));
        gfx.clip(b);
        if (w == 0) gfx.rect(b, 8, white(hi * e));
        else if (w == 1) { const float d = 96 * e; gfx.softRect({cx - 10 - d / 2, cy - 2 - d / 2, d, d}, d / 2, 12, white(hi)); }
        else if (w == 2) { for (int i = 0; i < 30; i++) { const float y = b.y + b.h * (1 - e * 1.1f) + std::sin(i * 0.34f + e * 6) * 4.5f * 4 * e * (1 - e); gfx.rect({b.x + i * 2, y, 2, b.y + b.h - y + 1}, 0, white(hi)); } }
        else if (w == 3) gfx.rect({cx - 30 * e, b.y, 60 * e, b.h}, 0, white(hi));
        else if (w == 4) { const float at[5][3] = {{-10, -2, 46}, {9, 7, 34}, {-22, 8, 30}, {17, -9, 40}, {1, -13, 28}}; for (auto& q : at) { const float d = q[2] * clampf(e * 1.5f - std::fabs(q[0]) * 0.012f, 0, 1.4f); gfx.rect({cx + q[0] - d / 2, cy + q[1] - d / 2, d, d}, d / 2, white(hi)); } }
        else if (w == 5) { const float d = 72 * e; gfx.rect({cx - d / 2, cy - d / 2, d, d}, d / 2, white(hi)); }
        else if (w == 6) for (int i = 0; i < 5; i++) { const float v = 12.2f * smooth(clampf(e * 1.7f - i * 0.14f, 0, 1)); gfx.rect({b.x + 6 + i * 12 - v / 2, b.y, v, b.h}, 0, white(hi)); }
        else if (leaving) { bar(cx - 13, cy - 6, 26, 4, hi); bar(cx - 13, cy + 3, 26, 4, hi); }
        else for (int i = 0; i < 3; i++) { const float d = 7; const float j = std::sin(float(Clock::t) * 3 + i * 2.1f) * 5 * on; gfx.rect({cx - 18 + i * 14.5f, cy - d / 2 + j, d, d}, d / 2, white(hi)); }
        gfx.unclip();
        gfx.clip({inspector.x, settingsRect.y, inspector.w, settingsRect.h});
    } else if (k == "break_style") {
        BreakLook b;
        b.kind = Break(o); b.em = o == int(Break::Line) ? 13 : o == int(Break::Bars) ? 22 : o == int(Break::Dots) || o == int(Break::Notes) ? 25 : 32;
        // Still at rest, alive when chosen or under the pointer.
        const float u = on > 0.1f ? float(std::fmod(Clock::t, 3.6) / 3.6) : 0.55f;
        b.t = on > 0.1f ? Clock::t : 0.4; b.progress = u; b.seconds = (1 - u) * 3.6f; b.alpha = hi; b.cy = cy;
        b.x = cx - (b.kind == Break::Countdown ? text.width("3", {b.em, 560, 30, 0, true}) : breakWidth(b.kind, b.em)) / 2;
        if (on > 0.1f) Clock::moving = true;
        if (b.kind == Break::None) bar(cx - 9, cy - 2, 18, 4, lo); else drawBreak(gfx, text, b);
    } else if (k == "idle") {
        if (o < 2) { const Style c = {30, o ? 260 : 700, 100, 0, true}; text.put("12:4", c, r.x, cy - text.height(c) / 2, white(o ? hi : hi * 0.7f), r.w, 0.5f); }
        else { const Vec4 c = accentOf(lastThumb()); gfx.softRect({cx - 24, cy - 12, 26, 22}, 10, 12, {c.r, c.g, c.b, 0.9f * a}); gfx.softRect({cx, cy - 6, 24, 20}, 10, 12, {c.b, c.r, c.g, 0.8f * a}); }
    }
}

void Panel::row(const Setting& s, Rect r, float a) {
    const std::string id = s.key;
    const Style label = st(16.5f, 520), help = st(14.5f, 430), val = st(15.5f, 520, true);
    const float lh = text.height(label);
    const bool fresh = Clock::t - openedAt < 0.05;
    const std::string note = helpFor(s);
    auto notes = [&](float y, float w) { if (!note.empty()) for (auto& t : text.wrap(note, help, w)) { text.put(t, help, r.x, y, white(0.52f * a), w); y += 19; } };
    if (s.kind == Setting::Slider) {
        Hot& h = hot(id, {r.x - 10, r.y + 4, r.w + 20, 52});
        Spring& v = values[id];
        const float want = (*s.value - s.lo) / (s.hi - s.lo), e = clampf(h.hover.x, 0, 1);
        if (fresh || !values.count(id)) v.snap(want);
        v.target = want; v.step(h.down ? 60 : 22, 0.9f);
        text.put(s.label, label, r.x, r.y + 7, white(mixf(0.86f, 1, e) * a), r.w - 90);
        text.put(format(s, *s.value), val, r.x, r.y + 8, white(mixf(0.62f, 1, e) * a), r.w, 1);
        track({r.x, r.y + 7 + lh + 4, r.w, 20}, v.x, (s.def - s.lo) / (s.hi - s.lo), h, a);
        notes(r.y + 56, r.w);
        return;
    }
    if (s.kind == Setting::Choice) {
        const int n = int(s.options.size()), sel = int(*s.value);
        text.put(s.label, label, r.x, r.y + 5, white(0.86f * a), r.w);
        const bool pics = pictured(id);
        const float y = r.y + 5 + lh + 7, hh = pics ? 84 : 40, gap = pics ? 8 : 0;
        const int cols = pics && n > 4 ? 4 : n;
        const float w = (r.w - gap * float(cols - 1)) / float(cols);
        Spring& p = values[id];
        if (fresh || (p.x == 0 && p.v == 0 && p.target == 0 && sel)) p.snap(float(sel));
        p.target = float(sel); p.step(22, 0.76f);
        Style o = st(pics ? 14.f : 15.f, 520);
        for (auto t : s.options) o = fitted(t, o, w - (pics ? 8 : 12));
        if (!pics) gfx.rect({r.x, y, r.w, hh}, 11, {0, 0, 0, 0.24f * a});
        if (!pics) gfx.rect({r.x + p.x * w + 3, y + 3, w - 6, hh - 6}, 8, white(0.95f * a));
        for (int i = 0; i < n; i++) {
            const Rect c{r.x + float(i % cols) * (w + gap), y + float(i / cols) * (hh + gap), w, hh};
            Hot& h = hot(id + "#" + std::to_string(i), c);
            const float on = clampf(1 - std::fabs(p.x - float(i)), 0, 1), e = clampf(h.hover.x, 0, 1);
            if (pics) {
                const Rect t = c.scaled(1 - 0.03f * h.press.x);
                gfx.rect(t, 12, white((0.05f + 0.05f * e) * a));
                picture(s, i, {t.x, t.y + 2, t.w, t.h - 26}, a, std::max(on, e * 0.6f));
                text.put(s.options[size_t(i)], o, c.x + 4, c.y + c.h - 25 + (14 - o.size) * 0.6f, white(mixf(0.56f + 0.2f * e, 1, on) * a), w - 8, 0.5f);
            } else text.put(s.options[size_t(i)], o, c.x + 6, c.cy() - text.height(o) / 2, fade(mixc(white(0.60f + 0.3f * e), ink(1), on), a), w - 12, 0.5f);
        }
        notes(y + float((n + cols - 1) / cols) * (hh + gap) + 6, r.w);
        if (pics) { // the frame slides to the choice
            Spring &fx = values[id + ".x"], &fy = values[id + ".y"];
            if (fresh || !values.count(id + ".seen")) { fx.snap(float(sel % cols)); fy.snap(float(sel / cols)); values[id + ".seen"]; }
            fx.target = float(sel % cols); fy.target = float(sel / cols); fx.step(22, 0.76f); fy.step(22, 0.85f);
            gfx.ring({r.x + fx.x * (w + gap), y + fy.x * (hh + gap), w, hh}, 12, 2, white(0.92f * a));
        }
        return;
    }
    const float lw = r.w - 130;
    text.put(s.label, label, r.x, note.empty() ? r.cy() - lh / 2 : r.y + 8, white(0.92f * a), lw);
    notes(r.y + 8 + lh, lw);
    const float mid = r.cy(), rx = r.x + r.w;
    if (s.kind == Setting::Toggle) {
        Hot& h = hot(id, {r.x - 10, r.y, r.w + 20, r.h});
        Spring& v = values[id];
        const bool on = *s.value > 0.5f;
        if (fresh || (v.x == 0 && v.target == 0 && v.v == 0 && on && pageIn.at() < 0.3f)) v.snap(on);
        v.target = on; v.step(24, 0.7f);
        const float w = 48, hh = 28, k = clampf(v.x, 0, 1), sq = 4 * clampf(h.press.x, 0, 1), d = 22;
        const Rect t{rx - w, mid - hh / 2, w, hh};
        gfx.rect(t, hh / 2, mixc(white((0.15f + 0.08f * clampf(h.hover.x, 0, 1)) * a), white(0.96f * a), k));
        const float kx = mixf(t.x + hh / 2, t.x + w - hh / 2, v.x);
        gfx.rect({kx - (d + sq) / 2 - sq * (k - 0.5f), mid - d / 2, d + sq, d}, d / 2, fade(mixc(white(0.92f), ink(1), k), a));
        return;
    }
    std::string value;
    if (s.kind == Setting::FontPick) value = S.font.empty() ? "Google Sans Flex" : S.font;
    else if (s.kind == Setting::HotkeyPick) value = record ? "Press the keys" : S.hotkey.empty() ? "None" : plat::comboLabel(S.hotkey);
    else if (id == "update") value = updates::label();
    else if (id == "releases") value = "Open";
    else if (id == "clear_cache") value = Clock::t - cleared < 2.5 ? "Cleared" : "Clear";
    else value = Clock::t - confirmReset < 3 ? "Press again" : "Reset";
    const Style o = st(15, 560);
    const bool font = s.kind == Setting::FontPick, lit = record && s.kind == Setting::HotkeyPick;
    const float w = std::min(r.w * 0.6f, text.width(value, o) + (font ? 50 : 32)), hh = 36;
    Spring& ww = values[id + ".w"];
    if (ww.x == 0) ww.snap(w);
    ww.target = w; ww.step(24, 0.8f);
    Hot& h = hot(id, {rx - w, mid - hh / 2, w, hh});
    const Rect b = Rect{rx - ww.x, mid - hh / 2, ww.x, hh}.scaled(1 - 0.03f * h.press.x);
    gfx.rect(b, 11, white((lit ? 0.96f : 0.12f + 0.12f * clampf(h.hover.x, 0, 1)) * a));
    text.put(value, o, b.x + 16, mid - text.height(o) / 2, fade(lit ? ink(1) : white(1), a), ww.x - (font ? 44 : 30));
    if (font) icon::draw(text, icon::Down, b.x + b.w - 19, mid + 1, 17, white(0.7f * a), 2.2f);
}

// Pages are lines of a song: the current one is lit, the rest wait.
void Panel::nav(float w) {
    const float in = intro.x;
    const Style mark = st(21, 700), big = {31, 560, 30, 40};
    text.put(kName, mark, 34, 28, white(0.95f * in));
    const auto& pages = settingPages();
    navY.target = float(page); navY.step(13, 0.95f);
    const float rh = std::min(56.f, (H - 210) / float(pages.size())), y0 = std::max(96.f, (H - rh * float(pages.size())) * 0.42f);
    for (size_t i = 0; i < pages.size(); i++) {
        const float d = float(i) - navY.x, on = smooth(1 - std::fabs(d)), stagger = clampf(in * 1.9f - float(i) * 0.10f, 0, 1);
        Hot& h = hot(std::string("nav:") + pages[i], {16, y0 + float(i) * rh, w - 20, rh});
        const float e = clampf(h.hover.x, 0, 1), a = mixf(0.36f + 0.36f * e, 1, on) * smooth(stagger);
        const float x = 34 + 7 * on + 4 * e * (1 - on) - (1 - stagger) * 26, base = y0 + float(i) * rh + (rh - text.height(big)) / 2 + text.ascent(big);
        const Shaped word = text.shape(pages[i], big);
        // The light sweeps through the letters as it does through a sung word.
        const float sweep = page == int(i) ? clampf((pageIn.at()) * 1.25f, 0, 1) : on;
        for (size_t g = 0; g < word.glyphs.size(); g++) {
            const float u = float(g) / float(word.glyphs.size()), lit = page == int(i) ? smooth((sweep * 1.4f - u) / 0.4f) : on;
            const float ga = mixf(mixf(0.36f + 0.36f * e, 0.36f, on), 1, std::max(lit * (page == int(i)), page == int(i) ? 0 : on * 0)) * smooth(stagger);
            const float wave = page == int(i) ? std::sin(float(M_PI) * clampf(sweep * 1.4f - u, 0, 1)) : 0;
            if (page == int(i) && wave > 0.01f) text.glyph(word.glyphs[g], big, x, base - wave * 1.6f, white(0.55f * wave * stagger), white(0.55f * wave * stagger), Glow);
            text.glyph(word.glyphs[g], big, x, base - wave * 1.6f, white(page == int(i) ? ga : a), white(page == int(i) ? ga : a));
        }
    }
    if (updates::ready()) { // one press, wherever in the settings
        const Style us = st(15, 560);
        Hot& u = hot("updatenow", {28, H - 128, w - 52, 34});
        text.put("Restart to update", us, 28, H - 111 - text.height(us) / 2, white((0.62f + 0.38f * clampf(u.hover.x, 0, 1)) * in), w - 52, 0.5f);
    }
    Hot& b = hot("open", {28, H - 84, w - 52, 52});
    const Rect r = b.r.scaled(1 + 0.02f * b.hover.x - 0.04f * b.press.x);
    if (b.hover.x > 0.01f) gfx.softRect(r.grow(-2), 15, 14, white(0.28f * clampf(b.hover.x, 0, 1) * in));
    gfx.rect(r, 15, white(0.96f * in));
    const Style os = st(17, 640), ks = st(14.5f, 560);
    const bool keys = !S.hotkey.empty() && hotkeyNote.empty() && text.width("Open player", os) + text.width(plat::comboLabel(S.hotkey), ks) + 48 < r.w; // narrow windows drop the shortcut
    text.put("Open player", os, r.x + (keys ? 18 : 0), r.cy() - text.height(os) / 2, ink(in), r.w, keys ? 0 : 0.5f);
    if (keys) text.put(plat::comboLabel(S.hotkey), ks, r.x, r.cy() - text.height(ks) / 2, ink(0.5f * in), r.w - 18, 1);
}

// Presets are pictures of the real thing, rendered once by the same engine.
void Panel::renderThumb(size_t i, int w, int h) {
    const Settings keep = S;
    const bool reduce = Clock::reduce, moving = Clock::moving;
    const float dt = Clock::dt;
    applyPreset(presets()[i]);
    Clock::reduce = true;
    gfx.beginTarget(thumbs[i].t, w, h);
    gfx.scale = float(w) / 1280.f; gfx.ox = gfx.oy = 0;
    {
        Scene tmp(gfx, text, true);
        tmp.adopt(preview, 4.35);
        tmp.open();
        tmp.draw(1280, 720); tmp.draw(1280, 720);
    }
    gfx.endTarget();
    S = keep; Clock::reduce = reduce; Clock::moving = moving; Clock::dt = dt;
}
// How many designs show at once, and how wide each is. Names stay readable in a narrow window.
static std::pair<float, float> stripTiles(float width) {
    const size_t n = presets().size();
    float seen = n < 6 ? 5 : n == 6 ? 6 : 6.5f;
    auto each = [&] { return (width - 14 * std::ceil(seen)) / (seen + 1); };
    while (seen > 2.5f && each() < 74) seen = std::ceil(seen) - 0.5f - (seen == std::floor(seen) ? 0 : 1);
    return {seen, each()};
}
Style Panel::fitted(std::string_view s, Style t, float width) {
    const float w = text.width(s, t);
    if (w > width) t.size = std::max(t.size * 0.74f, t.size * width / w);
    return t;
}
void Panel::presetStrip(Rect r) {
    const auto& ps = presets();
    // Six fit; beyond that half of the next one shows that there is more.
    const auto [seen, w] = stripTiles(r.w); const float gap = 14, h = w * 9 / 16;
    Style name = st(15, 560);
    for (auto& p : ps) name = fitted(p.own ? "" : p.name, name, w + 6);
    // Designs slide under a fixed place for making a new one.
    const Rect area{r.x, r.y, r.w - w - gap, h + 40};
    const float most = std::max(0.f, float(ps.size()) * (w + gap) - gap - area.w);
    if (stripShow >= 0) { const float x = float(stripShow) * (w + gap); stripTo = clampf(stripTo, x + w - area.w + (size_t(stripShow) + 1 < ps.size() ? 40 : 0), x); } // stays in view, also when the window changes size, until the strip is scrolled
    stripTo = clampf(stripTo, 0, most);
    stripX.target = stripTo; stripX.step(20, 1);
    for (auto& [k, v] : hots) if (k.rfind("preset", 0) == 0) v.on = false;
    const bool slides = most > 1;
    if (slides) gfx.clip({area.x - 7, area.y - 12, area.w + 14, area.h + 20});
    for (size_t i = 0; i < ps.size(); i++) {
        const std::string n = std::to_string(i);
        const float in = clampf(intro.x * 2.0f - 0.5f - float(i) * 0.10f, 0, 1), x = r.x + float(i) * (w + gap) - stripX.x;
        const float x0 = std::max(x, area.x), x1 = std::min(x + w, area.x + area.w);
        if (x1 - x0 < 1) continue;
        Hot& b = hot("preset:" + n, {x0, r.y, x1 - x0, h + 30});
        Spring& v = values["p." + ps[i].name];
        v.target = presetActive(ps[i]); v.step(20, 0.85f);
        const float on = clampf(v.x, 0, 1), e = clampf(b.hover.x, 0, 1.2f);
        const Rect t = Rect{x, r.y + (1 - smooth(in)) * 18, w, h}.scaled(1 + 0.045f * e - 0.04f * b.press.x);
        gfx.softRect({t.x + 3, t.y + 6 + 4 * e, t.w - 6, t.h}, 11, 11 + 6 * e, {0, 0, 0, (0.26f + 0.16f * e) * in});
        if (i < thumbs.size() && thumbs[i].t.tex) gfx.image(t, 11, thumbs[i].t.tex, in); else gfx.rect(t, 11, white(0.08f * in));
        if (on > 0.01f) gfx.ring(t.grow(4 * on), 14, 2.5f, white(0.95f * on * in));
        const float ty = r.y + h + 11;
        const bool asking = dropping == int(i) && Clock::t - dropAt < 3;
        if (renaming == int(i)) {
            const Rect box{x, ty - 4, w, 28};
            gfx.rect(box, 8, white(0.16f));
            const float tw = std::min(w - 14, text.width(draft, name));
            if (draftFresh) gfx.rect({x + w / 2 - tw / 2 - 2, ty - 1, tw + 4, 22}, 4, white(0.28f));
            text.put(draft, name, x + 7, ty, white(1), w - 14, 0.5f);
            if (!draftFresh && std::fmod(Clock::t, 1.0) < 0.55) gfx.rect({x + w / 2 + tw / 2 + 1, ty, 2, 19}, 1, white(1));
            Clock::moving = true;
        } else text.put(asking ? "Delete?" : ps[i].name, name, x, ty, white(mixf(0.60f + 0.25f * clampf(e, 0, 1), 1, on) * in), w, 0.5f);
        if (!ps[i].own) continue;
        if (on > 0.5f && renaming != int(i)) if (Hot& nb = hot("presetname:" + n, {x0, r.y + h + 4, x1 - x0, 28}); nb.over) wantsText = true;
        const float show = std::max(on, clampf(e, 0, 1)) * in;
        if (show > 0.02f && x1 > x + w - 8) {
            Hot& d = hot("presetoff:" + n, {x + w - 30, r.y, 30, 30});
            const float de = clampf(d.hover.x, 0, 1), cx = x + w - 16, cy = r.y + 16;
            gfx.rect({cx - 11, cy - 11, 22, 22}, 11, asking ? Vec4{0.86f, 0.16f, 0.18f, show} : Vec4{0, 0, 0, (0.5f + 0.3f * de) * show});
            icon::draw(text, icon::Close, cx, cy, 13, white((0.8f + 0.2f * de) * show), 2.6f);
        }
    }
    if (slides) gfx.unclip();
    const float in = clampf(intro.x * 2.0f - 1.0f, 0, 1);
    Hot& b = hot("newdesign", {r.x + r.w - w, r.y, w, h + 30});
    const float e = clampf(b.hover.x, 0, 1.2f);
    const Rect t = Rect{b.r.x, r.y + (1 - smooth(in)) * 18, w, h}.scaled(1 + 0.045f * e - 0.04f * b.press.x);
    gfx.rect(t, 11, white((0.10f + 0.07f * clampf(e, 0, 1)) * in));
    icon::draw(text, icon::Plus, t.cx(), t.cy(), 26, white((0.8f + 0.2f * clampf(e, 0, 1)) * in), 2.2f);
    const Style own = fitted("Create custom", st(15, 560), slides ? w : w + 14);
    text.put("Create custom", own, b.r.x - (slides ? 0 : 7), r.y + h + 11 + (name.size - own.size) * 0.6f, white((0.60f + 0.35f * clampf(e, 0, 1)) * in), slides ? w : w + 14, 0.5f);
}
void Panel::endRename(bool keep) {
    if (renaming >= 0 && keep) { renameDesign(size_t(renaming), draft); app.touchSettings(); }
    renaming = -1; draft.clear();
}

void Panel::draw(float w, float h) {
    W = w; H = h;
    wantsHand = wantsText = false;
    intro.target = 1; intro.step(7, 1);
    const auto& pages = settingPages();
    const std::string name = pages[size_t(page)];
    const float navW = 214, iw = clampf(W * 0.31f, 350, 440), cw = W - navW - iw;
    inspector = {W - iw, 0, iw, H};
    const float stripW = cw - 56, stripH = stripTiles(stripW).second * 9 / 16 + 34;
    const float pw = std::floor(std::min(cw - 56, (H - stripH - 110) * 16 / 9)), ph = std::floor(pw * 9 / 16);
    const float px = navW + (cw - pw) / 2, py = std::floor((H - ph - stripH - 34) / 2);
    previewRect = {px, py, pw, ph};
    preview.showIdle = name == "Idle";
    // No song, or one without words: a sample keeps every option visible.
    preview.setDemo(name != "Idle" && (app.idle() || (app.lyrics.lines.empty() && !app.lyrics.loading)));
    const int tw = std::max(16, int(std::lround(pw * gfx.scale))), th = std::max(16, int(std::lround(ph * gfx.scale)));
    gfx.beginTarget(target, tw, th);
    gfx.scale = float(tw) / 1920.f; gfx.ox = gfx.oy = 0;
    if (previewRect.has(mx, my) && !fontOpen && (grabbed.empty() || grabbed == "preview")) preview.move((mx - px) / pw * 1920, (my - py) / ph * 1080);
    else if (grabbed != "preview") preview.leave();
    preview.draw(1920, 1080);
    gfx.endTarget();
    if (keepDesign()) for (size_t i = 0; i < std::min(thumbs.size(), presets().size()); i++) if (presetActive(presets()[i])) { thumbs[i].stale = true; thumbWait = Clock::t + 0.5; }
    // Preset pictures refresh one per frame once the colours have settled.
    thumbs.resize(presets().size());
    if (thumbArt != app.art.revision || thumbTrack != app.trackRevision) { thumbArt = app.art.revision; thumbTrack = app.trackRevision; thumbWait = Clock::t + (thumbs[0].t.tex ? 1.6 : 0.12); for (auto& t : thumbs) t.stale = true; }
    if (Clock::t > thumbWait) for (size_t i = 0; i < thumbs.size(); i++) if (thumbs[i].stale) { const float ow = stripTiles(stripW).second * gfx.scale * 1.05f; renderThumb(i, int(ow), int(ow * 9 / 16)); thumbs[i].stale = false; Clock::moving = true; break; }

    // The room around the player is lit by the same music.
    FluidLook room; room.vignette = 0.45f; room.alpha = 1;
    preview.fluidAgain(W, H);
    gfx.present(room);
    gfx.rect({0, 0, W, H}, 0, {0.02f, 0.02f, 0.028f, 0.56f});
    gfx.rect(inspector, 0, {0.02f, 0.02f, 0.028f, 0.42f});

    const float in = smooth(intro.x);
    const Rect show = previewRect.scaled(0.95f + 0.05f * in);
    gfx.softRect({show.x + 10, show.y + 22, show.w - 20, show.h}, 20, 34, {0, 0, 0, 0.42f * in});
    gfx.image(show, 18, target.tex, in);
    if (preview.wantsHand && previewRect.has(mx, my)) wantsHand = true;
    presetStrip({navW + 28, py + ph + 34, stripW, stripH});
    nav(navW);

    const float a = pageIn.at(), pad = 26, x0 = inspector.x + pad, rw = iw - 2 * pad, top = 80;
    settingsRect = {inspector.x, top, iw, H - top};
    view = H - top;
    scrollS.step(24, 1);
    const float sy = scrollS.x;
    const Style gs = st(20, 660);
    const std::string want = lower(trim(query));
    auto found = [&](const Setting& s) {
        std::string all = lower(std::string(s.label) + " " + s.page + " " + s.group + " " + s.help);
        for (auto o : s.options) all += " " + lower(o);
        for (size_t i = 0; i < want.size();) { size_t e = want.find(' ', i); if (e == want.npos) e = want.size(); if (e > i && !contains(all, want.substr(i, e - i))) return false; i = e + 1; }
        return true;
    };
    std::vector<const Setting*> rows;
    for (auto& s : settingTable()) if (settingApplies(s) && (want.empty() ? name == s.page : found(s))) rows.push_back(&s);
    for (auto& [k, v] : hots) if (k.rfind("nav:", 0) && k.rfind("preset", 0) && k != "open" && k != "newdesign" && k.rfind("font:", 0) && k != "scrollbar") v.on = false;
    gfx.clip(settingsRect);
    float y = top + 8 - sy;
    std::string section; int index = 0;
    auto edge = [&](float ty) { return clampf((ty - top + 34) / 40, 0, 1) * clampf((H - ty) / 60, 0, 1); };
    auto arrive = [&] { return smooth(clampf(a * 2.1f - 0.07f * float(index), 0, 1)) * in; };
    // The rarely needed half of a group folds away behind one line.
    auto moreRow = [&](const std::string& id, bool open) {
        const float ga = arrive(), off = (1 - ga) * 20, m = y + 22;
        if (y < H && y + 44 > top) {
            Hot& b = hot(id, {x0 - 10, std::max(y, top), rw + 20, std::min(y + 44, H) - std::max(y, top)});
            const float e = clampf(b.hover.x, 0, 1), k = ga * edge(m);
            const Style ms = st(15.5f, 540);
            gfx.rect(Rect{x0 + off, y + 3, rw, 38}.scaled(1 - 0.015f * b.press.x), 11, white((0.07f + 0.06f * e) * k));
            text.put(open ? "Fewer options" : "More options", ms, x0 + off + 14, m - text.height(ms) / 2, white(mixf(0.78f, 1, e) * k), rw - 60);
            icon::draw(text, open ? icon::Minus : icon::Plus, x0 + off + rw - 20, m, 17, white(mixf(0.7f, 1, e) * k), 2.2f);
        }
        y += 48; index++;
    };
    for (size_t i = 0; i < rows.size(); i++) {
        const Setting& s = *rows[i];
        const std::string here = want.empty() ? s.group : std::string(s.page) + ", " + lower(s.group), fold = std::string("more:") + s.page + "/" + s.group;
        if (section != here) {
            if (!section.empty()) y += 22;
            section = here;
            const float ga = arrive(), off = (1 - ga) * 20;
            text.put(section, gs, x0 + off, y, white(ga * edge(y)), rw - 60);
            if (i == 0 && want.empty()) {
                Hot& b = hot("resetpage", {x0 + rw - 56, y - 4, 64, 32}, y > top - 10);
                const Style rs = st(15, 520);
                text.put("Reset", rs, x0, y + 3, white((0.46f + 0.5f * clampf(b.hover.x, 0, 1)) * ga * edge(y)), rw, 1);
            }
            y += 38;
        }
        float k = 1;
        if (s.more && want.empty()) {
            Spring& f = values[fold];
            f.target = unfolded.count(fold) > 0;
            if (i == 0 || !rows[i - 1]->more || std::string(rows[i - 1]->group) != s.group) f.step(18, 1);
            k = clampf(f.x, 0, 1);
        }
        const float ga = arrive() * clampf(k * 2 - 1, 0, 1), off = (1 - arrive()) * 20, rh = rowHeight(s, rw);
        if (k > 0.5f && y < H + 10 && y + rh > top - 10) row(s, {x0 + off, y - (1 - k) * 14, rw, rh}, ga * edge(y + rh * 0.5f));
        y += (rh + (s.kind == Setting::Choice ? 10 : 2)) * k;
        if (k > 0.5f) index++;
        const bool last = i + 1 == rows.size() || std::string(rows[i + 1]->group) != s.group || std::string(rows[i + 1]->page) != s.page;
        if (last && want.empty()) { bool any = false; for (auto* o : rows) any |= o->more && std::string(o->group) == s.group; if (any) moreRow(fold, unfolded.count(fold) > 0); }
    }
    if (rows.empty()) text.put("Nothing found", st(16.5f, 520), x0, y + 8, white(0.6f * in), rw);
    content = y - top + sy + 26;
    gfx.unclip();
    // Search reaches every option, whichever page it is on. Typing anywhere starts it.
    {
        const Rect box{x0, 24, rw, 42};
        Hot& b = hot("search", box);
        const float e = clampf(b.hover.x, 0, 1);
        if (b.over) wantsText = true;
        gfx.rect(box, 13, white((searching ? 0.15f : 0.085f + 0.04f * e) * in));
        icon::draw(text, icon::Search, box.x + 21, box.cy(), 18, white(0.7f * in), 2.1f);
        const Style q = st(16, 480);
        const float tw = text.put(query.empty() ? "Search settings" : query, q, box.x + 40, box.cy() - text.height(q) / 2, white((query.empty() ? 0.55f : 1) * in), box.w - 84);
        if (searching && std::fmod(Clock::t, 1.0) < 0.55) gfx.rect({box.x + 41 + (query.empty() ? 0 : tw), box.cy() - 10, 2, 20}, 1, white(in));
        if (searching) Clock::moving = true;
        if (!query.empty()) { Hot& c = hot("searchoff", {box.x + box.w - 40, box.y, 40, box.h}); icon::draw(text, icon::Close, box.x + box.w - 21, box.cy(), 15, white(mixf(0.6f, 1, clampf(c.hover.x, 0, 1)) * in), 2.2f); }
    }
    const float maxS = std::max(0.f, content - view);
    scroll = clampf(scroll, 0, maxS); scrollS.target = scroll;
    if (maxS > 1) {
        Hot& b = hot("scrollbar", {W - 14, top, 14, view});
        const float bh = std::max(44.f, view * view / content), ty = top + 6 + (view - 12 - bh) * clampf(sy / maxS, 0, 1), bw = 3 + 4 * clampf(b.hover.x, 0, 1);
        gfx.rect({W - 5 - bw, ty, bw, bh}, bw / 2, white(0.18f + 0.3f * clampf(b.hover.x, 0, 1)));
    }
    fontList();
}

void Panel::fontList() {
    fontA.target = fontOpen; fontA.step(fontOpen ? 22 : 32, fontOpen ? 0.78f : 1);
    if (fontA.x < 0.01f) return;
    if (fonts.empty()) fonts = Text::families();
    const float a = clampf(fontA.x, 0, 1), w = 380, h = std::min(460.f, H - 48);
    fontRect = {W - w - 40, (H - h) / 2 + (1 - fontA.x) * 24, w, h};
    gfx.rect({0, 0, W, H}, 0, {0, 0, 0, 0.45f * a});
    gfx.softRect({fontRect.x, fontRect.y + 10, w, h}, 20, 30, {0, 0, 0, 0.4f * a});
    gfx.rect(fontRect, 20, {0.085f, 0.085f, 0.10f, a});
    const Rect box{fontRect.x + 16, fontRect.y + 16, w - 32, 44};
    gfx.rect(box, 12, white(0.08f * a));
    icon::draw(text, icon::Search, box.x + 24, box.cy(), 19, white(0.7f * a), 2);
    const Style in = st(16, 480);
    const float tw = text.put(fontFilter.empty() ? "Type to find a typeface" : fontFilter, in, box.x + 44, box.cy() - text.height(in) / 2, white((fontFilter.empty() ? 0.6f : 1) * a), box.w - 60);
    if (!fontFilter.empty() && std::fmod(Clock::t, 1.0) < 0.55) gfx.rect({box.x + 46 + tw, box.cy() - 10, 2, 20}, 1, white(a));
    wantsText = fontOpen;
    std::vector<std::string> list;
    if (fontFilter.empty()) list.push_back("");
    for (auto& f : fonts) if (contains(lower(f), lower(fontFilter))) list.push_back(f);
    const float top = box.y + 54, vh = fontRect.y + h - 12 - top, rh = 44;
    fontScroll = clampf(fontScroll, 0, std::max(0.f, list.size() * rh - vh));
    gfx.clip({fontRect.x, top, w, vh});
    for (auto& [k, v] : hots) if (k.rfind("font:", 0) == 0) v.on = false;
    for (size_t i = 0; i < list.size(); i++) {
        const Rect r{fontRect.x + 12, top + i * rh - fontScroll, w - 24, rh};
        if (r.y > top + vh || r.y + rh < top) continue;
        const float y0 = std::max(r.y, top), y1 = std::min(r.y + rh, top + vh);
        Hot& b = hot("font:" + list[i], {r.x, y0, r.w, y1 - y0}, fontOpen);
        const bool on = list[i] == S.font;
        gfx.rect({r.x, r.y + 1, r.w, rh - 2}, 11, white((on ? 0.95f : 0.09f * clampf(b.hover.x, 0, 1)) * a));
        text.put(list[i].empty() ? "Google Sans Flex, built in" : list[i], in, r.x + 16, r.cy() - text.height(in) / 2, fade(on ? ink(1) : white(0.95f), a), r.w - 32);
    }
    gfx.unclip();
}

void Panel::go(const std::string& p) {
    const auto& pages = settingPages();
    for (size_t i = 0; i < pages.size(); i++) if (p == pages[i] && int(i) != page) { page = int(i); scroll = 0; scrollS.snap(0); pageIn.set(0); pageIn.go(1, 720, Ease::OutCubic); hots.erase("resetpage"); for (auto& s : settingTable()) { std::erase_if(hots, [&](auto& kv) { return kv.first.rfind(s.key, 0) == 0; }); } }
}

void Panel::move(float x, float y) {
    mx = x; my = y;
    if (dragging) {
        const Setting& s = *dragging;
        const float u = clampf((x - grabRect.x - 10) / (grabRect.w - 20), 0, 1), v = std::round((s.lo + u * (s.hi - s.lo)) / s.step) * s.step;
        float next = clampf(v, s.lo, s.hi);
        if (std::fabs(next - s.def) < (s.hi - s.lo) * 0.012f) next = s.def; // settles on the default
        if (next != *s.value) { *s.value = next; changed(s); }
    }
    if (grabbed == "scrollbar") { const float th = std::max(40.f, view * view / content); scroll = (y - settingsRect.y - th / 2) / std::max(1.f, view - 12 - th) * (content - view); scrollS.snap(clampf(scroll, 0, std::max(0.f, content - view))); }
}
void Panel::button(bool down, int clicks) {
    if (down) {
        pressed = true; grabbed.clear(); dragging = nullptr;
        endRename(true);
        searching = false;
        if (fontOpen && !fontRect.has(mx, my)) { fontOpen = false; return; }
        if (!fontOpen && previewRect.has(mx, my)) { grabbed = "preview"; preview.button(true); return; }
        for (auto& [id, h] : hots) {
            if (!h.on || !h.r.has(mx, my) || (fontOpen && id.rfind("font:", 0) != 0)) continue;
            const bool below = id.rfind("nav:", 0) && id.rfind("preset", 0) && id != "newdesign" && id.rfind("search", 0) && id != "open" && id.rfind("font:", 0);
            if (below && !settingsRect.has(mx, my)) continue;
            grabbed = id;
            if (id == "scrollbar") break;
        }
        if (record && grabbed != "hotkey") record = false;
        for (auto& s : settingTable()) if (s.kind == Setting::Slider && grabbed == s.key) {
            if (clicks == 2) { *s.value = s.def; changed(s); } // double click restores the default
            else { dragging = &s; grabRect = hots[grabbed].r; move(mx, my); }
        }
        if (grabbed == "scrollbar") move(mx, my);
        return;
    }
    pressed = false;
    const std::string id = grabbed;
    grabbed.clear(); dragging = nullptr;
    if (id == "preview") { preview.button(false); return; }
    if (!id.empty() && hots.count(id) && hots[id].r.has(mx, my)) act(id);
}
void Panel::act(const std::string& id) {
    if (id == "open") { if (openPlayer) openPlayer(); return; }
    if (id == "updatenow") { updates::act(); return; }
    if (id == "resetpage") { resetPage(settingPages()[size_t(page)]); preview.invalidate(); app.touchSettings(); return; }
    if (id == "search") { searching = true; return; }
    if (id == "searchoff") { query.clear(); scroll = 0; return; }
    if (id.rfind("more:", 0) == 0) { if (!unfolded.erase(id)) unfolded.insert(id); return; }
    if (id.rfind("nav:", 0) == 0) { if (!query.empty()) { query.clear(); scroll = 0; scrollS.snap(0); } return go(id.substr(4)); }
    if (id.rfind("font:", 0) == 0) { S.font = id.substr(5); fontOpen = false; preview.invalidate(); app.touchSettings(); return; }
    if (id == "newdesign") {
        const size_t i = createDesign();
        stripShow = int(i); renaming = int(i); draft = presets()[i].name; draftFresh = true;
        thumbs.resize(presets().size()); thumbs[i].stale = true; thumbWait = Clock::t;
        app.touchSettings(); return;
    }
    if (id.rfind("preset", 0) == 0) {
        const size_t i = size_t(atoi(id.c_str() + id.find(':') + 1));
        if (i >= presets().size()) return;
        if (id.rfind("presetname:", 0) == 0) { renaming = int(i); draft = presets()[i].name; draftFresh = true; return; }
        if (id.rfind("presetoff:", 0) == 0) {
            if (dropping != int(i) || Clock::t - dropAt > 3) { dropping = int(i); dropAt = Clock::t; return; }
            removeDesign(i); dropping = stripShow = -1;
            if (i < thumbs.size()) { gfx.drop(thumbs[i].t); thumbs.erase(thumbs.begin() + long(i)); }
            app.touchSettings(); return;
        }
        keepDesign();
        applyPreset(presets()[i]); stripShow = int(i);
        preview.invalidate(); app.touchSettings(); return;
    }
    const size_t hash = id.find('#');
    for (auto& s : settingTable()) {
        if (id.substr(0, hash) != s.key) continue;
        switch (s.kind) {
        case Setting::Toggle: *s.value = *s.value > 0.5f ? 0 : 1; changed(s); break;
        case Setting::Choice: if (hash != id.npos) { *s.value = float(atoi(id.c_str() + hash + 1)); changed(s); } break;
        case Setting::FontPick: fontOpen = true; fontFilter.clear(); fontScroll = 0; break;
        case Setting::HotkeyPick: record = !record; break;
        case Setting::Action:
            if (id == "update") updates::act();
            else if (id == "releases") openUrl("https://github.com/YashMahawa/utage/releases");
            else if (id == "clear_cache") { trimCache(true); cleared = Clock::t; }
            else if (Clock::t - confirmReset < 3) { resetPage(""); preview.invalidate(); app.touchSettings(); confirmReset = -9; }
            else confirmReset = Clock::t;
            break;
        default: break;
        }
    }
}
void Panel::wheel(float dy) {
    if (fontOpen) { fontScroll -= dy * 60; return; }
    if (mx < inspector.x && my > previewRect.y + previewRect.h) { stripShow = -1; stripTo -= dy * 90; return; }
    if (previewRect.has(mx, my)) { preview.wheel(0, dy); return; }
    scroll = clampf(scroll - dy * 70, 0, std::max(0.f, content - view));
}
void Panel::typed(const char* t) {
    if (renaming >= 0) { if (draftFresh) draft.clear(); draftFresh = false; if (draft.size() < 32) draft += t; return; }
    if (fontOpen) { fontFilter += t; fontScroll = 0; return; }
    if (record || (!searching && *t == ' ')) return;
    searching = true; query += t; scroll = 0; scrollS.snap(0);
}
bool Panel::key(int k, bool ctrl, bool alt, bool shift, bool super, const char* name) {
    if (renaming >= 0) {
        if (k == SDLK_ESCAPE) endRename(false);
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_TAB) endRename(true);
        else if (k == SDLK_BACKSPACE) { if (draftFresh) draft.clear(); draftFresh = false; while (!draft.empty() && (draft.back() & 0xC0) == 0x80) draft.pop_back(); if (!draft.empty()) draft.pop_back(); }
        return true;
    }
    if (record) {
        if (k == SDLK_ESCAPE) { record = false; return true; }
        if (k == SDLK_BACKSPACE || k == SDLK_DELETE) { S.hotkey.clear(); record = false; app.touchSettings(); if (hotkeyChanged) hotkeyChanged(); return true; }
        if (k == SDLK_LCTRL || k == SDLK_RCTRL || k == SDLK_LALT || k == SDLK_RALT || k == SDLK_LSHIFT || k == SDLK_RSHIFT || k == SDLK_LGUI || k == SDLK_RGUI || !*name) return true;
        const bool fn = k >= int(SDLK_F1) && k <= int(SDLK_F12);
        if (!ctrl && !alt && !super && !fn) return true; // a bare letter would swallow typing everywhere
        S.hotkey = std::string(ctrl ? "Ctrl+" : "") + (super ? "Super+" : "") + (alt ? "Alt+" : "") + (shift ? "Shift+" : "") + name;
        record = false; app.touchSettings();
        if (hotkeyChanged) hotkeyChanged();
        return true;
    }
    if (fontOpen) {
        if (k == SDLK_ESCAPE) fontOpen = false;
        else if (k == SDLK_BACKSPACE && !fontFilter.empty()) { while (!fontFilter.empty() && (fontFilter.back() & 0xC0) == 0x80) fontFilter.pop_back(); if (!fontFilter.empty()) fontFilter.pop_back(); }
        return true;
    }
    if (k == SDLK_F && (ctrl || super)) { searching = true; return true; }
    if (searching || !query.empty()) {
        if (k == SDLK_ESCAPE) { query.clear(); searching = false; scroll = 0; return true; }
        if (searching && k == SDLK_BACKSPACE) { while (!query.empty() && (query.back() & 0xC0) == 0x80) query.pop_back(); if (!query.empty()) query.pop_back(); scroll = 0; return true; }
        if (searching && k == SDLK_RETURN) { searching = false; return true; }
        if (searching && k == SDLK_SPACE) return true;
    }
    const auto& pages = settingPages();
    if (k == SDLK_DOWN || (k == SDLK_TAB && !shift)) { go(pages[size_t(page + 1) % pages.size()]); return true; }
    if (k == SDLK_UP || k == SDLK_TAB) { go(pages[(size_t(page) + pages.size() - 1) % pages.size()]); return true; }
    if (k == SDLK_RETURN) { if (openPlayer) openPlayer(); return true; }
    if (k == SDLK_SPACE) { app.toggle(); return true; }
    #ifdef __APPLE__
    if (k == SDLK_Q && super) return true; // quits, through the menu
#endif
    if ((k == SDLK_W || k == SDLK_Q) && (ctrl || super)) { if (close) close(); return true; }
    return false;
}
