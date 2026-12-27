// Animated covers through Media Foundation, part of Windows.
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wrl/client.h>
#include "video_loop.hpp"
using Microsoft::WRL::ComPtr;
// A clip is opened on one thread and played on another. Both systems stay up once started:
// shut down in between, even for a moment, they would take the open clip with them.
ThreadScope::ThreadScope() {
    static const bool up = [] { CO_MTA_USAGE_COOKIE keep; CoIncrementMTAUsage(&keep); return SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE)); }();
    (void)up;
}
ThreadScope::~ThreadScope() {}
namespace {
constexpr DWORD kVideo = DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
struct Win : Source {
    ComPtr<IMFSourceReader> reader; ComPtr<IMFMediaBuffer> buffer; ComPtr<IMF2DBuffer> flat;
    LONG pitch = 0; bool locked = false;
    void drop() { if (locked) { if (flat) flat->Unlock2D(); else buffer->Unlock(); } locked = false; flat.Reset(); buffer.Reset(); }
    bool rewind() override { drop(); PROPVARIANT at; PropVariantInit(&at); at.vt = VT_I8; at.hVal.QuadPart = 0; return SUCCEEDED(reader->SetCurrentPosition(GUID_NULL, at)); }
    const uint8_t* next(ptrdiff_t& stride, double& t) override {
        drop();
        for (;;) {
            DWORD flags = 0; LONGLONG at = 0; ComPtr<IMFSample> s;
            if (FAILED(reader->ReadSample(kVideo, 0, nullptr, &flags, &at, &s)) || (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM))) return nullptr;
            if (!s) continue;
            BYTE* p = nullptr; LONG step = 0;
            // One buffer keeps the picture's own row order; joining several does not.
            DWORD n = 0; s->GetBufferCount(&n);
            if (FAILED(n == 1 ? s->GetBufferByIndex(0, &buffer) : s->ConvertToContiguousBuffer(&buffer))) return nullptr;
            if (SUCCEEDED(buffer.As(&flat)) && SUCCEEDED(flat->Lock2D(&p, &step))) { locked = true; stride = step; }
            else {
                flat.Reset(); DWORD size = 0;
                if (FAILED(buffer->Lock(&p, nullptr, &size))) return nullptr;
                locked = true;
                if (size < DWORD(std::abs(pitch)) * DWORD(h)) return nullptr;
                stride = pitch; if (pitch < 0) p += ptrdiff_t(-pitch) * (h - 1);
            }
            t = double(at) / 1e7;
            return p;
        }
    }
    ~Win() override { drop(); }
};
}
std::unique_ptr<Source> openSource(const char* path) {
    auto s = std::make_unique<Win>();
    wchar_t wide[1024];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 1024)) return nullptr;
    ComPtr<IMFAttributes> opt;
    if (FAILED(MFCreateAttributes(&opt, 1))) return nullptr;
    opt->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    if (FAILED(MFCreateSourceReaderFromURL(wide, opt.Get(), &s->reader))) return nullptr;
    s->reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    s->reader->SetStreamSelection(kVideo, TRUE);
    ComPtr<IMFMediaType> want, got;
    if (FAILED(MFCreateMediaType(&want))) return nullptr;
    want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); want->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (FAILED(s->reader->SetCurrentMediaType(kVideo, nullptr, want.Get())) || FAILED(s->reader->GetCurrentMediaType(kVideo, &got))) return nullptr;
    UINT32 w = 0, h = 0, step = 0;
    if (FAILED(MFGetAttributeSize(got.Get(), MF_MT_FRAME_SIZE, &w, &h))) return nullptr;
    s->w = int(w); s->h = int(h);
    s->pitch = SUCCEEDED(got->GetUINT32(MF_MT_DEFAULT_STRIDE, &step)) ? LONG(INT32(step)) : LONG(w * 4);
    return s;
}
extern "C" __declspec(dllexport) const UtageVideoApi* utage_video_api() { return &kApi; }
