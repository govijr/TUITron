// The window's side of updates: checks a few seconds after starting and from the menu, asks
// before restarting, and installs at quit. The work itself is in update/updater.hpp, on a thread
// of its own so the window never waits for the network.
#pragma once

#include <SDL3/SDL.h>

#include <memory>
#include <string>

#include "config.hpp"

namespace tuihost {

class Updates {
 public:
  Updates(const UpdateConfig& config, std::string app_name, std::string app_id, std::string version);
  ~Updates();
  Updates(const Updates&) = delete;
  Updates& operator=(const Updates&) = delete;

  // Whether the app has updates at all (an [update] section). Then the menu offers a check.
  bool enabled() const { return config_.enabled(); }

  // After the window is up: the first check, a few seconds later, if the config asks for it.
  void start();
  // A check the user asked for: its answer is always shown, even "you have the newest".
  void check_now();

  // Handles the updater's own events; returns false for anything else. May set quit, to restart.
  bool handle(const SDL_Event& e, SDL_Window* window, bool& quit);

  // At exit, after the program has ended: installs an update the user accepted or put off,
  // and starts the new version if they chose to restart.
  void finish();
  // The user is signing out, and the system may end the app at any moment: no time to replace its files.
  void not_now() { install_at_exit_ = false; }

 private:
  struct Shared;
  void check(bool manual);
  void offer(SDL_Window* window, bool& quit);

  UpdateConfig config_;
  std::string name_, id_, version_;
  Uint32 event_ = 0;
  SDL_TimerID timer_ = 0;
  std::shared_ptr<Shared> shared_;
  bool install_at_exit_ = false, relaunch_ = false;
};

}  // namespace tuihost
