// Global shortcut through the desktop portal (KDE, GNOME 48+). Elsewhere the
// desktop binds `utage --toggle` itself.
#include "platform.hpp"
namespace plat {
Hotkey setHotkey(const std::string&, std::function<void()>) { return Hotkey::Manual; }
void pumpHotkeys() {}
}
