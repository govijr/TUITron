// axtui-host: runs a terminal UI program in a desktop window, with no terminal app.
//
//   axtui-host [options] [--] program [args...]
//   axtui-host --config axtui.toml [options]
//
// With neither, it runs the app bundled with it, described by axtui.toml in its resources folder
// (Contents/Resources in a macOS app, beside the executable elsewhere). `axtui build` makes those.

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "config.hpp"
#include "input.hpp"
#include "renderer.hpp"
#include "session.hpp"
#include "shell_env.hpp"

using namespace axhost;

namespace {

constexpr const char* kVersion = "0.1.0";

// AXTUI_HOST_LOG=path writes input events and the bytes sent for them, for debugging.
FILE* g_log = nullptr;

void log_bytes(const char* what, const std::string& bytes) {
  if (!g_log) return;
  std::string shown;
  for (unsigned char c : bytes) {
    if (c == 0x1b) shown += "\\e";
    else if (c < 0x20 || c == 0x7f) {
      char b[8];
      std::snprintf(b, sizeof b, "\\x%02x", c);
      shown += b;
    } else shown += static_cast<char>(c);
  }
  std::fprintf(g_log, "%8llu %s: %s\n", static_cast<unsigned long long>(SDL_GetTicks()), what, shown.c_str());
  std::fflush(g_log);
}

struct Options {
  std::vector<std::string> argv;
  std::string title, cwd, id = "dev.axtui.host", version = kVersion;
  bool lock_title = false, shell_env = false;
  std::map<std::string, std::string> env;
  FontSpec font;
  uint16_t cols = 100, rows = 32;
  float padding = 4;  // points
  Rgb background{0x16, 0x16, 0x1a}, foreground{0xe6, 0xe6, 0xe6};
};

void usage() {
  std::printf(
      "axtui-host %s: runs a terminal UI program in its own window.\n\n"
      "usage: axtui-host [options] [--] program [args...]\n"
      "       axtui-host --config axtui.toml [options]\n\n"
      "  --config FILE       read the app's settings from an axtui.toml\n"
      "  --title TEXT        window title (default: the program's name)\n"
      "  --font PATH         a monospace .ttf, .otf or .ttc font\n"
      "  --font-size POINTS  default 13\n"
      "  --size COLSxROWS    starting size in cells, default 100x32\n"
      "  --padding POINTS    space around the grid, default 4\n"
      "  --background RRGGBB, --foreground RRGGBB\n"
      "  --cwd DIR           the program's working directory\n"
      "  --shell-env         take PATH and the rest from the login shell\n\n"
      "With neither a program nor --config, runs the app bundled with it (axtui.toml).\n",
      kVersion);
}

bool parse_hex(const char* s, Rgb& out) {
  if (*s == '#') ++s;
  unsigned v = 0;
  if (std::strlen(s) != 6 || std::sscanf(s, "%6x", &v) != 1) return false;
  out = {static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)};
  return true;
}

void fail(const std::string& message) {
  std::fprintf(stderr, "axtui-host: %s\n", message.c_str());
  // Launched from the Dock or a file manager there's no terminal to print to.
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Couldn't start", message.c_str(), nullptr);
}

std::string home_dir() {
  if (const char* home = SDL_getenv("HOME")) return home;
  if (const char* profile = SDL_getenv("USERPROFILE")) return profile;
  return {};
}

void apply(const AppConfig& c, Options& o) {
  o.argv = c.argv();
  o.title = c.window.title.empty() ? c.name : c.window.title;
  o.lock_title = c.window.lock_title;
  o.id = c.id;
  o.version = c.version;
  o.shell_env = c.shell_env;
  o.env = c.env;
  o.font.path = c.window.font.string();
  o.font.points = c.window.font_size;
  o.cols = c.window.cols, o.rows = c.window.rows;
  o.padding = c.window.padding;
  parse_hex(c.window.background.c_str(), o.background);
  parse_hex(c.window.foreground.c_str(), o.foreground);
  if (c.cwd == "home") o.cwd = home_dir();  // apps opened from the Dock start in /, which no program expects
  else if (c.cwd == "app") o.cwd = c.exec.parent_path().string();
  else o.cwd = c.cwd;
}

std::optional<Options> parse(int argc, char** argv) {
  Options o;
  auto die = [](const std::string& message) -> std::optional<Options> {
    fail(message);
    return std::nullopt;
  };

  // The config comes first, so flags can override it.
  std::string config_path;
  bool has_program = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--") {
      has_program = i + 1 < argc;
      break;
    }
    if (a == "--config" && i + 1 < argc) config_path = argv[++i];
    else if (a.rfind("--", 0) == 0 && a != "--shell-env" && a != "--help" && a != "--version") ++i;  // skip the flag's value
    else if (a[0] != '-') {
      has_program = true;
      break;
    }
  }
  if (config_path.empty() && !has_program) {
    const char* base = SDL_GetBasePath();
    const auto bundled = std::filesystem::path(base ? base : "") / "axtui.toml";
    std::error_code ec;
    if (std::filesystem::exists(bundled, ec)) config_path = bundled.string();
  }
  if (!config_path.empty()) {
    std::string error;
    const auto config = load_config(config_path, error);
    if (!config) return die(error);
    apply(*config, o);
  }

  int i = 1;
  for (; i < argc; ++i) {
    const std::string a = argv[i];
    auto value = [&]() -> const char* {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "axtui-host: %s needs a value\n", a.c_str());
        std::exit(2);
      }
      return argv[++i];
    };
    if (a == "--") {
      ++i;
      break;
    } else if (a == "-h" || a == "--help") {
      usage();
      std::exit(0);
    } else if (a == "--version") {
      std::printf("axtui-host %s\n", kVersion);
      std::exit(0);
    } else if (a == "--config") value();
    else if (a == "--title") o.title = value();
    else if (a == "--font") o.font.path = value();
    else if (a == "--font-size") o.font.points = std::clamp(static_cast<float>(std::atof(value())), 4.0f, 96.0f);
    else if (a == "--padding") o.padding = std::max(0.0f, static_cast<float>(std::atof(value())));
    else if (a == "--cwd") o.cwd = value();
    else if (a == "--shell-env") o.shell_env = true;
    else if (a == "--size") {
      unsigned c = 0, r = 0;
      if (std::sscanf(value(), "%ux%u", &c, &r) == 2 && c >= 2 && r >= 1) o.cols = static_cast<uint16_t>(c), o.rows = static_cast<uint16_t>(r);
    } else if (a == "--background" || a == "--foreground") {
      if (!parse_hex(value(), a == "--background" ? o.background : o.foreground)) {
        std::fprintf(stderr, "axtui-host: %s takes a colour like 1e1e24\n", a.c_str());
        return std::nullopt;
      }
    } else if (a.rfind("-", 0) == 0 && a.size() > 1) {
      // macOS adds -psn_... when launched by Finder on old systems.
      if (a.rfind("-psn_", 0) == 0) continue;
      std::fprintf(stderr, "axtui-host: unknown option %s\n", a.c_str());
      return std::nullopt;
    } else break;
  }
  if (i < argc) {
    o.argv.assign(argv + i, argv + argc);
    if (config_path.empty()) o.title = o.title.empty() ? std::filesystem::path(o.argv[0]).filename().string() : o.title;
  }
  if (o.argv.empty()) {
    usage();
    return std::nullopt;
  }
  if (o.title.empty()) o.title = std::filesystem::path(o.argv[0]).filename().string();
  return o;
}

SpawnOptions spawn_options(const Options& o) {
  SpawnOptions s;
  s.argv = o.argv;
  s.cwd = o.cwd;
  if (o.shell_env) {
    // Apps opened from the Dock get a minimal environment (PATH=/usr/bin:/bin:...). Take the one
    // the user's shell would set up, so installed tools are found.
    std::string error;
    for (auto& kv : login_shell_env(error)) s.env.push_back(std::move(kv));
    if (!error.empty()) std::fprintf(stderr, "axtui-host: %s\n", error.c_str());
  }
  s.env.insert(s.env.end(), {{"TERM", "xterm-256color"}, {"COLORTERM", "truecolor"}, {"TERM_PROGRAM", "axtui-host"}, {"TERM_PROGRAM_VERSION", kVersion}});
  const bool has_locale = SDL_getenv("LANG") || SDL_getenv("LC_ALL") || SDL_getenv("LC_CTYPE") ||
                          std::any_of(s.env.begin(), s.env.end(), [](const auto& kv) { return kv.first == "LANG" || kv.first == "LC_ALL" || kv.first == "LC_CTYPE"; });
  if (!has_locale) s.env.push_back({"LANG", "en_US.UTF-8"});
  for (const auto& kv : o.env) s.env.push_back(kv);  // the app's own settings win
  // The window is local, whatever started the host.
  s.unset_env = {"TMUX", "STY", "SSH_CONNECTION", "SSH_CLIENT", "SSH_TTY", "TERM_SESSION_ID", "KITTY_WINDOW_ID", "WINDOWID"};
  return s;
}

class App {
 public:
  explicit App(Options o) : o_(std::move(o)) {}

  int run() {
    SDL_SetAppMetadata(o_.title.c_str(), o_.version.c_str(), o_.id.c_str());
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) return fail_with(std::string("SDL_Init: ") + SDL_GetError());
    if (!TTF_Init()) return fail_with(std::string("TTF_Init: ") + SDL_GetError());

    window_ = SDL_CreateWindow(o_.title.c_str(), 800, 600, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    if (!window_) return fail_with(std::string("SDL_CreateWindow: ") + SDL_GetError());
    sdl_ = SDL_CreateRenderer(window_, nullptr);
    if (!sdl_) return fail_with(std::string("SDL_CreateRenderer: ") + SDL_GetError());
    SDL_SetRenderVSync(sdl_, 1);

    renderer_ = std::make_unique<Renderer>(sdl_, o_.font);
    if (std::string error; !renderer_->set_scale(SDL_GetWindowDisplayScale(window_), error)) return fail_with(error);
    default_points_ = o_.font.points;

    // Size the window to the requested grid.
    const float display = SDL_GetWindowDisplayScale(window_), density = SDL_GetWindowPixelDensity(window_);
    const float pad = std::round(o_.padding * display);
    const int w = static_cast<int>(std::ceil((o_.cols * renderer_->cell_w() + 2 * pad) / density));
    const int h = static_cast<int>(std::ceil((o_.rows * renderer_->cell_h() + 2 * pad) / density));
    SDL_SetWindowSize(window_, w, h);
    SDL_SetWindowMinimumSize(window_, static_cast<int>(20 * renderer_->cell_w() / density), static_cast<int>(4 * renderer_->cell_h() / density));
    SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    relayout();

    wake_event_ = SDL_RegisterEvents(1);
    Session::Hooks hooks;
    const Uint32 wake = wake_event_;
    hooks.wake = [wake] {
      SDL_Event e{};
      e.type = wake;
      SDL_PushEvent(&e);
    };
    hooks.title_changed = [this] { title_changed_ = true; };
    session_ = std::make_unique<Session>(layout_.grid, o_.background, o_.foreground, hooks);
    if (std::string error; !session_->start(spawn_options(o_), error)) return fail_with(error);

    SDL_ShowWindow(window_);
    SDL_StartTextInput(window_);
    loop();

    const int code = session_->exit_code();
    session_.reset();
    renderer_.reset();
    SDL_DestroyRenderer(sdl_);
    SDL_DestroyWindow(window_);
    TTF_Quit();
    SDL_Quit();
    return code;
  }

 private:
  int fail_with(const std::string& message) {
    fail(message);
    SDL_Quit();
    return 1;
  }

  void relayout() {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    const int pad = static_cast<int>(std::round(o_.padding * SDL_GetWindowDisplayScale(window_)));
    Grid g;
    g.cell_w = renderer_->cell_w();
    g.cell_h = renderer_->cell_h();
    g.cols = static_cast<uint16_t>(std::max(1, (w - 2 * pad) / static_cast<int>(g.cell_w)));
    g.rows = static_cast<uint16_t>(std::max(1, (h - 2 * pad) / static_cast<int>(g.cell_h)));
    layout_.width = w;
    layout_.height = h;
    layout_.grid = g;
    // Centre the grid; what's left over becomes an even border.
    layout_.left = std::max(0, (w - static_cast<int>(g.cols * g.cell_w)) / 2);
    layout_.top = std::max(0, (h - static_cast<int>(g.rows * g.cell_h)) / 2);
    if (session_) session_->resize(g);
    dirty_ = true;
  }

  void zoom(float points) {
    renderer_->set_points(std::clamp(points, 6.0f, 72.0f));
    std::string error;
    renderer_->set_scale(SDL_GetWindowDisplayScale(window_), error);
    relayout();
  }

  void send(const std::string& bytes) {
    log_bytes("send", bytes);
    if (bytes.empty()) return;
    session_->send(bytes);
  }

  void scroll_to_bottom() {
    GhosttyTerminalScrollViewport bottom{};
    bottom.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_BOTTOM;
    ghostty_terminal_scroll_viewport(session_->terminal(), bottom);
  }

  float to_pixels(float v) const { return v * SDL_GetWindowPixelDensity(window_); }

  // Where a click happened, in window coordinates. SDL stamps button events with the last
  // pointer position it saw, but a window in the background gets no hover events, so the first
  // click on it would land wherever the pointer last left the window. Ask the OS instead.
  void click_position(const SDL_MouseButtonEvent& e, float& x, float& y) const {
    x = e.x, y = e.y;
#if defined(__APPLE__) || defined(_WIN32)
    float gx = 0, gy = 0;
    int wx = 0, wy = 0;
    SDL_GetGlobalMouseState(&gx, &gy);
    if (SDL_GetWindowPosition(window_, &wx, &wy)) {
      int ww = 0, wh = 0;
      SDL_GetWindowSize(window_, &ww, &wh);
      const float lx = gx - static_cast<float>(wx), ly = gy - static_cast<float>(wy);
      if (lx >= 0 && ly >= 0 && lx < static_cast<float>(ww) && ly < static_cast<float>(wh)) x = lx, y = ly;
    }
#endif
  }

  // Shortcuts the window handles itself. Cmd on macOS, Ctrl+Shift elsewhere.
  bool shortcut(const SDL_KeyboardEvent& e) {
#if defined(__APPLE__)
    const bool primary = (e.mod & SDL_KMOD_GUI) && !(e.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT));
#else
    const bool primary = (e.mod & SDL_KMOD_CTRL) && (e.mod & SDL_KMOD_SHIFT) && !(e.mod & SDL_KMOD_ALT);
#endif
    if (!primary || !e.down) return false;
    switch (e.key) {
      case SDLK_Q:
      case SDLK_W:
        quit_ = true;
        return true;
      case SDLK_V:
        if (char* text = SDL_GetClipboardText()) {
          scroll_to_bottom();
          send(input_.paste(session_->terminal(), text));
          SDL_free(text);
        }
        return true;
      case SDLK_C:
        return true;  // copying needs selection, which isn't there yet
      case SDLK_EQUALS:
      case SDLK_PLUS:
        zoom(renderer_->points() + 1);
        return true;
      case SDLK_MINUS:
        zoom(renderer_->points() - 1);
        return true;
      case SDLK_0:
        zoom(default_points_);
        return true;
      default:
        return false;
    }
  }

  void flush_pending() {
    if (!pending_) return;
    send(input_.key(session_->terminal(), *pending_, ""));
    pending_.reset();
  }

  void handle(const SDL_Event& e) {
    GhosttyTerminal term = session_->terminal();
    if (g_log && e.type != wake_event_) std::fprintf(g_log, "%8llu event 0x%x\n", static_cast<unsigned long long>(SDL_GetTicks()), e.type);
    switch (e.type) {
      case SDL_EVENT_QUIT:
      case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        quit_ = true;
        break;
      case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        relayout();
        break;
      case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        zoom(renderer_->points());
        break;
      case SDL_EVENT_WINDOW_EXPOSED:
        dirty_ = true;
        break;
      case SDL_EVENT_WINDOW_FOCUS_GAINED:
      case SDL_EVENT_WINDOW_FOCUS_LOST:
        focused_ = e.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
        send(input_.focus(term, focused_));
        dirty_ = true;
        break;
      case SDL_EVENT_KEY_DOWN:
        flush_pending();
        if (shortcut(e.key)) break;
        scroll_to_bottom();
        // Keys that type text wait for SDL_EVENT_TEXT_INPUT, which follows with the text (after
        // keyboard layout, dead keys and IME), so both go out as one event.
        if (Input::types_text(e.key)) pending_ = e.key;
        else send(input_.key(term, e.key, ""));
        break;
      case SDL_EVENT_KEY_UP:
        flush_pending();
        send(input_.key(term, e.key, ""));
        break;
      case SDL_EVENT_TEXT_INPUT:
        if (pending_) {
          send(input_.key(term, *pending_, e.text.text));
          pending_.reset();
        } else {
          send(input_.text(term, e.text.text));
        }
        break;
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
      case SDL_EVENT_MOUSE_BUTTON_UP:
      {
        float x, y;
        click_position(e.button, x, y);
        send(input_.mouse_button(term, layout_, to_pixels(x), to_pixels(y), e.button.button, e.button.down, SDL_GetModState()));
      }
        break;
      case SDL_EVENT_MOUSE_MOTION:
        send(input_.mouse_motion(term, layout_, to_pixels(e.motion.x), to_pixels(e.motion.y), SDL_GetModState()));
        break;
      case SDL_EVENT_MOUSE_WHEEL: {
        wheel_x_ += e.wheel.x;
        wheel_y_ += e.wheel.y;
        bool tracking = false;
        ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
        const float mx = to_pixels(e.wheel.mouse_x), my = to_pixels(e.wheel.mouse_y);
        auto notch = [&](float& acc, bool vertical) {
          while (std::fabs(acc) >= 1) {
            const int dir = acc > 0 ? 1 : -1;
            acc -= static_cast<float>(dir);
            if (tracking) {
              send(input_.wheel(term, layout_, mx, my, vertical ? 0 : dir, vertical ? dir : 0, SDL_GetModState()));
            } else if (vertical) {
              GhosttyTerminalScrollViewport delta{};
              delta.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA;
              delta.value.delta = -dir * 3;
              ghostty_terminal_scroll_viewport(term, delta);
              dirty_ = true;
            }
          }
        };
        notch(wheel_y_, true);
        notch(wheel_x_, false);
        break;
      }
      default:
        break;
    }
  }

  void loop() {
    while (!quit_) {
      SDL_Event e;
      int timeout = -1;
      if (dirty_) timeout = session_->held() ? 8 : 0;
      if (next_frame_at_) {
        const int64_t left = static_cast<int64_t>(next_frame_at_) - static_cast<int64_t>(SDL_GetTicks());
        timeout = timeout < 0 ? static_cast<int>(std::max<int64_t>(0, left)) : std::min(timeout, static_cast<int>(std::max<int64_t>(0, left)));
      }
      const bool got = timeout < 0 ? SDL_WaitEvent(&e) : SDL_WaitEventTimeout(&e, timeout);
      if (got) {
        handle(e);
        while (!quit_ && SDL_PollEvent(&e)) handle(e);
      }
      flush_pending();

      if (session_->pump()) dirty_ = true;
      if (title_changed_) {
        title_changed_ = false;
        const std::string t = o_.lock_title ? std::string() : session_->title();
        SDL_SetWindowTitle(window_, t.empty() ? o_.title.c_str() : t.c_str());
      }
      if (session_->finished()) break;
      if (next_frame_at_ && SDL_GetTicks() >= next_frame_at_) dirty_ = true, next_frame_at_ = 0;

      if (dirty_ && !session_->held()) {
        const int64_t next = renderer_->draw(session_->terminal(), layout_, focused_);
        SDL_RenderPresent(sdl_);
        dirty_ = false;
        next_frame_at_ = next >= 0 ? SDL_GetTicks() + static_cast<Uint64>(next) : 0;
      }
    }
  }

  Options o_;
  SDL_Window* window_ = nullptr;
  SDL_Renderer* sdl_ = nullptr;
  std::unique_ptr<Renderer> renderer_;
  std::unique_ptr<Session> session_;
  Input input_;
  Layout layout_;
  Uint32 wake_event_ = 0;
  std::optional<SDL_KeyboardEvent> pending_;
  float default_points_ = 13;
  float wheel_x_ = 0, wheel_y_ = 0;
  Uint64 next_frame_at_ = 0;
  bool dirty_ = true, quit_ = false, focused_ = true, title_changed_ = false;
};

}  // namespace

int main(int argc, char** argv) {
  if (const char* path = std::getenv("AXTUI_HOST_LOG")) g_log = std::fopen(path, "a");
  auto options = parse(argc, argv);
  if (!options) return 2;
  return App(std::move(*options)).run();
}
