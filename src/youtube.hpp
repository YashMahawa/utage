// Videos often open with a scene or stop the song half-way. This finds the video that is playing and
// moves the lyrics of the album version to where the words are sung in it.
#pragma once
#include "lyrics.hpp"

namespace yt {
struct Video {
    std::string id;
    std::vector<Lines> captions;                    // seconds, best guess first
    bool own = false;                               // the first is in the language that is sung
    std::vector<std::pair<double, double>> quiet;   // parts without the song
};
std::string idOf(const std::string& url);
void look(const TrackInfo& t, std::function<void(Video)> done);   // answers on the main thread, always
bool align(Lines& lines, double length, const Video& v, double videoLength, const std::string& name);
Lines parseCaptions(const std::string& json3);
}
