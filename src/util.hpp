// Small shared helpers: time, easing, animated values, strings and paths.
#pragma once
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

#ifdef UTAGE_FILM
extern double filmClock;                  // tools/film steps time itself
inline double now() { return filmClock; }
#else
inline double now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
#endif
inline float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }
inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
inline float smooth(float u) { u = clampf(u, 0, 1); return u * u * (3 - 2 * u); }

struct Vec4 { float r = 0, g = 0, b = 0, a = 0; };
inline Vec4 white(float a) { return {1, 1, 1, a}; }
inline Vec4 mixc(Vec4 x, Vec4 y, float t) {
    return {mixf(x.r, y.r, t), mixf(x.g, y.g, t), mixf(x.b, y.b, t), mixf(x.a, y.a, t)};
}
inline Vec4 fade(Vec4 c, float a) { c.a *= a; return c; }

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    float cx() const { return x + w / 2; }
    float cy() const { return y + h / 2; }
    Rect grow(float d) const { return {x - d, y - d, w + 2 * d, h + 2 * d}; }
    Rect scaled(float s) const { return {cx() - w * s / 2, cy() - h * s / 2, w * s, h * s}; }
};

enum class Ease { Linear, OutCubic, InCubic, InOutSine, OutQuint, Expo, Quart, Soft, Back, Sweep };

// Cubic bezier through (0,0) p1 p2 (1,1), as used by CSS and Qt.
inline float bezier(float x1, float y1, float x2, float y2, float x) {
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 18; i++) {
        float u = 1 - t;
        float bx = 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t;
        (bx < x ? lo : hi) = t;
        t = (lo + hi) / 2;
    }
    float u = 1 - t;
    return 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t;
}
inline float ease(Ease e, float x) {
    x = clampf(x, 0, 1);
    switch (e) {
    case Ease::Linear: return x;
    case Ease::OutCubic: return 1 - std::pow(1 - x, 3.f);
    case Ease::InCubic: return x * x * x;
    case Ease::InOutSine: return 0.5f - 0.5f * std::cos(x * float(M_PI));
    case Ease::OutQuint: return 1 - std::pow(1 - x, 5.f);
    case Ease::Expo: return bezier(0.16f, 1.f, 0.3f, 1.f, x);
    case Ease::Quart: return bezier(0.25f, 1.f, 0.5f, 1.f, x);
    case Ease::Soft: return bezier(0.22f, 1.f, 0.36f, 1.f, x);
    case Ease::Sweep: return bezier(0.30f, 0.06f, 0.12f, 1.f, x); // gathers, travels, settles
    case Ease::Back: return bezier(0.2f, 1.1f, 0.3f, 1.f, x);
    }
    return x;
}

// Frame clock shared by every animation, so one frame samples one instant.
struct Clock {
    static inline double t = 0;       // seconds, in even steps of the display's refresh
    static inline double frame = 0;   // the same while a frame is being drawn, else 0
    static inline float dt = 0;       // clamped frame time
    static inline float speed = 1;    // user motion speed
    static inline bool reduce = false;
    static inline bool moving = false; // something still animates this frame
};

// A value that eases to its target and restarts from wherever it is.
struct Anim {
    float from = 0, to = 0, dur = 0;
    double t0 = -1, delay = 0;
    Ease e = Ease::OutCubic;
    Anim() = default;
    Anim(float v) : from(v), to(v) {}
    float at() const {
        if (t0 < 0) return to;
        double x = (Clock::t - t0 - delay) * Clock::speed;
        if (x >= dur) return to;
        Clock::moving = true;
        return x <= 0 ? from : mixf(from, to, ease(e, float(x / dur)));
    }
    void set(float v) { from = to = v; t0 = -1; }
    void go(float v, float ms, Ease ez = Ease::OutCubic, float wait = 0) {
        if (v == to) return;
        if (Clock::reduce) return set(v);
        from = at(); to = v; dur = ms / 1000; e = ez; t0 = Clock::t; delay = wait / 1000;
    }
};

// Damped spring for anything the pointer touches directly.
struct Spring {
    float x = 0, v = 0, target = 0;
    Spring() = default;
    Spring(float s) : x(s), target(s) {}
    void snap(float s) { x = target = s; v = 0; }
    // stiffness in 1/s, damping 1 = critical
    float step(float omega = 22, float zeta = 0.72f) {
        if (Clock::reduce) { x = target; v = 0; return x; }
        float left = std::min(Clock::dt * Clock::speed, 0.1f);
        while (left > 0) {
            float h = std::min(left, 1 / 240.f);
            v += (omega * omega * (target - x) - 2 * zeta * omega * v) * h;
            x += v * h;
            left -= h;
        }
        if (std::fabs(target - x) < 0.0005f * std::max(1.f, std::fabs(target)) && std::fabs(v) < 0.005f * std::max(1.f, std::fabs(target))) { x = target; v = 0; }
        else Clock::moving = true;
        return x;
    }
};

// Critically damped travel: starts and ends softly, and a new target only bends
// the path. Solved exactly, so uneven frames cannot disturb it.
struct Glide {
    float x = 0, v = 0, to = 0, wait = 0, aim = 0; // aim trails `to`, so even the first frame is gentle
    Glide() = default;
    Glide(float s) : x(s), to(s), aim(s) {}
    void set(float s) { x = to = aim = s; v = wait = 0; }
    float at() const { return x; }
    float step(float omega, float eps = 0.03f) {
        if (Clock::reduce) { set(to); return x; }
        const float dt = Clock::dt * Clock::speed;
        if (wait > 0) { wait -= dt; Clock::moving = true; return x; }
        if (x == to && v == 0) return x;
        aim = to + (aim - to) * std::exp(-omega * 2.2f * dt);
        if (std::fabs(aim - to) < eps) aim = to;
        const float d = x - aim, m = v + omega * d, e = std::exp(-omega * dt);
        x = aim + (d + m * dt) * e; v = (v - omega * m * dt) * e;
        if (std::fabs(x - to) < eps && std::fabs(v) < eps * 30) { x = aim = to; v = 0; } else Clock::moving = true;
        return x;
    }
};

// ---- text helpers ----
inline char32_t nextCode(std::string_view s, size_t& i) {
    unsigned char c = s[i++];
    if (c < 0x80) return c;
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (!n) return 0xFFFD;
    char32_t r = c & (0x3F >> n);
    while (n-- && i < s.size() && (s[i] & 0xC0) == 0x80) r = r << 6 | (s[i++] & 0x3F);
    return r;
}
inline std::u32string toU32(std::string_view s) {
    std::u32string r;
    for (size_t i = 0; i < s.size();) r += nextCode(s, i);
    return r;
}
inline void putCode(std::string& s, char32_t c) {
    if (c < 0x80) s += char(c);
    else if (c < 0x800) { s += char(0xC0 | c >> 6); s += char(0x80 | (c & 63)); }
    else if (c < 0x10000) { s += char(0xE0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    else { s += char(0xF0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
}
inline std::string toU8(std::u32string_view s) { std::string r; for (auto c : s) putCode(r, c); return r; }
inline bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
inline std::string trim(std::string_view s) {
    while (!s.empty() && isSpace(s.front())) s.remove_prefix(1);
    while (!s.empty() && isSpace(s.back())) s.remove_suffix(1);
    return std::string(s);
}
inline std::string rtrim(std::string_view s) {
    while (!s.empty() && isSpace(s.back())) s.remove_suffix(1);
    return std::string(s);
}
inline std::string squash(std::string_view s) { // collapse whitespace and trim
    std::string r;
    for (char c : s) if (!isSpace(c)) r += c; else if (!r.empty() && r.back() != ' ') r += ' ';
    return rtrim(r);
}
inline std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
inline bool contains(std::string_view a, std::string_view b) { return a.find(b) != a.npos; }
inline std::string clockText(double s) {
    int v = std::max(0, int(s));
    char b[32];
    if (v >= 3600) snprintf(b, sizeof b, "%d:%02d:%02d", v / 3600, v / 60 % 60, v % 60);
    else snprintf(b, sizeof b, "%d:%02d", v / 60, v % 60);
    return b;
}
inline uint64_t hash64(std::string_view s) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
    return h;
}
inline std::string hex(uint64_t v) { char b[20]; snprintf(b, sizeof b, "%016llx", (unsigned long long)v); return b; }

// ---- files ----
inline std::string readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream o; o << f.rdbuf();
    return f ? o.str() : std::string();
}
inline bool writeFile(const fs::path& p, std::string_view data) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    auto tmp = p; tmp += ".part";
    { std::ofstream f(tmp, std::ios::binary); f.write(data.data(), std::streamsize(data.size())); if (!f) return false; }
    fs::rename(tmp, p, ec);
    return !ec;
}
fs::path configDir();
fs::path cacheDir();
fs::path assetPath(const std::string& name);
void runOnMain(std::function<void()> fn); // thread safe, wakes the event loop
