// The environment the user's login shell sets up (PATH from .zprofile, .zshrc, .bash_profile...).
// Apps opened from the Dock or a file manager don't get it, so installed tools aren't found.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace tuihost {

// Runs $SHELL as an interactive login shell and returns the variables it sets, minus ones that
// describe the shell or terminal itself. Empty on Windows, or if the shell fails (error says why).
std::vector<std::pair<std::string, std::string>> login_shell_env(std::string& error);

}  // namespace tuihost
