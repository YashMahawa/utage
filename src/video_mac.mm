// Animated covers through AVFoundation, which decodes them on the media engine.
#import <AVFoundation/AVFoundation.h>
#include "video_loop.hpp"
ThreadScope::ThreadScope() {}
ThreadScope::~ThreadScope() {}
namespace {
struct Mac : Source {
    AVURLAsset* asset; AVAssetTrack* track; AVAssetReader* reader; AVAssetReaderTrackOutput* out;
    CMSampleBufferRef held = nullptr;
    void drop() { if (held) { CVPixelBufferUnlockBaseAddress(CMSampleBufferGetImageBuffer(held), kCVPixelBufferLock_ReadOnly); CFRelease(held); held = nullptr; } }
    bool rewind() override {
        @autoreleasepool {
            drop();
            [reader cancelReading];
            reader = [AVAssetReader assetReaderWithAsset:asset error:nil];
            if (!reader) return false;
            out = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:track outputSettings:@{(id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA)}];
            out.alwaysCopiesSampleData = NO;
            if (![reader canAddOutput:out]) return false;
            [reader addOutput:out];
            return [reader startReading];
        }
    }
    const uint8_t* next(ptrdiff_t& stride, double& t) override {
        @autoreleasepool {
            drop();
            while (CMSampleBufferRef s = [out copyNextSampleBuffer]) {
                CVImageBufferRef px = CMSampleBufferGetImageBuffer(s);
                if (!px || int(CVPixelBufferGetWidth(px)) != w || int(CVPixelBufferGetHeight(px)) != h) { CFRelease(s); continue; }
                held = s;
                CVPixelBufferLockBaseAddress(px, kCVPixelBufferLock_ReadOnly);
                stride = ptrdiff_t(CVPixelBufferGetBytesPerRow(px));
                t = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(s));
                return static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(px));
            }
            return nullptr;
        }
    }
    ~Mac() override { @autoreleasepool { drop(); [reader cancelReading]; } }
};
}
std::unique_ptr<Source> openSource(const char* path) {
    @autoreleasepool {
        auto s = std::make_unique<Mac>();
        s->asset = [AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:@(path)] options:nil];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        s->track = [s->asset tracksWithMediaType:AVMediaTypeVideo].firstObject;
#pragma clang diagnostic pop
        if (!s->track) return nullptr;
        s->w = int(s->track.naturalSize.width); s->h = int(s->track.naturalSize.height);
        if (!s->rewind()) return nullptr;
        return s;
    }
}
extern "C" __attribute__((visibility("default"))) const UtageVideoApi* utage_video_api() { return &kApi; }
