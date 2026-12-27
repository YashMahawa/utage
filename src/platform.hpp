// The few things every system does its own way.
#pragma once
#include <cstdint>
#include <vector>
#include <functional>
#include <string>
struct SDL_Window;

namespace plat {
// ---- one running copy, driven by commands ----
bool send(const std::string& command, std::string& reply);                    // false: nobody is running
bool listen(std::function<std::string(const std::string&)> onCommand);         // the handler runs on the main thread
void stopListening();
// ---- windows ----
bool needsEvents();                                                            // shortcuts arrive through the window system
void afterVideo();
void presence(bool window);                                                    // show in the Dock or taskbar only with a window
void beforeVideo();                                                            // hints, before SDL video starts
SDL_Window* openOverlay(int screenChoice);                                     // full screen, above everything
void closeOverlay(SDL_Window* w);
void focusOverlay(SDL_Window* w);
// Small pictures of what the screens show, taken before the player covers them. Empty where the system does not allow it.
struct Snapshot { uint32_t display = 0; int w = 0, h = 0; std::vector<uint8_t> px; };
std::vector<Snapshot> snapshots();
void setOpaque(SDL_Window* w, bool solid);                                      // solid: the desktop below need not be drawn
// ---- global shortcut ----
enum class Hotkey { Active, Taken, Manual };                                   // Manual: bind the command in the desktop
Hotkey setHotkey(const std::string& combo, std::function<void()> pressed);
void pumpHotkeys();
// ---- life cycle ----
bool startAtLogin();
void setStartAtLogin(bool on);
bool freshBackground();                                                        // return all graphics memory to the system
bool reduceMotion();
size_t residentMemory();
}
