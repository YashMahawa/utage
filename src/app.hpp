// Shared state: which player is active, its clock, its lyrics and its cover.
#pragma once
#include "art.hpp"
#include "lyrics.hpp"
#include "media.hpp"
#include "settings.hpp"

constexpr const char* kName = "Utage";
#ifndef UTAGE_VERSION
#define UTAGE_VERSION "0"
#endif
constexpr const char* kVersion = UTAGE_VERSION;

struct App {
    App();
    LyricStore lyrics;
    ArtStore art;
    Player player;                 // the active one; empty id when nothing plays
    int trackRevision = 0;
    bool settingsDirty = false;
    double settingsAt = 0;

    void playersChanged();
    void tick();                   // ends the wait between two songs
    bool between() const { return gapAt >= 0; }
    void pick(const std::string& id); // empty = automatic
    double position() const;       // steady clock, never steps for jitter
    double length() const { return player.length; }
    bool idle() const { return player.id.empty() || (player.title.empty() && player.artist.empty()); }
    void seek(double s);
    void toggle();
    void saveTiming();             // timing corrections are remembered per song and source
    void touchSettings() { settingsDirty = true; settingsAt = now(); }
    std::string songKey, timingSource;
    void loadTiming();
    void sourceShown();            // each source brings its own timing correction
private:
    std::string trackKey;
    mutable double slew = 0, slewAt = 0;
    double gapAt = -1, gapPos = 0; // players often go blank for a moment between songs
    double seekTarget = -1, seekAt = 0;
};
extern App app;
bool openUrl(const std::string& url);
