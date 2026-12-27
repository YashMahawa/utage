#include "icons.hpp"
// Each icon is a list of polylines; coverage comes from the distance to them.
namespace icon {
namespace {
using P = std::pair<float, float>;
using Line = std::vector<P>;
Line arc(float cx, float cy, float r, float a, float b, int n = 14) {
    Line l;
    for (int i = 0; i <= n; i++) { const float t = (a + (b - a) * i / n) * float(M_PI) / 180; l.push_back({cx + r * std::cos(t), cy + r * std::sin(t)}); }
    return l;
}
Line plus(Line a, const Line& b) { a.insert(a.end(), b.begin(), b.end()); return a; }
std::vector<Line> make(Id id) {
    const std::vector<Line> speaker{{{3.5f, 9.5f}, {3.5f, 14.5f}, {7, 14.5f}, {11.5f, 18.5f}, {11.5f, 5.5f}, {7, 9.5f}, {3.5f, 9.5f}}};
    switch (id) {
    case Close: return {{{6, 6}, {18, 18}}, {{18, 6}, {6, 18}}};
    case Down: return {{{7, 10}, {12, 15}, {17, 10}}};
    case Lyrics: return {{{4, 6.5f}, {20, 6.5f}}, {{4, 12}, {15, 12}}, {{4, 17.5f}, {18, 17.5f}}};
    case Shuffle: return {{{3, 7}, {6.5f, 7}, {8.5f, 8.2f}, {15, 15.8f}, {17, 17}, {20.5f, 17}}, {{17.8f, 14.2f}, {20.7f, 17}, {17.8f, 19.8f}}, {{3, 17}, {6.5f, 17}, {8.5f, 15.8f}, {9.8f, 14.3f}}, {{13.6f, 9.8f}, {15, 8.2f}, {17, 7}, {20.5f, 7}}, {{17.8f, 4.2f}, {20.7f, 7}, {17.8f, 9.8f}}};
    case Repeat: case RepeatOne: {
        std::vector<Line> l{plus({{4, 12}}, plus(arc(8, 10.5f, 4, 180, 270), {{19.5f, 6.5f}})), {{16.8f, 3.7f}, {19.7f, 6.5f}, {16.8f, 9.3f}}, plus({{20, 12}}, plus(arc(16, 13.5f, 4, 0, 90), {{4.5f, 17.5f}})), {{7.2f, 14.7f}, {4.3f, 17.5f}, {7.2f, 20.3f}}};
        if (id == RepeatOne) l.push_back({{11, 10.8f}, {12.3f, 10}, {12.3f, 14}});
        return l;
    }
    case Check: return {{{5, 12.5f}, {10, 17.5f}, {19, 7}}};
    case Minus: return {{{6, 12}, {18, 12}}};
    case Plus: return {{{6, 12}, {18, 12}}, {{12, 6}, {12, 18}}};
    case Refresh: return {plus(arc(12, 12, 7.7f, 0, 313, 34), {{19.7f, 8.7f}}), {{19.7f, 4.3f}, {19.7f, 8.7f}, {15.3f, 8.7f}}};
    case Volume0: return {speaker[0], {{15.5f, 9.8f}, {20, 14.2f}}, {{20, 9.8f}, {15.5f, 14.2f}}};
    case Volume1: return {speaker[0], arc(11.8f, 12, 4.2f, -42, 42, 8)};
    case Volume2: return {speaker[0], arc(11.8f, 12, 4.2f, -42, 42, 8), arc(11.8f, 12, 8, -46, 46, 12)};
    case Expand: return {{{9, 4.5f}, {4.5f, 4.5f}, {4.5f, 9}}, {{15, 4.5f}, {19.5f, 4.5f}, {19.5f, 9}}, {{9, 19.5f}, {4.5f, 19.5f}, {4.5f, 15}}, {{15, 19.5f}, {19.5f, 19.5f}, {19.5f, 15}}};
    case Search: return {arc(10.5f, 10.5f, 6, 0, 360, 26), {{15, 15}, {20, 20}}};
    case PageLayout: return {{{6, 5}, {18, 5}, {19.6f, 5.7f}, {20.3f, 7.3f}, {20.3f, 16.7f}, {19.6f, 18.3f}, {18, 19}, {6, 19}, {4.4f, 18.3f}, {3.7f, 16.7f}, {3.7f, 7.3f}, {4.4f, 5.7f}, {6, 5}}, {{10.5f, 5}, {10.5f, 19}}};
    case PagePlayer: return {arc(12, 12, 8.3f, 0, 360, 34), {{10.2f, 8.7f}, {15.4f, 12}, {10.2f, 15.3f}, {10.2f, 8.7f}}};
    case PageBackground: return {plus(plus({{12, 3.6f}}, arc(12, 14.2f, 6.1f, -32, 212, 26)), {{12, 3.6f}}), arc(12, 14.2f, 2.9f, 95, 175, 8)};
    case PageMotion: { std::vector<Line> l(2); for (int i = 0; i <= 24; i++) for (int k = 0; k < 2; k++) l[size_t(k)].push_back({3.5f + i * 17 / 24.f, 8.6f + 6.8f * k + 2.3f * std::sin(i / 24.f * 2 * float(M_PI))}); return l; }
    case PageIdle: return {arc(12, 12, 8.3f, 0, 360, 34), {{12, 7.4f}, {12, 12}, {15.2f, 14}}};
    case PageSources: { Line e; for (int i = 0; i <= 26; i++) { const float t = i / 26.f * 2 * float(M_PI); e.push_back({12 + 3.7f * std::cos(t), 12 + 8.3f * std::sin(t)}); } return {arc(12, 12, 8.3f, 0, 360, 34), e, {{3.7f, 12}, {20.3f, 12}}}; }
    case Pause: return {{{9, 7}, {9, 17}}, {{15, 7}, {15, 17}}};
    case Gear: return {{{4, 7}, {10, 7}}, {{16, 7}, {20, 7}}, arc(13, 7, 2.6f, 0, 360, 16), {{4, 17}, {8, 17}}, {{14, 17}, {20, 17}}, arc(11, 17, 2.6f, 0, 360, 16)};
    }
    return {};
}
}
void draw(Text& t, Id id, float cx, float cy, float size, Vec4 c, float stroke, float grow, float turn) {
    if (c.a <= 0.002f) return;
    const int step = int(std::lround((turn - std::floor(turn)) * 72)) % 72;
    const float sn = std::sin(step * float(M_PI) / 36), cs = std::cos(step * float(M_PI) / 36);
    t.sprite(uint32_t(step) << 16 | uint32_t(id) << 8 | uint32_t(stroke * 10), cx, cy, size, c, grow, [&](int px, std::vector<uint8_t>& out) {
        const float k = px / 24.f, half = stroke * k * 0.5f;
        std::vector<float> best(out.size(), 1e9f);
        auto lines = make(id);
        if (step) for (auto& l : lines) for (auto& [x, y] : l) { const float a = x - 12, b = y - 12; x = 12 + a * cs - b * sn; y = 12 + a * sn + b * cs; }
        for (auto& l : lines) for (size_t i = 0; i + 1 < l.size(); i++) {
            const float ax = l[i].first * k, ay = l[i].second * k, dx = l[i + 1].first * k - ax, dy = l[i + 1].second * k - ay, len = std::max(1e-6f, dx * dx + dy * dy);
            for (int y = 0; y < px; y++) for (int x = 0; x < px; x++) {
                const float ex = x + 0.5f - ax, ey = y + 0.5f - ay, u = clampf((ex * dx + ey * dy) / len, 0, 1);
                float& b = best[size_t(y) * px + x];
                b = std::min(b, std::hypot(ex - dx * u, ey - dy * u));
            }
        }
        for (size_t i = 0; i < out.size(); i++) out[i] = uint8_t(clampf(half + 0.5f - best[i], 0, 1) * 255 + 0.5f);
    });
}
}
