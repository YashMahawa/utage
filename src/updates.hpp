// New versions: looked for once a day, downloaded in the background, checked against
// our signature and put in place while nobody is using the player.
#pragma once
#include "util.hpp"

namespace updates {
std::string sha256(const std::string& s);
enum class Stage { Idle, Checking, Current, Loading, Ready, Failed };
struct State { Stage stage = Stage::Idle; std::string version; int percent = 0; std::string problem; };
extern State state;
bool possible();                              // false for copies built from source or kept by a package manager
void start();
void tick();                                  // now and then, on the main thread
void now();                                   // look, download and install without waiting for a quiet moment
void act();                                   // the button: check, or restart into the new version
std::string label(), help();
bool ready();
bool wanted();                                // act() asked for the restart
bool install(bool window);                    // last thing the process does: put it in place and start it again
}
namespace plat {
fs::path updateTarget();                      // what is replaced; empty when this copy cannot replace itself
const char* updateFile();                     // its name in a release
bool applyUpdate(const fs::path& file, bool window);
}
