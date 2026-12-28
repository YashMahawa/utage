#include "lyricview.hpp"
#include "breaks.hpp"
#include "settings.hpp"
#include <fribidi.h>

constexpr double kFront = 0.26;     // seconds for a letter's edge to light up
constexpr double kDotsLeave = 0.85; // seconds before the next line

static bool cjk(char32_t c) { return (c >= 0x3040 && c <= 0x30ff) || (c >= 0x3400 && c <= 0x9fff) || (c >= 0xf900 && c <= 0xfaff) || (c >= 0xff00 && c <= 0xffef); }
static bool closing(char32_t c) { return std::u32string_view(U"、。，．）」』】〉》！？：；…ー々ぁぃぅぇぉっゃゅょァィゥェォッャュョ,.!?:;)").find(c) != std::u32string_view::npos; }
static int direction(const std::string& s, int fallback) {
    for (char32_t c : toU32(s)) { const auto t = fribidi_get_bidi_type(c); if (FRIBIDI_IS_STRONG(t)) return FRIBIDI_IS_RTL(t) ? 1 : 0; }
    return fallback;
}

void LyricView::setLines(const Lines& l) {
    lines = l;
    boxes.assign(lines.size(), {});
    laid = 0; fresh = true; stale = false;
    current = interlude = hovered = pinned = -1; browsing = false;
    appear.set(0);
}

// Shared pace: short gaps are absorbed and neighbouring words meet at a common
// speed, so the highlight never stops and starts. Real pauses still rest.
static void computeFlow(std::vector<Syllable>& in, std::vector<std::array<double, 3>>& out, Text& text, const Style& st) {
    struct F { double w, t, d, eff, speed; bool pause; };
    std::vector<F> f;
    // Services often give a syllable, or a whole word, almost no time and leave the
    // rest silent. How long it should take comes from the pace of its own line.
    std::vector<double> rates, need(in.size());
    for (size_t i = 0; i < in.size(); i++) {
        need[i] = std::max(1.0, double(text.width(rtrim(in[i].text), st)));
        if (i + 1 < in.size() && in[i + 1].time - in[i].time > 0.02) rates.push_back(need[i] / (in[i + 1].time - in[i].time));
    }
    std::sort(rates.begin(), rates.end());
    const double pace = rates.empty() ? 0 : rates[rates.size() / 2];
    for (auto& v : need) v = pace > 0 ? std::min(0.5, v / pace) : 0;
    for (size_t i = 0; i + 1 < in.size(); i++) {
        const std::string &a = in[i].text, &b = in[i + 1].text;
        if (a.empty() || b.empty() || a.back() == ' ' || b.front() == ' ') continue; // only inside one word
        const double have = in[i + 1].time - in[i].time, lack = std::min(0.22, need[i] * 0.85) - have;
        if (lack <= 0.01) continue;
        const double take = std::min(lack, in[i + 1].dur * 0.45);
        in[i + 1].time += take; in[i + 1].dur -= take; in[i].dur = in[i + 1].time - in[i].time;
    }
    for (auto& s : in) f.push_back({std::max(1.0, double(text.width(rtrim(s.text), st))), s.time, std::max(0.05, s.dur), 0, 0, false});
    const size_t n = f.size();
    for (size_t i = 0; i < n; i++) {
        const double gap = i + 1 < n ? f[i + 1].t - (f[i].t + f[i].d) : 0;
        f[i].pause = i + 1 == n || gap >= 0.35;
        f[i].eff = i + 1 < n && gap > 0 && gap < 0.35 ? f[i].d + gap : i + 1 < n && gap < 0 ? std::max(0.05, std::min(f[i].d, f[i + 1].t - f[i].t)) : f[i].d;
        // Never a flash: a word followed by silence still takes its natural time.
        if (gap >= 0.35 || i + 1 == n) f[i].eff = std::max(f[i].eff, i + 1 == n ? need[i] * 0.8 : std::min(need[i], f[i].d + gap * 0.8));
        f[i].speed = f[i].w / f[i].eff;
    }
    auto lim = [](double v) { return std::clamp(v, 0.15, 2.6); };
    out.resize(n);
    for (size_t i = 0; i < n; i++) {
        const double m0 = !i ? 0.8 : f[i - 1].pause ? 0.75 : lim(std::sqrt(f[i - 1].speed * f[i].speed) * f[i].eff / f[i].w);
        const double m1 = f[i].pause ? 0.55 : lim(std::sqrt(f[i].speed * f[i + 1].speed) * f[i].eff / f[i].w);
        out[i] = {f[i].eff, m0, m1};
    }
}

LyricView::Block LyricView::build(const std::string& s, const std::vector<Syllable>& sylIn, const Style& st, float maxW, int align, bool end) {
    Block b;
    std::vector<Syllable> syl;
    for (auto& x : sylIn) if (!x.text.empty()) syl.push_back(x);
    b.timed = !syl.empty();
    std::vector<std::array<double, 3>> flow;
    if (b.timed) computeFlow(syl, flow, text, st);
    // Group pieces into units that may not be broken across rows.
    struct Unit { std::string str; std::vector<size_t> parts; };
    std::vector<Unit> units;
    auto add = [&](const std::string& piece, int part) {
        bool join = false;
        if (!units.empty()) {
            const auto prev = toU32(units.back().str), next = toU32(piece);
            const char32_t a = prev.back(), z = next.front();
            join = a != ' ' && z != ' ' && ((!cjk(a) && !cjk(z)) || closing(z) || a == U'「' || a == U'（' || a == U'『');
            if (z == ' ' && piece.size() == 1) join = true;
            // Long chains may break after a slash or a hyphen, or they would run off the screen.
            else if (join && (a == '/' || a == '-') && text.width(units.back().str + piece, st) > maxW * 0.5f) join = false;
        }
        if (!join) units.push_back({});
        units.back().str += piece;
        if (part >= 0) units.back().parts.push_back(size_t(part));
    };
    if (b.timed) for (size_t i = 0; i < syl.size(); i++) add(syl[i].text, int(i));
    else {
        std::string piece;
        for (char32_t c : toU32(s.empty() ? "♪" : s)) {
            if (cjk(c)) { if (!piece.empty()) add(piece, -1); piece.clear(); std::string one; putCode(one, c); add(one, -1); }
            else { putCode(piece, c); if (c == ' ' || c == '/' || c == '-') { add(piece, -1); piece.clear(); } }
        }
        if (!piece.empty()) add(piece, -1);
    }
    const int base = direction(s, 0);
    for (auto& u : units) {
        Word w;
        const int dir = direction(u.str, base);
        const Shaped sh = text.shape(u.str, st, dir);
        const std::string inkText = rtrim(u.str);
        w.glyphs = sh.glyphs; w.width = sh.width; w.rtl = dir; w.joined = sh.joined;
        w.spaceAfter = inkText.size() != u.str.size();
        w.ink = w.spaceAfter ? text.width(inkText, st) : sh.width;
        const int chars = int(toU32(inkText).size());
        // Letters in reading order, each with its share of the word's width.
        std::vector<Cluster> cl;
        for (int i = 0; i < int(w.glyphs.size()); i++) {
            const int c = w.glyphs[i].cluster;
            if (c >= chars) continue;
            if (!cl.empty() && w.glyphs[cl.back().first].cluster == c) cl.back().last = i + 1;
            else cl.push_back({i, i + 1, 0, 0});
        }
        std::stable_sort(cl.begin(), cl.end(), [&](auto& p, auto& q) { return w.glyphs[p.first].cluster < w.glyphs[q.first].cluster; });
        float at = 0;
        const float total = std::max(1.f, w.ink);
        for (auto& c : cl) {
            float adv = 0;
            for (int i = c.first; i < c.last; i++) adv += w.glyphs[i].adv;
            c.begin = at / total; at += adv; c.end = at / total;
        }
        w.clusters = std::move(cl);
        int from = 0;
        for (size_t p : u.parts) {
            const int len = int(toU32(syl[p].text).size()), trimmed = int(toU32(rtrim(syl[p].text)).size());
            Segment g{syl[p].time, syl[p].dur, std::max(0.05, flow[p][0]), float(flow[p][1]), float(flow[p][2]), 1, 0, 0};
            for (auto& c : w.clusters) {
                const int k = w.glyphs[c.first].cluster;
                if (k < from || k >= from + trimmed) continue;
                g.begin = std::min(g.begin, c.begin); g.end = std::max(g.end, c.end); g.count++;
            }
            from += len;
            if (!g.count) { const float e = w.segs.empty() ? 0 : w.segs.back().end; g.begin = g.end = e; }
            if (g.dur >= 0.95 && g.count) w.stretched = true;
            const float per = float(g.dur / std::max(1, g.count));
            w.slow = std::max(w.slow, smooth((per - 0.10f) / 0.22f));
            w.flowEnd = std::max(w.flowEnd, g.time + g.flow);
            w.segs.push_back(g);
        }
        if (!w.segs.empty()) { w.start = w.segs[0].time; w.segs.back().end = 1;
            // The moment the sweep crosses each letter's edges.
            auto when = [&](float at) {
                double lo = w.start, hi = w.flowEnd;
                for (int k = 0; k < 22; k++) { const double mid = (lo + hi) / 2; (progressAt(w, mid) < at ? lo : hi) = mid; }
                return (lo + hi) / 2;
            };
            for (auto& c : w.clusters) { c.t0 = when(c.begin + 1e-3f); c.t1 = when(c.end - 1e-3f); }
        }
        b.words.push_back(std::move(w));
    }
    // Greedy rows, then visual order for right-to-left text.
    const float asc = text.ascent(st), rowH = std::round(text.height(st) * gfx.scale) / gfx.scale;
    float y = 0;
    for (size_t i = 0; i < b.words.size();) {
        size_t j = i;
        float used = 0, ink = 0;
        while (j < b.words.size() && (j == i || used + b.words[j].ink <= maxW)) { ink = used + b.words[j].ink; used += b.words[j].width; j++; }
        std::vector<Word*> order;
        for (size_t k = i; k < j; k++) order.push_back(&b.words[k]);
        auto flip = [&](bool rtl) {
            for (size_t p = 0; p < order.size();) {
                size_t q = p;
                while (q < order.size() && order[q]->rtl == rtl) q++;
                std::reverse(order.begin() + long(p), order.begin() + long(q));
                p = std::max(q, p + 1);
            }
        };
        if (base) { std::reverse(order.begin(), order.end()); flip(false); } else flip(true);
        const bool right = align == 3 || (align == 0 && (end != bool(base)));
        float x = align == 2 ? (maxW - ink) / 2 : right ? maxW - ink : 0;
        if (base && order.size() && b.words[j - 1].spaceAfter) x -= order.front()->width - order.front()->ink; // trailing space sits on the left
        for (Word* w : order) { w->x = x; w->base = std::round((y + asc) * gfx.scale) / gfx.scale; x += w->width; }
        y += rowH;
        i = j;
    }
    b.height = std::max(y, rowH);
    return b;
}

void LyricView::layout(size_t i) {
    Box& b = boxes[i];
    const auto& l = lines[i];
    const float pad = style.size * 0.4f, maxW = pane.w - 2 * pad;
    const int align = int(S.lyricAlign);
    static const std::vector<Syllable> none;
    b.right = align == 3 || (align == 0 && l.end);
    b.main = build(l.text, S.wordTiming ? l.words : none, style, maxW, align, l.end);
    b.back = l.bg.empty() ? Block{} : build(l.bg, S.wordTiming ? l.bgWords : none, small, maxW, align, l.end);
    b.textH = b.main.height + (l.bg.empty() ? 0 : b.back.height + style.size * 0.12f);
}

void LyricView::place() {
    float y = 0;
    const float gap = style.size * S.lineGap / 100;
    for (auto& b : boxes) {
        b.y = y;
        b.height = b.dotsH.at() + b.textH + style.size * 0.32f;
        // Whole pixels for the text, but never for a row that is opening: that would tick.
        y += std::round((b.textH + style.size * 0.32f + gap) * gfx.scale) / gfx.scale + b.dotsH.at();
    }
}

float LyricView::columnY() const { return browsing ? browse.x : column.x; }

// Hands the column over from the reader's hand to the song, from where it is.
void LyricView::endBrowse() {
    if (!browsing) return;
    browsing = false;
    column.x = column.aim = browse.x; column.v = browse.v;
    for (auto& b : boxes) b.lag.set(0);
}

int LyricView::lineAt(float x, float y) const {
    if (y <= pane.y + pane.h * 0.06f || y >= pane.y + pane.h * 0.97f) return -1;
    for (int i = 0; i < int(boxes.size()); i++) {
        const Box& b = boxes[size_t(i)];
        if (Rect{pane.x, pane.y + columnY() + b.y + b.lag.at(), pane.w, b.height}.has(x, y)) return i;
    }
    return -1;
}

void LyricView::arrive() { appear.set(0); appear.go(1, 1500, Ease::Linear, 90); }

void LyricView::update(Rect p, double pos, bool on, bool instant) {
    active = on;
    busy = false;
    const float factor = S.lyricSize / 100;
    Style st{std::round(clampf(p.w * 0.071f, 20, 220) * factor), int(S.lyricWeight), int(S.lyricRound), 40, false, true};
    if (p.w != pane.w || st != style || stale || gfx.scale != usedScale) {
        const bool keep = !boxes.empty() && laid == boxes.size();
        pane = p; style = st; usedScale = gfx.scale;
        small = st; small.size = std::round(st.size * 0.68f); small.weight = std::min(460, st.weight);
        laid = 0; stale = false;
        if (keep) { for (size_t i = 0; i < boxes.size(); i++) layout(i); laid = boxes.size(); fresh = true; }
    }
    pane = p;
    if (boxes.empty()) return;
    if (laid < boxes.size()) { // spread the work so a new song never drops a frame
        const double t = now();
        while (laid < boxes.size() && (instant || now() - t < 0.004)) layout(laid++);
        busy = true;
        if (laid < boxes.size()) return;
    }
    if (pinned >= 0) {
        // Seeks often land a little early, or arrive late. Neither may bounce the view.
        const double at = lines[size_t(pinned)].time;
        if (Clock::t > pinnedUntil || pos > at + 0.4 || pos < at - 2) pinned = -1; else pos = std::max(pos, at + 0.01);
    }
    position = pos;
    int index = -1;
    for (int lo = 0, hi = int(lines.size()) - 1; lo <= hi;) { const int m = (lo + hi) / 2; if (lines[size_t(m)].time <= pos) { index = m; lo = m + 1; } else hi = m - 1; }
    current = index;
    // The host line keeps the focus for the whole break; the dots leave just before it is sung.
    int dots = -1; float prog = -1; bool leaving = false;
    if (index + 1 < int(lines.size())) {
        const double a = index >= 0 ? lines[size_t(index)].time + lines[size_t(index)].dur : 0, z = lines[size_t(index + 1)].time;
        if (z - a >= 4 && pos >= a) { dots = index + 1; prog = clampf(float((pos - a) / (z - kDotsLeave - a)), 0, 1); leaving = pos >= z - kDotsLeave; breakLeft = float(z - pos); }
    }
    if (Clock::t < peekUntil && dots < 0) { // the settings window is showing off a break
        const float u = float(std::fmod(Clock::t - peekFrom, 4.2));
        dots = std::max(0, index); prog = clampf(u / 3.5f, 0, 1); leaving = u > 3.5f; breakLeft = std::max(0.f, 4.f - u);
        Clock::moving = true;
    }
    interlude = dots; interludeProgress = prog;
    if (prog >= 0) dotsLatched = prog;
    const int f = dots >= 0 ? dots : std::max(0, index);
    const bool moved = f != focus, close = std::abs(f - focus) <= 2;
    focus = f;

    if (browsing && Clock::t > browseUntil) endBrowse();

    hovered = -1;
    for (int i = 0; i < int(boxes.size()); i++) {
        Box& b = boxes[size_t(i)];
        const bool hosts = interlude == i, cur = i == focus && !hosts && current >= 0;
        const int d = i - focus;
        const float others = S.others / 100;
        float shown = cur ? 1 : browsing ? 0.46f : hosts ? others : d < 0 ? std::max(0.12f, others * 0.68f + d * 0.06f) : std::max(0.1f, others - (std::max(1, d) - 1) * 0.085f);
        float blur = browsing || Clock::reduce || d >= 0 ? 0 : std::min(1.f, 0.5f + (-d - 1) * 0.2f) * S.exitBlur / 100;
        if (cur) b.latched = pos;
        else if (d < 0 && b.latched < 0) b.latched = lines[size_t(i)].time + lines[size_t(i)].dur + 1;
        else if (d > 0) b.latched = -1;
        const float room = hosts && !leaving && Break(int(S.breakStyle)) != Break::None ? std::round(style.size * (0.35f + 0.92f * S.breakSize / 100) * gfx.scale) / gfx.scale : 0;
        const float sc = cur || hosts || browsing ? 1 : 0.965f;
        if (fresh) {
            b.shown.set(shown); b.blur.set(blur); b.scale.set(sc); b.karaoke.set(cur); b.lag.set(0);
            b.dotsH.set(room); b.dotsA.set(room > 0);
        } else {
            b.shown.go(shown, shown < b.shown.to ? 500 : 380, shown < b.shown.to ? Ease::InOutSine : Ease::OutCubic);
            b.blur.go(blur, 420);
            b.scale.to = sc;
            b.karaoke.go(cur, cur ? 220 : 500, cur ? Ease::OutCubic : Ease::InOutSine);
            // Opening shares the column's own glide, so the page moves as one piece.
            // Leaving, they are gone before the line below moves into their place.
            b.dotsA.go(room > 0, room > 0 ? 900 : 380, Ease::Linear, room > 0 ? 200 : 0);
            if (room > 0 || b.dotsA.at() < 0.02f) b.dotsH.to = room;
        }
    }
    // Heights change while pause dots come and go; what is being read must not move.
    int held = -1; float heldY = 0;
    if (browsing) { for (held = 0; held + 1 < int(boxes.size()) && browse.x + boxes[size_t(held)].y + boxes[size_t(held)].height < pane.h * 0.4f; held++) {} heldY = boxes[size_t(held)].y + boxes[size_t(held)].dotsH.at(); }
    // Quick songs travel faster, so a line has always settled before the next one.
    const float gapNext = focus + 1 < int(lines.size()) ? float(lines[size_t(focus + 1)].time - lines[size_t(focus)].time) : 9;
    const float brisk = close ? clampf(19.f / std::max(0.4f, gapNext), 5.6f, 17) : 7.f;
    if (moved) pace = brisk;
    for (auto& b : boxes) { b.dotsH.step(pace); b.scale.step(10, 1e-4f); b.lag.step(pace); }

    place();
    if (held >= 0) {
        const float shift = heldY - boxes[size_t(held)].y - boxes[size_t(held)].dotsH.at();
        browse.x += shift; browse.to += shift; browse.aim += shift;
        browse.step(17);
    }
    const Box& fb = boxes[size_t(focus)];
    // Aim for where the line will rest, not for where it is while rows still open or close.
    float restY = fb.y;
    for (int i = 0; i < focus; i++) restY += boxes[size_t(i)].dotsH.to - boxes[size_t(i)].dotsH.at();
    const float target = std::round((pane.h * S.anchor / 100 - (restY + (fb.height + fb.dotsH.to - fb.dotsH.at()) / 2)) * gfx.scale) / gfx.scale;
    // Scrolling past a whole song is a blur and draws every line on the way. A long jump leaves in the
    // direction it goes, waits until the new lines are ready, and arrives from the same side.
    const float way = target - column.x;
    if (!fresh && leapAt < 0 && !browsing && !Clock::reduce && std::fabs(way) > pane.h * 1.1f) {
        leapAt = Clock::t; leapWay = way < 0 ? -1 : 1;
        leap.go(0, 150, Ease::InOutSine);
        column.to = column.x + leapWay * pane.h * 0.16f;
        for (auto& b : boxes) { b.lag.to = 0; b.lag.wait = 0; }
    }
    if (leapAt >= 0) {
        Clock::moving = true;
        const double gone = Clock::t - leapAt;
        const bool ready = warm(focus - 2, focus + 5, 0.004);
        if (browsing || fresh) { leapAt = -1; leap.set(1); }
        else if (gone >= 0.15 && (ready || gone > 0.4)) {
            for (auto& b : boxes) { b.lag.set(0); b.dotsH.set(b.dotsH.to); b.scale.set(b.scale.to); b.shown.set(b.shown.to); b.blur.set(b.blur.to); }
            place();
            const Box& now = boxes[size_t(focus)];
            const float rest = std::round((pane.h * S.anchor / 100 - (now.y + now.height / 2)) * gfx.scale) / gfx.scale;
            column.set(rest - leapWay * pane.h * 0.22f); column.to = rest;
            pace = 7.5f; leapAt = -1;
            leap.go(1, 480, Ease::OutCubic);
        } else column.step(9);
    }
    if (leapAt >= 0) {}
    else if (fresh) { column.set(target); fresh = false; appear.go(1, 1500, Ease::Linear); }
    else if (moved && close && S.scroll == 1 && !browsing && !Clock::reduce) {
        // Cascade: the column is already there and each line follows a beat later.
        const float delta = column.x - target;
        for (int i = 0; i < int(boxes.size()); i++) {
            Box& b = boxes[size_t(i)];
            const float y = column.x + b.y;
            if (y > pane.h * 1.4f || y + b.height < -pane.h * 0.4f) { b.lag.set(0); continue; }
            b.lag.x += delta; b.lag.aim += delta; b.lag.v += column.v; b.lag.to = 0;
            b.lag.wait = float(std::clamp(i - focus + 2, 0, 9)) * 0.034f;
        }
        column.set(target);
    } else { column.to = target; column.step(pace); }
    const float cy = columnY();
    for (int i = 0; i < int(boxes.size()); i++) {
        Box& b = boxes[size_t(i)];
        const Rect r{pane.x, pane.y + cy + b.y + b.lag.at(), pane.w, b.height};
        const bool h = active && r.has(mx, my) && my > pane.y + pane.h * 0.06f && my < pane.y + pane.h * 0.97f;
        if (h) hovered = i;
        b.hover.go(h, 180);
    }

    // Per-word clocks: small backwards corrections never dim a sung letter.
    for (int i = std::max(0, focus - 2); i < std::min(int(boxes.size()), focus + 2); i++)
        for (Block* bl : {&boxes[size_t(i)].main, &boxes[size_t(i)].back}) for (Word& w : bl->words) {
            if (w.segs.empty()) continue;
            const double q = i == focus && interlude != i ? pos : boxes[size_t(i)].latched;
            if (q < 0 || q < w.start - 0.35 || w.previous - q > 0.35) w.stable = q; else w.stable = std::max(w.stable, q);
            w.previous = q;
            if ((!w.stretched && !S.glowOn) || Clock::reduce) { w.glow = w.glowV = 0; continue; }
            auto ez = [](double v) { const float u = clampf(float(v), 0, 1); return u * u * u * (u * (u * 6 - 15) + 10); };
            const double rel = w.flowEnd + 0.18;
            // The glow outlives its line, so it follows the live position once the line has passed.
            const double g = i < focus || interlude == i ? std::max(w.stable, pos) : w.stable;
            const float want = g >= w.start - 0.11 ? std::min(1.f, (1 + 0.08f * w.slow) * ez((g - w.start + 0.11) / 0.125) * ez((rel + 0.42 - g) / 0.42)) : 0;
            const float om = want >= w.glow ? 58 : 12, dt = clampf(Clock::dt, 0, 0.1f), dist = w.glow - want, mom = w.glowV + om * dist, dec = std::exp(-om * dt);
            const float next = want + (dist + mom * dt) * dec;
            w.glowV = (w.glowV - om * mom * dt) * dec;
            w.glow = clampf(next, 0, 1);
            if (std::fabs(w.glow - want) < 1e-4f && std::fabs(w.glowV) < 2e-3f) { w.glow = want; w.glowV = 0; }
        }

    warm(focus, focus + 5, 0.0015);
}

// Rasterising letters is the slow part of a new line, so it is done early, a sliver per frame.
bool LyricView::warm(int from, int to, double budget) {
    const double t = now();
    bool all = true;
    text.warming = true;
    for (int i = std::max(0, from); all && i < std::min(int(boxes.size()), to); i++) {
        Box& b = boxes[size_t(i)];
        for (auto [bl, st] : {std::pair{&b.main, &style}, {&b.back, &small}}) for (Word& w : bl->words) {
            if (now() - t > budget) { all = false; break; }
            for (auto& g : w.glyphs) {
                text.glyph(g, *st, pane.x + style.size * 0.4f + w.x, 0, white(1), white(1));
                if ((w.stretched || S.glowOn) && S.glow > 0) text.glyph(g, *st, 0, 0, white(1), white(1), Glow);
            }
            if (i <= focus && S.exitBlur > 0) for (auto& g : w.glyphs) for (int l : {Blur1, Blur2, Blur3}) text.glyph(g, *st, 0, 0, white(1), white(1), l);
        }
    }
    text.warming = false;
    return all;
}

float LyricView::progress(const Word& w) { return progressAt(w, w.stable); }
float LyricView::progressAt(const Word& w, double t) {
    if (t < w.start || t < 0) return 0;
    for (auto& s : w.segs) {
        if (t < s.time) return s.begin;
        if (t < s.time + s.flow) {
            const float u = float((t - s.time) / s.flow), u2 = u * u, u3 = u2 * u;
            return s.begin + (s.end - s.begin) * clampf((u3 - 2 * u2 + u) * s.m0 + (3 * u2 - 2 * u3) + (u3 - u2) * s.m1, 0, 1);
        }
    }
    return 1;
}

void LyricView::drawBlock(Block& b, const Box& box, const Style& st, float x, float y, float alpha, float dim, float kar, double, float blur, float scale, float lineH, bool live) {
    // Everything scales about the line's outer edge and vertical centre.
    const float ax = x + (box.right ? pane.w - style.size * 0.8f : S.lyricAlign == 2 ? (pane.w - style.size * 0.8f) / 2 : 0), ay = lineH;
    auto X = [&](float v) { return ax + (v - ax) * scale; };
    auto Y = [&](float v) { return ay + (v - ay) * scale; };
    const float bounce = S.bounce / 100, glowK = S.glow / 100;
    static const float sig[] = {0, 0.034f, 0.068f, 0.102f, 0.14f};
    for (Word& w : b.words) {
        const float wx = X(x + w.x), wy = Y(y + w.base);
        if (blur <= 0.01f && (w.segs.empty() || !live)) {
            for (auto& c : w.clusters) for (int i = c.first; i < c.last; i++) text.glyph(w.glyphs[size_t(i)], st, wx, wy, white(alpha), white(alpha), Sharp, 1, scale, x + w.x);
            continue;
        }
        // Bounce grows as notes get longer, up to a point; beyond it (held 0 to 1) it stops growing and only slows.
        const float held = w.stretched ? smooth((w.slow - 0.45f) / 0.55f) : 0, reach = std::min(w.slow, 0.45f);
        float activity = 1;
        if (w.stretched) {
            activity = 0;
            auto ez = [](double v) { const float u = clampf(float(v), 0, 1); return u * u * u * (u * (u * 6 - 15) + 10); };
            for (auto& s : w.segs) if (s.dur >= 0.95) activity = std::max(activity, ez((w.stable - s.time + mixf(0.15f, 0.35f, held)) / mixf(0.30f, 0.95f, held)) * ez((s.time + s.flow + mixf(0.18f, 0.5f, held) - w.stable) / mixf(0.36f, 0.95f, held)));
        }
        const float lift = Clock::reduce ? 0 : st.size * bounce * (0.018f + (w.stretched ? 0.037f * reach * activity : 0));
        const int n = int(w.clusters.size());
        // Light, glow and bounce all read one clock: the moment each letter is sung.
        auto front = [&](double edge) { return smooth(float((w.stable - edge) / kFront + 0.5)); };
        // One broad swell rolls through the word: every letter overlaps its neighbours, so none hops
        // alone. It eases in and out with the line, so nothing drops when the next one takes over.
        const double span = n ? w.clusters.back().t1 - w.clusters.front().t0 : 0;
        auto wave = [&](const Cluster& c) {
            if (w.segs.empty() || !live) return 0.f;
            const double mid = w.joined ? (w.clusters.front().t0 + w.clusters.back().t1) / 2 : (c.t0 + c.t1) / 2;
            const double wide = w.stretched ? std::max({0.3, span * 0.45 * held, (c.t1 - c.t0) * 1.5}) : std::max(0.17, (c.t1 - c.t0) * 1.2), d = (w.stable - mid) / wide;
            return float(std::exp(-d * d)) * (w.joined ? 0.6f : 1.f) * smooth(kar);
        };
        auto shine = [&](const Cluster& c) { // comes with the light, then fades once the voice moves on
            const float gone = float(std::max(0.0, w.stable - c.t1));
            return front((c.t0 + std::min(c.t1, c.t0 + 0.2)) / 2) * std::exp(-gone * gone);
        };
        const float grow = Clock::reduce || !w.stretched ? 0 : 0.02f * reach * activity * bounce;
        if (blur > 0.01f) { // sung lines dissolve between pre-blurred copies
            const float s = std::min(0.14f, blur * 0.14f);
            int k = 0;
            while (k < 3 && s > sig[k + 1]) k++;
            const float f = clampf((s - sig[k]) / (sig[k + 1] - sig[k]), 0, 1);
            for (auto& c : w.clusters) for (int i = c.first; i < c.last; i++) {
                const float rise = lift * wave(c);
                text.glyph(w.glyphs[size_t(i)], st, wx, wy - rise, white(alpha * (1 - f)), white(alpha * (1 - f)), k, 1, scale, x + w.x);
                text.glyph(w.glyphs[size_t(i)], st, wx, wy - rise, white(alpha * f), white(alpha * f), k + 1, 1, scale);
            }
            continue;
        }
        if (w.glow > 0.003f && glowK > 0)
            for (int i = 0; i < n; i++) {
                const auto& c = w.clusters[size_t(i)];
                const float a = std::min(1.f, alpha * kar * w.glow * glowK * (w.stretched ? 1.f : 0.45f) * shine(c)), v = wave(c);
                for (int g = c.first; g < c.last; g++) text.glyph(w.glyphs[size_t(g)], st, wx, wy - lift * v, white(a), white(a), Glow, 1 + grow * v, scale);
            }
        for (auto& c : w.clusters) {
            const float v = wave(c);
            // Light arrives at an edge over a fixed time, so it is one soft front that crosses
            // letters and words alike, however quickly they are sung.
            auto level = [&](double edge) { return alpha * mixf(1, dim + (1 - dim) * front(edge), kar); };
            float a = level(c.t0), z = level(c.t1);
            if (w.rtl) std::swap(a, z);
            for (int g = c.first; g < c.last; g++) text.glyph(w.glyphs[size_t(g)], st, wx, wy - lift * v, white(a), white(z), Sharp, 1 + grow * v, scale, x + w.x);
        }
    }
}

void LyricView::draw(float alpha) {
    if (!ready() || fresh) return;
    const float arrive = appear.at() * 1.5f; // seconds since the words arrived
    const float pad = style.size * 0.4f, cy = columnY();
    for (int i = 0; i < int(boxes.size()); i++) {
        Box& b = boxes[size_t(i)];
        const float vy = cy + b.y + b.lag.at();
        if (vy + b.height < -60 || vy > pane.h + 60) continue;
        // Short fade at the top where lines leave, long at the bottom.
        const float top = clampf((vy + b.height * 0.5f) / (pane.h * 0.24f), 0, 1), bottom = smooth((pane.h - cover - vy) / (pane.h * 0.24f)) * (cover > 0 ? smooth((pane.h - cover - vy - b.height * 0.55f) / (b.height * 0.6f)) : 1);
        // Lines arrive one after another, outwards from the one being sung.
        const float late = std::min(0.62f, 0.075f * std::fabs(float(i - focus)) + (i < focus ? 0.03f : 0)), came = arrive >= 1.5f ? 1 : ease(Ease::Expo, (arrive - late) / 0.85f);
        const float edge = alpha * leap.at() * top * top * bottom * std::min(1.f, came * 1.15f);
        if (edge <= 0.003f) continue;
        const float x = pane.x + pad, y = pane.y + vy + (1 - came) * style.size * (i < focus ? -0.9f : 1.5f), dotsH = b.dotsH.at(), a = edge * b.shown.at(), sc = b.scale.at();
        if (const float h = b.hover.at(); h > 0) gfx.rect({pane.x, y + dotsH - style.size * 0.08f, pane.w, b.height - dotsH - style.size * 0.12f}, style.size * 0.35f, white(0.07f * h * edge));
        if (const float da = b.dotsA.at(); da > 0.01f) {
            BreakLook k;
            k.kind = Break(int(S.breakStyle)); k.em = style.size * S.breakSize / 100;
            const float w = breakWidth(k.kind, k.em), full = style.size * 0.35f + 0.92f * k.em;
            k.x = b.right ? x + pane.w - 2 * pad - w : S.lyricAlign == 2 ? x + (pane.w - 2 * pad - w) / 2 : x;
            k.cy = y + style.size * 0.06f + k.em * 0.46f;
            k.progress = dotsLatched; k.seconds = breakLeft; k.seen = da; k.leaving = b.dotsA.to < 0.5f;
            k.alpha = edge * smooth((dotsH / full - 0.45f) / 0.4f); k.glow = S.glow / 100; k.move = Clock::reduce ? 0 : S.breakMove / 100; k.t = Clock::t;
            drawBreak(gfx, text, k);
        }
        const float centre = y + dotsH + b.textH / 2, kar = b.karaoke.at(), bl = b.blur.at();
        const bool live = kar > 0.001f || i == focus;
        drawBlock(b.main, b, style, x, y + dotsH, a, S.waiting / 100, kar, 0, bl, sc, centre, live);
        if (!b.back.words.empty()) drawBlock(b.back, b, small, x, y + dotsH + b.main.height + style.size * 0.12f, a * 0.82f * (b.back.timed ? 1 : mixf(1, 0.6f, kar)), 0.3f, kar, 0, bl, sc, centre, live);
    }
}

bool LyricView::wheel(float dy) {
    if (!ready()) return false;
    if (!browsing) { browse.set(column.x); browse.v = column.v; browsing = true; }
    // The first and last lines can reach the reading position, no further.
    const float mid = pane.h * S.anchor / 100;
    browse.to = clampf(browse.to + dy, mid - boxes.back().y - boxes.back().height / 2, mid - boxes.front().height / 2);
    browseUntil = Clock::t + 6.5;
    return true;
}
bool LyricView::click(float x, float y) {
    hover(x, y);
    // Ask what is under the pointer now, not what was there a frame ago.
    const int line = ready() ? lineAt(x, y) : -1;
    if (line < 0 || !seek) return false;
    endBrowse();
    pinned = line; pinnedUntil = Clock::t + 3;
    seek(lines[size_t(line)].time);
    return true;
}
