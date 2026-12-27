// Decodes a short looping clip on its own thread, one frame ahead of the clock.
#include "video_plugin.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>
using clk = std::chrono::steady_clock;
namespace {
struct Clip {
    AVFormatContext* fmt = nullptr; AVCodecContext* dec = nullptr; SwsContext* sws = nullptr;
    int stream = -1, w = 0, h = 0; double tb = 0;
    std::vector<uint8_t> ready, shown;
    bool full = false, stop = false, paused = false;
    std::mutex m; std::condition_variable cv; std::thread th;
    void run() {
        AVPacket* pkt = av_packet_alloc(); AVFrame* f = av_frame_alloc();
        std::vector<uint8_t> work(size_t(w) * h * 4);
        double base = -1, last = 0; clk::time_point zero;
        bool seen = false;
        auto show = [&]() -> bool {
            seen = true;
            const double t = (f->best_effort_timestamp == AV_NOPTS_VALUE ? 0 : double(f->best_effort_timestamp)) * tb;
            uint8_t* d[4] = {work.data()}; int ls[4] = {w * 4};
            sws = sws_getCachedContext(sws, f->width, f->height, AVPixelFormat(f->format), w, h, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
            if (!sws) return false;
            sws_scale(sws, f->data, f->linesize, 0, f->height, d, ls);
            std::unique_lock l(m);
            if (base < 0) { base = t; zero = clk::now(); }
            if (paused) { const auto at = clk::now(); cv.wait(l, [&] { return stop || !paused; }); zero += clk::now() - at; }
            last = t - base;
            cv.wait_until(l, zero + std::chrono::duration_cast<clk::duration>(std::chrono::duration<double>(last)), [&] { return stop; });
            cv.wait(l, [&] { return stop || !full; }); // nobody looking: hold here
            if (stop) return false;
            if (clk::now() - zero > std::chrono::duration<double>(last + 0.25)) zero = clk::now() - std::chrono::duration_cast<clk::duration>(std::chrono::duration<double>(last));
            work.swap(ready); full = true;
            if (work.size() != ready.size()) work.resize(ready.size());
            return true;
        };
        for (bool go = true; go;) {
            { std::lock_guard l(m); if (stop) break; }
            if (av_read_frame(fmt, pkt) < 0) {
                avcodec_send_packet(dec, nullptr);
                while (go && !avcodec_receive_frame(dec, f)) go = show();
                if (!seen) break;
                seen = false; base = -1;
                if (av_seek_frame(fmt, stream, 0, AVSEEK_FLAG_BACKWARD) < 0) break;
                avcodec_flush_buffers(dec);
                continue;
            }
            if (pkt->stream_index == stream && !avcodec_send_packet(dec, pkt)) while (go && !avcodec_receive_frame(dec, f)) go = show();
            av_packet_unref(pkt);
        }
        av_frame_free(&f); av_packet_free(&pkt);
    }
    ~Clip() {
        { std::lock_guard l(m); stop = true; }
        cv.notify_all();
        if (th.joinable()) th.join();
        sws_freeContext(sws); avcodec_free_context(&dec); avformat_close_input(&fmt);
    }
};
void* openClip(const char* path, int side) {
    av_log_set_level(AV_LOG_ERROR);
    auto* c = new Clip;
    const AVCodec* codec = nullptr;
    if (avformat_open_input(&c->fmt, path, nullptr, nullptr) || avformat_find_stream_info(c->fmt, nullptr) < 0
        || (c->stream = av_find_best_stream(c->fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0)) < 0 || !codec) { delete c; return nullptr; }
    c->dec = avcodec_alloc_context3(codec);
    auto* par = c->fmt->streams[c->stream]->codecpar;
    avcodec_parameters_to_context(c->dec, par);
    c->dec->thread_count = 2;
    if (avcodec_open2(c->dec, codec, nullptr) < 0 || par->width < 16 || par->height < 16) { delete c; return nullptr; }
    const double k = std::min(1.0, double(side) / std::min(par->width, par->height));
    c->w = std::max(16, int(par->width * k)) & ~1; c->h = std::max(16, int(par->height * k)) & ~1;
    c->tb = av_q2d(c->fmt->streams[c->stream]->time_base);
    c->th = std::thread([c] { c->run(); });
    return c;
}
void closeClip(void* p) { delete static_cast<Clip*>(p); }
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
extern "C" __attribute__((visibility("default"))) const UtageVideoApi* utage_video_api() { return &kApi; }
