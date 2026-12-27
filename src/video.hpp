// Animated covers. The decoder lives in a separate library that is only
// loaded while a clip is on screen.
#pragma once
#include "util.hpp"
#include <memory>
#include <mutex>
class VideoClip {
public:
    static std::unique_ptr<VideoClip> open(const std::string& path, int maxSide);
    ~VideoClip();
    // Returns true when a new RGBA frame was copied into `out`.
    bool frame(std::vector<uint8_t>& out, int& w, int& h);
    void pause(bool p);
private:
    VideoClip() = default;
    void* handle = nullptr;
    void* state = nullptr;
};
