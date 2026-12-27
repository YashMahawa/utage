#include "win.hpp"
#include "sysvolume.hpp"
#include <algorithm>
#include <atomic>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <mutex>
#include <wrl/client.h>
#include <wrl/implements.h>
using namespace Microsoft::WRL;
namespace sysvolume {
static std::mutex m;
static std::function<void(double)> tell;
static ComPtr<IMMDeviceEnumerator> devices;
static ComPtr<IAudioEndpointVolume> level;
static void say(double v) { std::function<void(double)> f; { std::lock_guard l(m); f = tell; } if (f) f(v); }
static void follow();
struct Watch : RuntimeClass<RuntimeClassFlags<ClassicCom>, IAudioEndpointVolumeCallback, IMMNotificationClient> {
    HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA d) override { say(d->bMuted ? 0 : double(d->fMasterVolume)); return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow f, ERole r, LPCWSTR) override { if (f == eRender && r == eMultimedia) follow(); return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
};
static ComPtr<Watch> watcher;
static void follow() {
    ComPtr<IMMDevice> d; ComPtr<IAudioEndpointVolume> v, old;
    if (devices && SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &d))) d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(v.GetAddressOf()));
    { std::lock_guard l(m); old = level; level = v; }
    if (v) v->RegisterControlChangeNotify(watcher.Get());
    float f = 0; BOOL mute = FALSE;
    if (!v || FAILED(v->GetMasterVolumeLevelScalar(&f))) return say(-1);
    v->GetMute(&mute);
    say(mute ? 0 : double(f));
}
bool watch(std::function<void(double)> changed) {
    { std::lock_guard l(m); if (tell) return true; tell = std::move(changed); }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); // harmless when the thread already chose
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices)))) { std::lock_guard l(m); tell = nullptr; return false; }
    watcher = Make<Watch>();
    devices->RegisterEndpointNotificationCallback(watcher.Get());
    follow();
    return true;
}
void set(double v) {
    ComPtr<IAudioEndpointVolume> l;
    { std::lock_guard g(m); l = level; }
    if (!l) return;
    l->SetMasterVolumeLevelScalar(float(std::clamp(v, 0.0, 1.0)), nullptr);
    if (v > 0) l->SetMute(FALSE, nullptr);
}
void stop() {
    ComPtr<IAudioEndpointVolume> l;
    { std::lock_guard g(m); if (!tell) return; tell = nullptr; l = level; level.Reset(); }
    if (l) l->UnregisterControlChangeNotify(watcher.Get());
    if (devices) devices->UnregisterEndpointNotificationCallback(watcher.Get());
    devices.Reset(); watcher.Reset();
}
}
