// No menu bar on Linux and Windows yet: the commands have keyboard shortcuts.
#include "native.hpp"

namespace axhost {
void install_menu(const std::string&, MenuHooks) {}
bool notify(const std::string&, const std::string&) { return false; }
}  // namespace axhost
