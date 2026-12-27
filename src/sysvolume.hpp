// The computer's own volume, for players that cannot change theirs.
#pragma once
#include <functional>
namespace sysvolume {
bool watch(std::function<void(double)> changed); // called from another thread, 0..1
void set(double v);
void stop();
}
