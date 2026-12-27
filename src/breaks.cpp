#include "breaks.hpp"
static float wave(double t, double period, float phase = 0) { return float(std::sin(std::fmod(t, period) / period * 2 * M_PI + phase)); }

float breakWidth(Break k, float em) {
    switch (k) {
    case Break::Dots: return em * 1.65f;
    case Break::Bars: return em * 2.3f;
    case Break::Line: return em * 4.4f;
    case Break::Orbit: return em * 1.05f;
    case Break::Notes: return em * 2.1f;
    case Break::Countdown: return em * 1.3f;
    default: return 0;
    }
}

void drawBreak(Gfx& gfx, Text& text, const BreakLook& b) {
    if (b.alpha * b.seen <= 0.003f || b.kind == Break::None) return;
    const float w = breakWidth(b.kind, b.em), mid = b.x + w / 2, em = b.em, away = b.leaving ? 1 - b.seen : 0;
    // Everything enters piece by piece and leaves together, after one small swell.
    auto enter = [&](float order) { return b.leaving ? 1.f : clampf((b.seen - order * 0.38f) / 0.62f, 0, 1); };
    const float swell = b.leaving ? (1 + 0.18f * b.move * smooth(away / 0.35f)) * (1 - 0.72f * smooth((away - 0.2f) / 0.8f)) : 1;
    const float gather = 1 - 0.45f * smooth((away - 0.25f) / 0.75f), a = b.alpha * (1 - smooth((away - 0.25f) / 0.75f));
    // The same light the sung words give off: a tight core and a wide, faint spread.
    auto halo = [&](float cx, float cy, float hw, float hh, float al) {
        al *= a * b.glow;
        if (al < 0.004f) return;
        const float r = std::min(hw, hh) / 2;
        gfx.softRect({cx - hw / 2, cy - hh / 2, hw, hh}, r, em * 0.10f, white(std::min(1.f, 0.55f * al)));
        gfx.softRect({cx - hw / 2 - em * 0.05f, cy - hh / 2 - em * 0.05f, hw + em * 0.1f, hh + em * 0.1f}, r + em * 0.05f, em * 0.30f, white(std::min(1.f, 0.34f * al)));
    };
    auto dot = [&](float x, float y, float d, float al) { gfx.rect({x - d / 2, y - d / 2, d, d}, d / 2, white(al)); };
    switch (b.kind) {
    case Break::Dots: {
        const float breath = 1 + 0.085f * b.move * wave(b.t, 2.8);
        for (int k = 0; k < 3; k++) {
            const float in = enter(k / 2.f), fill = smooth(b.progress * 3 - k);
            // The dot that is filling breathes a little more than its neighbours.
            const float now = fill * (1 - fill) * 4, d = em * 0.345f * swell * mixf(0.4f, 1, ease(Ease::OutCubic, in)) * (breath + 0.10f * b.move * now);
            const float dx = mid + (k - 1) * em * 0.65f * gather * mixf(1, breath, 0.5f);
            halo(dx, b.cy, d, d, smooth(in) * fill * (0.75f + 0.5f * now));
            dot(dx, b.cy, d, a * smooth(in) * (0.26f + 0.74f * fill));
        }
        break;
    }
    case Break::Bars:
        for (int k = 0; k < 9; k++) {
            const float in = enter(k / 8.f), fill = smooth(b.progress * 9 - k), bw = em * 0.125f;
            const float beat = 0.5f + 0.3f * wave(b.t, 1.7, k * 0.75f) + 0.2f * wave(b.t, 1.1, k * 1.3f);
            const float h = std::max(bw, em * (0.2f + (0.22f + 0.5f * std::min(1.5f, b.move)) * beat * (0.65f + 0.35f * fill)) * swell * ease(Ease::OutCubic, in));
            halo(mid + (k - 4) * em * 0.255f * gather, b.cy, bw, h, smooth(in) * fill * 0.55f);
            gfx.rect({mid + (k - 4) * em * 0.255f * gather - bw / 2, b.cy - h / 2, bw, h}, bw / 2, white(a * smooth(in) * (0.28f + 0.72f * fill)));
        }
        break;
    case Break::Line: {
        const float in = ease(Ease::OutCubic, enter(0)), th = em * 0.15f * mixf(1, swell, 0.6f), full = w * in * (1 - 0.5f * smooth((away - 0.2f) / 0.8f)), x = b.x;
        gfx.rect({x, b.cy - th / 2, std::max(th, full), th}, th / 2, white(0.24f * a * smooth(enter(0))));
        const float done = std::max(th, full * b.progress), shine = b.glow * (0.35f + 0.25f * b.move * (0.5f + 0.5f * wave(b.t, 2.2)));
        gfx.softRect({x + std::max(0.f, done - em * 0.7f), b.cy - th / 2, std::min(done, em * 0.7f), th}, th / 2, em * 0.16f, white(std::min(1.f, shine) * a * in));
        gfx.rect({x, b.cy - th / 2, done, th}, th / 2, white(a * smooth(enter(0))));
        break;
    }
    case Break::Orbit: {
        const float spin = float(std::fmod(b.t, 24) / 24 * 2 * M_PI) * b.move - float(M_PI) / 2, R = em * 0.42f * gather * (1 + 0.05f * b.move * wave(b.t, 3));
        for (int k = 0; k < 12; k++) {
            const float in = enter(k / 11.f), fill = smooth(b.progress * 12 - k), now = fill * (1 - fill) * 4, t = spin + k * float(M_PI) / 6;
            halo(mid + R * std::cos(t), b.cy + R * std::sin(t), em * 0.13f, em * 0.13f, smooth(in) * fill * (0.35f + 0.6f * now));
            dot(mid + R * std::cos(t), b.cy + R * std::sin(t), em * (0.105f + 0.035f * fill + 0.05f * now * b.move) * swell * mixf(0.3f, 1, in), a * smooth(in) * (0.26f + 0.74f * fill));
        }
        break;
    }
    case Break::Notes:
        for (int k = 0; k < 3; k++) {
            const Style st{em * 0.86f * mixf(0.92f, 1, enter(0)), 500, 30};
            const float in = enter(k / 2.f), fill = smooth(b.progress * 3 - k), hop = b.move * em * 0.10f * wave(b.t, 1.8, -k * 1.1f);
            halo(mid + (k - 1) * em * 0.72f * gather, b.cy + hop, em * 0.2f, em * 0.45f, smooth(in) * fill * 0.4f);
            text.put("♪", st, mid + (k - 1) * em * 0.72f * gather - em * 0.5f, b.cy - text.height(st) / 2 + hop + (1 - ease(Ease::OutCubic, in)) * em * 0.4f - em * 0.25f * smooth(away), white(a * smooth(in) * (0.28f + 0.72f * fill)), em, 0.5f);
        }
        break;
    case Break::Countdown: {
        const Style st{em, 560, 30, 0, true};
        const int n = std::max(1, int(std::ceil(b.seconds)));
        const float since = 1 - (b.seconds - std::floor(b.seconds)), u = ease(Ease::OutCubic, clampf(since / 0.38f, 0, 1)), in = smooth(enter(0)), y = b.cy - text.height(st) / 2, hop = em * 0.42f * std::min(1.5f, b.move);
        auto say = [&](int v, float dy, float al) { text.put(v >= 60 ? clockText(v) : std::to_string(v), st, b.x, y + dy, white(al * a * in)); };
        halo(b.x + em * 0.3f, b.cy, em * 0.35f, em * 0.5f, in * 0.35f);
        say(n, (1 - u) * hop, u);
        if (u < 1) say(n + 1, -u * hop, 1 - u);
        break;
    }
    default: break;
    }
}
