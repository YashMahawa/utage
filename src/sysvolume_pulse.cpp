#include "sysvolume.hpp"
#ifdef UTAGE_PULSE
#include <algorithm>
#include <cstdlib>
#include <pulse/pulseaudio.h>
namespace sysvolume {
static pa_threaded_mainloop* loop;
static pa_context* ctx;
static std::function<void(double)> tell;
static pa_cvolume last;
static bool muted;
static const char* sink() { const char* s = getenv("PULSE_SINK"); return s && *s ? s : "@DEFAULT_SINK@"; }
static void ask() {
    if (auto* o = pa_context_get_sink_info_by_name(ctx, sink(), [](pa_context*, const pa_sink_info* i, int end, void*) {
        if (end || !i) return;
        last = i->volume; muted = i->mute;
        if (tell) tell(muted ? 0 : std::min(1.0, double(pa_cvolume_max(&last)) / PA_VOLUME_NORM));
    }, nullptr)) pa_operation_unref(o);
}
bool watch(std::function<void(double)> changed) {
    if (loop) return true;
    tell = std::move(changed);
    loop = pa_threaded_mainloop_new();
    ctx = pa_context_new(pa_threaded_mainloop_get_api(loop), "Utage");
    pa_context_set_state_callback(ctx, [](pa_context* c, void*) {
        if (pa_context_get_state(c) != PA_CONTEXT_READY) return;
        pa_context_set_subscribe_callback(c, [](pa_context*, pa_subscription_event_type_t, uint32_t, void*) { ask(); }, nullptr);
        if (auto* o = pa_context_subscribe(c, pa_subscription_mask_t(PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SERVER), nullptr, nullptr)) pa_operation_unref(o);
        ask();
    }, nullptr);
    if (pa_context_connect(ctx, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0 || pa_threaded_mainloop_start(loop) < 0) { stop(); return false; }
    return true;
}
void set(double v) {
    if (!loop) return;
    pa_threaded_mainloop_lock(loop);
    if (pa_context_get_state(ctx) == PA_CONTEXT_READY && last.channels) {
        // Scaling keeps the balance between left and right.
        pa_cvolume c = last;
        if (pa_cvolume_max(&c) == PA_VOLUME_MUTED) pa_cvolume_set(&c, c.channels, PA_VOLUME_NORM);
        pa_cvolume_scale(&c, pa_volume_t(std::clamp(v, 0.0, 1.0) * PA_VOLUME_NORM));
        if (auto* o = pa_context_set_sink_volume_by_name(ctx, sink(), &c, nullptr, nullptr)) pa_operation_unref(o);
        if (muted && v > 0) if (auto* o = pa_context_set_sink_mute_by_name(ctx, sink(), 0, nullptr, nullptr)) pa_operation_unref(o);
    }
    pa_threaded_mainloop_unlock(loop);
}
void stop() {
    if (!loop) return;
    pa_threaded_mainloop_stop(loop);
    pa_context_disconnect(ctx); pa_context_unref(ctx);
    pa_threaded_mainloop_free(loop);
    loop = nullptr; ctx = nullptr;
}
}
#else
namespace sysvolume { bool watch(std::function<void(double)>) { return false; } void set(double) {} void stop() {} }
#endif
