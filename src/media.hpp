// What the system says is playing. One implementation per platform.
#pragma once
#include <string>
#include <vector>

struct Player {
    std::string id, name, title, artist, album, art, url, track;
    double length = 0, position = 0, stamp = 0; // position was true at `stamp`
    double started = 0;                         // when it last began playing
    double volume = -1;
    bool playing = false, canSeek = false, canNext = false, canPrev = false, canControl = true;
    int shuffle = -1, repeat = -1;              // -1 unsupported; repeat: off, all, one
};

namespace media {
void start();
void stop();
const std::vector<Player>& players();  // main thread only
void onChange();                       // implemented by the app
void playPause(const std::string& id);
void next(const std::string& id);
void previous(const std::string& id);
void seek(const std::string& id, const std::string& track, double seconds);
void setVolume(const std::string& id, double v);
void setShuffle(const std::string& id, bool on);
void setRepeat(const std::string& id, int mode);
}
