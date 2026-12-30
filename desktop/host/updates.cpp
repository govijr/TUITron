#include "updates.hpp"

#include <cstdio>
#include <mutex>
#include <optional>
#include <thread>

#include "updater.hpp"

namespace tuihost {

namespace {
enum Code : Sint32 { kTimer = 1, kDone = 2 };
constexpr Uint32 kFirstCheckMs = 5000;
}  // namespace

// What the check's thread and the window share. The thread may outlive the window (a download
// when the user quits), so it holds this, not the Updates.
struct Updates::Shared {
  std::mutex mu;
  bool alive = true;  // false once the window has gone: then nothing is pushed to SDL
  bool running = false, manual = false;
  update::Outcome outcome = update::Outcome::UpToDate;
  std::string message;
  std::optional<update::Prepared> prepared;
  std::optional<update::Settings> settings;
  Uint32 event = 0;

  void push(Sint32 code) {
    std::lock_guard lock(mu);
    if (!alive) return;
    SDL_Event e{};
    e.type = event;
    e.user.code = code;
    SDL_PushEvent(&e);
  }
};

Updates::Updates(const UpdateConfig& config, std::string app_name, std::string app_id, std::string version)
    : config_(config), name_(std::move(app_name)), id_(std::move(app_id)), version_(std::move(version)), shared_(std::make_shared<Shared>()) {
  if (enabled()) event_ = shared_->event = SDL_RegisterEvents(1);
}

Updates::~Updates() {
  if (timer_) SDL_RemoveTimer(timer_);
  std::lock_guard lock(shared_->mu);
  shared_->alive = false;
}

void Updates::start() {
  if (enabled())
    if (std::string why; const auto app = update::current_app(why)) update::clean_up(*app);
  if (!enabled() || !config_.check_on_start) return;
  timer_ = SDL_AddTimer(
      kFirstCheckMs,
      [](void* user, SDL_TimerID, Uint32) -> Uint32 {
        static_cast<Shared*>(user)->push(kTimer);
        return 0;
      },
      shared_.get());
}

void Updates::check_now() { check(true); }

void Updates::check(bool manual) {
  if (!enabled()) return;
  std::string why;
  const auto app = update::current_app(why);
  {
    std::lock_guard lock(shared_->mu);
    if (manual) shared_->manual = true;
    if (shared_->running) return;  // its answer is shown when it comes
    if (shared_->prepared || !app) {
      // Already downloaded: ask again. Or this build can't update itself: say why.
      shared_->outcome = shared_->prepared ? update::Outcome::Ready : update::Outcome::Failed;
      if (!app) shared_->message = name_ + " can't update itself: " + why + ".";
    } else {
      update::Settings s;
      s.feed_url = config_.feed;
      s.public_key = config_.public_key;
      s.app_id = id_;
      s.version = version_;
      s.app = *app;
      shared_->running = true;
      shared_->settings = s;
      std::thread([shared = shared_, s] {
        update::Prepared p;
        std::string message;
        const update::Outcome outcome = update::prepare(s, p, message);
        {
          std::lock_guard lock(shared->mu);
          shared->running = false;
          shared->outcome = outcome;
          shared->message = message;
          if (outcome == update::Outcome::Ready) shared->prepared = p;
        }
        shared->push(kDone);
      }).detach();
      return;
    }
  }
  shared_->push(kDone);
}

bool Updates::handle(const SDL_Event& e, SDL_Window* window, bool& quit) {
  if (!enabled() || e.type != event_) return false;
  if (e.user.code == kTimer) {
    timer_ = 0;
    check(false);
    return true;
  }
  update::Outcome outcome;
  std::string message;
  bool manual;
  {
    std::lock_guard lock(shared_->mu);
    outcome = shared_->outcome, message = shared_->message, manual = shared_->manual;
    shared_->manual = false;
  }
  if (outcome == update::Outcome::Ready) {
    offer(window, quit);
  } else if (manual) {
    const bool ok = outcome == update::Outcome::UpToDate;
    SDL_ShowSimpleMessageBox(ok ? SDL_MESSAGEBOX_INFORMATION : SDL_MESSAGEBOX_WARNING, ok ? "No updates" : "Couldn't update",
                             message.c_str(), window);
  } else if (outcome == update::Outcome::Failed) {
    std::fprintf(stderr, "tuitron-host: update: %s\n", message.c_str());  // a background check fails quietly
  }
  return true;
}

void Updates::offer(SDL_Window* window, bool& quit) {
  std::string version, notes;
  {
    std::lock_guard lock(shared_->mu);
    if (!shared_->prepared) return;
    version = shared_->prepared->version, notes = shared_->prepared->notes;
  }
  if (install_at_exit_) return;  // already asked, and put off: it installs when the app quits
  std::string text = name_ + " " + version + " is ready to install. You have " + version_ + ".";
  if (!notes.empty()) text += "\n\n" + notes;
  text += "\n\nRestart now, or it will be installed when you quit.";
  const SDL_MessageBoxButtonData buttons[] = {
      {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Later"},
      {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Restart Now"},
  };
  const std::string title = "Update " + name_;
  SDL_MessageBoxData box{};
  box.flags = SDL_MESSAGEBOX_INFORMATION;
  box.window = window;
  box.title = title.c_str();
  box.message = text.c_str();
  box.numbuttons = 2;
  box.buttons = buttons;
  int chosen = 0;
  SDL_ShowMessageBox(&box, &chosen);
  install_at_exit_ = true;
  if (chosen == 1) relaunch_ = quit = true;
}

void Updates::finish() {
  if (!install_at_exit_) return;
  std::optional<update::Prepared> p;
  std::optional<update::Settings> s;
  {
    std::lock_guard lock(shared_->mu);
    p = shared_->prepared, s = shared_->settings;
  }
  if (!p || !s) return;
  std::string error;
  if (!update::install(*s, *p, error)) {
    const std::string text = "The update couldn't be installed: " + error;
    std::fprintf(stderr, "tuitron-host: %s\n", text.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Couldn't update", text.c_str(), nullptr);
    update::discard(*p);
    return;
  }
  if (relaunch_ && !update::relaunch(s->app)) std::fprintf(stderr, "tuitron-host: updated, but couldn't start the new version\n");
}

}  // namespace tuihost
