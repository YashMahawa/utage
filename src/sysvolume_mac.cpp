#include "sysvolume.hpp"
#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <algorithm>
#include <mutex>
namespace sysvolume {
static std::function<void(double)> tell;
static AudioObjectID device = kAudioObjectUnknown;
static std::mutex m;
static const AudioObjectPropertyAddress kDefault{kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
static const AudioObjectPropertyAddress kLevel{kAudioHardwareServiceDeviceProperty_VirtualMainVolume, kAudioObjectPropertyScopeOutput, kAudioObjectPropertyElementMain};
static const AudioObjectPropertyAddress kMute{kAudioDevicePropertyMute, kAudioObjectPropertyScopeOutput, kAudioObjectPropertyElementMain};
static void report() {
    AudioObjectID d; std::function<void(double)> f;
    { std::lock_guard l(m); d = device; f = tell; }
    if (!f) return;
    Float32 v = 0; UInt32 n = sizeof v, mute = 0, k = sizeof mute;
    if (d == kAudioObjectUnknown || AudioObjectGetPropertyData(d, &kLevel, 0, nullptr, &n, &v)) return f(-1); // a screen or receiver with its own knob
    if (AudioObjectGetPropertyData(d, &kMute, 0, nullptr, &k, &mute)) mute = 0;
    f(mute ? 0 : double(v));
}
static OSStatus changed(AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void*) { report(); return 0; }
static void follow() {
    AudioObjectID d = kAudioObjectUnknown; UInt32 n = sizeof d;
    AudioObjectGetPropertyData(kAudioObjectSystemObject, &kDefault, 0, nullptr, &n, &d);
    AudioObjectID old;
    { std::lock_guard l(m); old = device; device = d; }
    if (old != d) {
        for (auto* a : {&kLevel, &kMute}) {
            if (old != kAudioObjectUnknown) AudioObjectRemovePropertyListener(old, a, changed, nullptr);
            if (d != kAudioObjectUnknown) AudioObjectAddPropertyListener(d, a, changed, nullptr);
        }
    }
    report();
}
static OSStatus moved(AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void*) { follow(); return 0; }
bool watch(std::function<void(double)> f) {
    { std::lock_guard l(m); if (tell) return true; tell = std::move(f); }
    AudioObjectAddPropertyListener(kAudioObjectSystemObject, &kDefault, moved, nullptr);
    follow();
    return true;
}
void set(double v) {
    AudioObjectID d;
    { std::lock_guard l(m); d = device; }
    if (d == kAudioObjectUnknown) return;
    const Float32 f = Float32(std::clamp(v, 0.0, 1.0));
    AudioObjectSetPropertyData(d, &kLevel, 0, nullptr, sizeof f, &f);
    const UInt32 off = 0;
    if (f > 0) AudioObjectSetPropertyData(d, &kMute, 0, nullptr, sizeof off, &off);
}
void stop() {
    AudioObjectID d;
    { std::lock_guard l(m); if (!tell) return; tell = nullptr; d = device; device = kAudioObjectUnknown; }
    AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &kDefault, moved, nullptr);
    if (d != kAudioObjectUnknown) for (auto* a : {&kLevel, &kMute}) AudioObjectRemovePropertyListener(d, a, changed, nullptr);
}
}
