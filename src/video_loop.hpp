// A short clip that loops on its own thread, one frame ahead of the clock.
// Each system only has to deliver decoded BGRA pictures.
#pragma once
#include "video_plugin.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
struct Source {
    int w = 0, h = 0;
    virtual ~Source() = default;
    // The next picture, valid until the following call; null at the end.
    virtual const uint8_t* next(ptrdiff_t& stride, double& seconds) = 0;
    virtual bool rewind() = 0;
};
std::unique_ptr<Source> openSource(const char* path); // may be called on any thread
struct ThreadScope { ThreadScope(); ~ThreadScope(); }; // what the system needs around decoding

namespace {
using clk = std::chrono::steady_clock;
struct Clip {
    std::unique_ptr<Source> src;
    int w = 0, h = 0;
    std::vector<uint8_t> ready, shown;
    bool full = false, stop = false, paused = false;
    std::mutex m; std::condition_variable cv; std::thread th;
    static clk::duration secs(double s) { return std::chrono::duration_cast<clk::duration>(std::chrono::duration<double>(s)); }
    void copy(const uint8_t* p, ptrdiff_t stride, uint8_t* o) const {
        if (w == src->w && h == src->h) {
            for (int y = 0; y < h; y++) { const uint8_t* s = p + y * stride; for (int x = 0; x < w; x++, s += 4, o += 4) { o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; o[3] = 255; } }
            return;
        }
        std::vector<int> at(static_cast<size_t>(w)), part(static_cast<size_t>(w));
        auto pick = [](int i, int n, int from, int& f) { const double v = std::max(0.0, (i + 0.5) * from / n - 0.5); int k = std::min(int(v), from - 2); f = int((v - k) * 256); if (f > 256) f = 256; return k; };
        for (int x = 0; x < w; x++) at[size_t(x)] = pick(x, w, src->w, part[size_t(x)]);
        for (int y = 0; y < h; y++) {
            int fy; const int sy = pick(y, h, src->h, fy);
            const uint8_t* a = p + sy * stride, *b = a + stride;
            for (int x = 0; x < w; x++, o += 4) {
                const int i = at[size_t(x)] * 4, fx = part[size_t(x)];
                for (int c = 0; c < 3; c++) { const int u = a[i + c] * (256 - fx) + a[i + 4 + c] * fx, v = b[i + c] * (256 - fx) + b[i + 4 + c] * fx; o[2 - c] = uint8_t((u * (256 - fy) + v * fy + 32768) >> 16); }
                o[3] = 255;
            }
        }
    }
    void run() {
        ThreadScope scope;
        std::vector<uint8_t> work(size_t(w) * size_t(h) * 4);
        double base = -1; clk::time_point zero;
        for (bool seen = false;;) {
            { std::lock_guard l(m); if (stop) return; }
            ptrdiff_t stride = 0; double t = 0;
            const uint8_t* p = src->next(stride, t);
            if (!p) { if (!seen || !src->rewind()) return; seen = false; base = -1; continue; }
            seen = true;
            copy(p, stride, work.data());
            std::unique_lock l(m);
            if (base < 0) { base = t; zero = clk::now(); }
            if (paused) { const auto from = clk::now(); cv.wait(l, [&] { return stop || !paused; }); zero += clk::now() - from; }
            const auto due = secs(t - base);
            cv.wait_until(l, zero + due, [&] { return stop; });
            cv.wait(l, [&] { return stop || !full; }); // nobody looking: hold here
            if (stop) return;
            if (clk::now() - zero > due + secs(0.25)) zero = clk::now() - due;
            work.swap(ready); full = true;
            if (work.size() != ready.size()) work.resize(ready.size());
        }
    }
    ~Clip() {
        { std::lock_guard l(m); stop = true; }
        cv.notify_all();
        if (th.joinable()) th.join();
    }
};
void* openClip(const char* path, int side) {
    ThreadScope scope;
    auto c = std::make_unique<Clip>();
    c->src = openSource(path);
    if (!c->src || c->src->w < 16 || c->src->h < 16) return nullptr;
    // A little larger than needed is left alone: shrinking by so little costs more than it shows.
    double k = std::min(1.0, double(side) / std::min(c->src->w, c->src->h));
    if (k > 0.8) k = 1;
    c->w = std::max(16, int(c->src->w * k)); c->h = std::max(16, int(c->src->h * k));
    Clip* raw = c.release();
    raw->th = std::thread([raw] { raw->run(); });
    return raw;
}
void closeClip(void* p) { ThreadScope scope; delete static_cast<Clip*>(p); }
const uint8_t* frameOf(void* p, int* w, int* h) {
    auto* c = static_cast<Clip*>(p);
    std::lock_guard l(c->m);
    if (!c->full) return nullptr;
    c->shown.swap(c->ready); c->full = false;
    if (c->ready.size() != c->shown.size()) c->ready.resize(c->shown.size());
    c->cv.notify_all();
    *w = c->w; *h = c->h;
    return c->shown.data();
}
void doneWith(void*) {}
void pauseClip(void* p, int on) { auto* c = static_cast<Clip*>(p); { std::lock_guard l(c->m); if (c->paused == bool(on)) return; c->paused = on; } c->cv.notify_all(); }
const UtageVideoApi kApi{openClip, closeClip, frameOf, doneWith, pauseClip};
}
