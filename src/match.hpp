// Finds a song in a music catalogue from whatever a player calls it.
#pragma once
#include "lyrics.hpp"
#include "net.hpp"

namespace match {
struct Reading { std::vector<std::string> titles, queries, asks; std::string all, artist, album, exact, plainest; double length = 0; bool loose = false, channel = false; }; // channel: the "artist" is an uploader or a playlist
// Searches run in rounds, best question first. Many songs are sold in their own country only, so its shop is
// asked next; the last rounds also take names that are only similar.
Reading read(const TrackInfo& t, size_t round = 0); // the last rounds accept shortened names
int fit(const Reading& r, const std::string& track, const std::string& by, const std::string& on, double length); // 0: another song
size_t rounds(const Reading& r);
std::string untagged(const std::string& title); // without @people and #topics
std::string lead(const std::string& artist); // the first of several names, or nothing when there is one
void search(const Reading& r, size_t round, BodyFn onBody); // main thread; lyrics and covers ask the same, so replies are shared
}
