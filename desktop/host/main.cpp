// tuitron-host: runs a terminal UI program in a desktop window, with no terminal app.
//
//   tuitron-host [options] [--] program [args...]
//   tuitron-host --config tuitron.toml [options]
//
// With neither, it runs the app bundled with it, described by tuitron.toml in its resources folder
// (Contents/Resources in a macOS app, beside the executable elsewhere). `tuitron build` makes those.

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>

#include "win.hpp"
#include <shobjidl.h>
#else
#include <csignal>
#include <unistd.h>
#endif

#include "agent.hpp"
#include "config.hpp"
#include "direct.hpp"
#include "updater.hpp"
#include "updates.hpp"
#include "input.hpp"
#include "native.hpp"
#include "renderer.hpp"
#include "selection.hpp"
#include "session.hpp"
#include "shell_env.hpp"

using namespace tuihost;

namespace {

constexpr const char* kVersion = TUITRON_VERSION;
static_assert(sizeof("\u201c") == 4, "text must be compiled as UTF-8");

// TUITRON_HOST_LOG=path writes input events and the bytes sent for them, for debugging.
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
  std::string title, cwd, id = "dev.tuitron.host", version = kVersion;
  bool lock_title = false, shell_env = false;
  std::map<std::string, std::string> env;
  FontSpec font;
  uint16_t cols = 100, rows = 32;
  float padding = 4;  // points
  Titlebar titlebar = Titlebar::Transparent;
  UpdateConfig update;
  bool menubar = false, agent = false, mcp = false;
  std::string hotkey, menubar_icon;
  Rgb background{0x16, 0x16, 0x1a}, foreground{0xe6, 0xe6, 0xe6};
};

bool parse_titlebar(const std::string& s, Titlebar& out) {
  if (s == "native") out = Titlebar::Native;
  else if (s == "transparent") out = Titlebar::Transparent;
  else if (s == "inline") out = Titlebar::Inline;
  else if (s == "none") out = Titlebar::None;
  else return false;
  return true;
}

const char* titlebar_name(Titlebar t) {
  switch (t) {
    case Titlebar::Native: return "native";
    case Titlebar::Transparent: return "transparent";
    case Titlebar::Inline: return "inline";
    case Titlebar::None: return "none";
  }
  return "native";
}

void usage() {
  std::printf(
      "tuitron-host %s: runs a terminal UI program in its own window.\n\n"
      "usage: tuitron-host [options] [--] program [args...]\n"
      "       tuitron-host --config tuitron.toml [options]\n\n"
      "  --config FILE       read the app's settings from a tuitron.toml\n"
      "  --title TEXT        window title (default: the program's name)\n"
      "  --font PATH         a monospace .ttf, .otf or .ttc font\n"
      "  --font-size POINTS  default 13\n"
      "  --size COLSxROWS    starting size in cells, default 100x32\n"
      "  --padding POINTS    space around the grid, default 4\n"
      "  --titlebar STYLE    native, transparent (default), inline or none\n"
      "  --background RRGGBB, --foreground RRGGBB\n"
      "  --cwd DIR           the program's working directory\n"
      "  --shell-env         take PATH and the rest from the login shell\n"
      "  --mcp               don't open a window: be an MCP server for the app that's open (docs/agents.md)\n\n"
      "With neither a program nor --config, runs the app bundled with it (tuitron.toml).\n",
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
  std::fprintf(stderr, "tuitron-host: %s\n", message.c_str());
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
  o.update = c.update;
  o.menubar = c.window.menubar;
  o.hotkey = c.window.hotkey;
  o.menubar_icon = c.window.menubar_icon.string();
  o.agent = c.agent;
  o.shell_env = c.shell_env;
  o.env = c.env;
  o.font.path = c.window.font.string();
  o.font.points = c.window.font_size;
  o.cols = c.window.cols, o.rows = c.window.rows;
  o.padding = c.window.padding;
  parse_titlebar(c.window.titlebar, o.titlebar);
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
    else if (a.rfind("--", 0) == 0 && a != "--shell-env" && a != "--mcp" && a != "--help" && a != "--version") ++i;  // skip the flag's value
    else if (a[0] != '-') {
      has_program = true;
      break;
    }
  }
  if (config_path.empty() && !has_program) {
    const char* base = SDL_GetBasePath();
    const auto bundled = std::filesystem::path(base ? base : "") / "tuitron.toml";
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
        std::fprintf(stderr, "tuitron-host: %s needs a value\n", a.c_str());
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
      std::printf("tuitron-host %s\n", kVersion);
      std::exit(0);
    } else if (a == "--config") value();
    else if (a == "--title") o.title = value();
    else if (a == "--font") o.font.path = value();
    else if (a == "--font-size") o.font.points = std::clamp(static_cast<float>(std::atof(value())), 4.0f, 96.0f);
    else if (a == "--padding") o.padding = std::max(0.0f, static_cast<float>(std::atof(value())));
    else if (a == "--titlebar") {
      if (!parse_titlebar(value(), o.titlebar)) {
        std::fprintf(stderr, "tuitron-host: --titlebar takes native, transparent, inline or none\n");
        return std::nullopt;
      }
    }
    else if (a == "--cwd") o.cwd = value();
    else if (a == "--shell-env") o.shell_env = true;
    else if (a == "--mcp") o.mcp = true;
    else if (a == "--size") {
      unsigned c = 0, r = 0;
      if (std::sscanf(value(), "%ux%u", &c, &r) == 2 && c >= 2 && r >= 1) o.cols = static_cast<uint16_t>(c), o.rows = static_cast<uint16_t>(r);
    } else if (a == "--background" || a == "--foreground") {
      if (!parse_hex(value(), a == "--background" ? o.background : o.foreground)) {
        std::fprintf(stderr, "tuitron-host: %s takes a colour like 1e1e24\n", a.c_str());
        return std::nullopt;
      }
    } else if (a.rfind("-", 0) == 0 && a.size() > 1) {
      // macOS adds -psn_... when launched by Finder on old systems.
      if (a.rfind("-psn_", 0) == 0) continue;
      std::fprintf(stderr, "tuitron-host: unknown option %s\n", a.c_str());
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
  s.title = o.title;
  if (o.shell_env) {
    // Apps opened from the Dock get a minimal environment (PATH=/usr/bin:/bin:...). Take the one
    // the user's shell would set up, so installed tools are found.
    std::string error;
    for (auto& kv : login_shell_env(error)) s.env.push_back(std::move(kv));
    if (!error.empty()) std::fprintf(stderr, "tuitron-host: %s\n", error.c_str());
  }
  s.env.insert(s.env.end(), {{"TERM", "xterm-256color"}, {"COLORTERM", "truecolor"}, {"TERM_PROGRAM", "tuitron-host"}, {"TERM_PROGRAM_VERSION", kVersion}});
  const bool has_locale = SDL_getenv("LANG") || SDL_getenv("LC_ALL") || SDL_getenv("LC_CTYPE") ||
                          std::any_of(s.env.begin(), s.env.end(), [](const auto& kv) { return kv.first == "LANG" || kv.first == "LC_ALL" || kv.first == "LC_CTYPE"; });
  if (!has_locale) s.env.push_back({"LANG", "en_US.UTF-8"});
  for (const auto& kv : o.env) s.env.push_back(kv);  // the app's own settings win
  // The window is local, whatever started the host.
  s.unset_env = {"TMUX", "STY", "SSH_CONNECTION", "SSH_CLIENT", "SSH_TTY", "TERM_SESSION_ID", "KITTY_WINDOW_ID", "WINDOWID"};
  return s;
}

#if !defined(_WIN32)
// SIGTERM, SIGHUP and SIGINT quit like the window's close button. SDL's own handler doesn't wake
// SDL_WaitEvent on macOS, so the signal writes to a pipe, and a thread turns that into SDL_EVENT_QUIT.
int g_signal_pipe[2] = {-1, -1};

void on_quit_signal(int) {
  const char c = 1;
  [[maybe_unused]] ssize_t n = write(g_signal_pipe[1], &c, 1);
}

void watch_quit_signals() {
  if (pipe(g_signal_pipe) != 0) return;
  std::thread([] {
    char c;
    while (read(g_signal_pipe[0], &c, 1) == 1) {
      SDL_Event e{};
      e.type = SDL_EVENT_QUIT;
      SDL_PushEvent(&e);
    }
  }).detach();
  struct sigaction sa {};
  sa.sa_handler = on_quit_signal;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = SA_RESTART;
  for (int sig : {SIGTERM, SIGHUP, SIGINT}) sigaction(sig, &sa, nullptr);
}
#else
void watch_quit_signals() {}
#endif

class App {
 public:
  explicit App(Options o) : o_(std::move(o)) {}

  int run() {
    SDL_SetAppMetadata(o_.title.c_str(), o_.version.c_str(), o_.id.c_str());
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    // SDL keeps the display awake by default, as games want; an app like this shouldn't.
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    // The window draws what an input method is composing; the OS still shows its list of candidates.
    SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
    if (o_.menubar) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");  // no Dock icon, not even for a moment
    if (!SDL_Init(SDL_INIT_VIDEO)) return fail_with(std::string("SDL_Init: ") + SDL_GetError());
    watch_quit_signals();
    if (!TTF_Init()) return fail_with(std::string("TTF_Init: ") + SDL_GetError());

    window_ = SDL_CreateWindow(o_.title.c_str(), 800, 600, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    if (!window_) return fail_with(std::string("SDL_CreateWindow: ") + SDL_GetError());
    sdl_ = SDL_CreateRenderer(window_, nullptr);
    if (!sdl_) return fail_with(std::string("SDL_CreateRenderer: ") + SDL_GetError());
    SDL_SetRenderVSync(sdl_, 1);

    renderer_ = std::make_unique<Renderer>(sdl_, o_.font);
    if (std::string error; !renderer_->set_scale(SDL_GetWindowDisplayScale(window_), error)) return fail_with(error);
    default_points_ = o_.font.points;

    // The title bar. For inline and none, the band at the top is the program's first row with room around it.
    const float display = SDL_GetWindowDisplayScale(window_), density = SDL_GetWindowPixelDensity(window_);
    if (o_.menubar && !start_menubar(window_, o_.title, o_.menubar_icon)) {
      std::fprintf(stderr, "tuitron-host: window.mode = \"menubar\" only works on macOS and Windows so far; opening a window\n");
      o_.menubar = false;
    }
    if (o_.menubar) o_.titlebar = Titlebar::None;
    band_ = std::max(30.0f, renderer_->cell_h() / density + 2 * std::max(o_.padding, 6.0f));
    // Native bars keep the system's look; the others are drawn on the app's own background.
#if defined(__APPLE__)
    if (o_.titlebar != Titlebar::Native)
#endif
      set_window_dark(window_, 299 * o_.background.r + 587 * o_.background.g + 114 * o_.background.b < 128 * 1000);
    titlebar_ = style_titlebar(window_, o_.titlebar, band_, [this](float x, float y) { return draggable(x, y); });

    // Size the window to the requested grid.
    const float pad = std::round(o_.padding * display);
    const int w = static_cast<int>(std::ceil((o_.cols * renderer_->cell_w() + 2 * pad) / density));
    const int h = static_cast<int>(std::ceil((o_.rows * renderer_->cell_h() + grid_top() + pad) / density));
    SDL_SetWindowSize(window_, w, h);
    SDL_SetWindowMinimumSize(window_, static_cast<int>(20 * renderer_->cell_w() / density), static_cast<int>(4 * renderer_->cell_h() / density));
    SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    relayout();

    wake_event_ = SDL_RegisterEvents(1);
    command_event_ = SDL_RegisterEvents(1);
    dialog_event_ = SDL_RegisterEvents(1);
    set_reply([this](tuitron::wire::Value v) {
      if (direct_ && direct_->connected()) direct_->send(v);
    });
    if (std::string error; !start_program(error)) return fail_with(error);
    MenuHooks menu;
    menu.event = command_event_;
    menu.enabled = [this](Command c) { return enabled(c); };
    updates_ = std::make_unique<Updates>(o_.update, o_.title, o_.id, o_.version);
    menu.updates = updates_->enabled();
    menu.agents = o_.agent;
    install_menu(o_.title, std::move(menu));
    updates_->start();

    if (const auto keys = parse_keys(o_.hotkey); keys && !register_hotkey(*keys))
      std::fprintf(stderr, "tuitron-host: the shortcut %s can't be used here\n", o_.hotkey.c_str());
    if (o_.agent) start_agents();

    if (o_.menubar) show();
    else SDL_ShowWindow(window_);
    SDL_StartTextInput(window_);
    loop();

    agents_.reset();
    if (direct_->connected()) direct_->send(tuitron::wire::Value::message("close"));
    const int code = session_->exit_code();
    set_reply(nullptr);
    direct_.reset();
    if (surface_tex_) SDL_DestroyTexture(surface_tex_);
    selection_.release_terminal(session_->terminal());
    session_.reset();
    renderer_.reset();
    SDL_DestroyRenderer(sdl_);
    SDL_DestroyWindow(window_);
    // The program has ended and the window is gone: now an update can replace the app.
    updates_->finish();
    updates_.reset();
    TTF_Quit();
    SDL_Quit();
    return code;
  }

 private:
  std::function<void()> waker() const {
    return [wake = wake_event_] {
      SDL_Event e{};
      e.type = wake;
      SDL_PushEvent(&e);
    };
  }

  // Starts the program, on a terminal of its own. In the menu bar, also again after it has ended.
  bool start_program(std::string& error) {
    if (session_) {
      selection_.release_terminal(session_->terminal());
      direct_.reset();
      session_.reset();
      if (surface_tex_) SDL_DestroyTexture(surface_tex_), surface_tex_ = nullptr;
      caret_set_ = selecting_ = false;
      pending_.reset();
      composing_.clear();
    }
    ended_ = stopped_ = false;
    dirty_ = true;
    Session::Hooks hooks;
    hooks.wake = waker();
    hooks.title_changed = [this] { title_changed_ = true; };
    // The bell bounces the Dock icon (or flashes the taskbar) while the window is in the background.
    hooks.bell = [this] {
      if (!focused_) SDL_FlashWindow(window_, SDL_FLASH_BRIEFLY);
    };
    hooks.notify = [](const std::string& title, const std::string& body) { notify(title, body); };
    hooks.copy = [](const std::string& text) { return SDL_SetClipboardText(text.c_str()); };
    session_ = std::make_unique<Session>(layout_.grid, o_.background, o_.foreground, hooks);
    // Drawing mode: the program gets a socket as fd 3, and uses it if it wants to draw its own pixels.
    direct_ = std::make_unique<Direct>(hooks.wake);
    direct_->set_features(native_features());
    if (!spawn_) spawn_ = spawn_options(o_);  // once: asking the login shell for its environment takes a while
    SpawnOptions spawn = *spawn_;
    // Programs that know about it can leave room for the window buttons in their first row.
    spawn.env.push_back({"TUITRON_TITLEBAR", titlebar_name(o_.titlebar)});
    if (o_.titlebar == Titlebar::Inline && titlebar_.controls > 0) {
      const float covered = titlebar_.controls * SDL_GetWindowPixelDensity(window_) - static_cast<float>(layout_.left);
      spawn.env.push_back({"TUITRON_TITLEBAR_COLS", std::to_string(static_cast<int>(std::ceil(covered / renderer_->cell_w())))});
    }
    if (const std::string channel = direct_->channel(); !channel.empty()) {
      spawn.fd3 = direct_->child_fd();
      spawn.env.push_back({"TUITRON_DIRECT", channel});
    }
    if (!session_->start(spawn, error)) return false;
    direct_->started();
    return true;
  }

  void show() {
    if (stopped_)
      if (std::string error; !start_program(error)) {
        fail(error);
        quit_ = true;
        return;
      }
    hidden_ = false;
    dirty_ = true;
    show_app(window_);
  }

  void hide() {
    if (hidden_) return;
    hidden_ = true;
    hidden_at_ = SDL_GetTicks();
    hide_app(window_);
  }

  void toggle() {
    // Clicking the icon while the dropdown is open has just closed it, by taking the focus: leave it closed.
    if (hidden_ && SDL_GetTicks() - hidden_at_ < 300) return;
    if (hidden_ || (!o_.menubar && !focused_)) show();
    else hide();
  }

  // The window's title, with a word about agents while one is using the app.
  void set_title(const std::string& text) {
    if (!text.empty() || title_.empty()) title_ = text.empty() ? o_.title : text;
    SDL_SetWindowTitle(window_, (title_ + (agent_shown_ ? " (agent connected)" : "")).c_str());
  }

  int fail_with(const std::string& message) {
    fail(message);
    SDL_Quit();
    return 1;
  }

  bool fullscreen() const { return SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN; }

  // Where the grid starts, in pixels from the top: below a transparent title bar, or with the first row centred in
  // the band for inline and none. -1: centred, with the system's own title bar.
  int grid_top() const {
    const float density = SDL_GetWindowPixelDensity(window_);
    if (fullscreen() || o_.titlebar == Titlebar::Native) return static_cast<int>(std::round(o_.padding * SDL_GetWindowDisplayScale(window_)));
    if (o_.titlebar == Titlebar::Transparent) return static_cast<int>(std::round(titlebar_.height * density));
    return static_cast<int>(std::round((band_ * density - static_cast<float>(renderer_->cell_h())) / 2));
  }

  // Whether a press at (x, y), in points from the top left, drags the window: under a transparent bar, anywhere in
  // it; for inline and none, where the first row has nothing drawn.
  bool draggable(float x, float y) const {
    if (fullscreen() || o_.menubar || o_.titlebar == Titlebar::Native || !renderer_) return false;
    const float density = SDL_GetWindowPixelDensity(window_);
    const float px = x * density, py = y * density;
    if (py < static_cast<float>(layout_.top)) return true;
    if (o_.titlebar == Titlebar::Transparent || py >= band_ * density || direct_active()) return false;
    if (py >= static_cast<float>(layout_.top + static_cast<int>(layout_.grid.cell_h))) return false;  // the second row
    const int col = static_cast<int>(std::floor((px - static_cast<float>(layout_.left)) / static_cast<float>(layout_.grid.cell_w)));
    return col < 0 || col >= layout_.grid.cols || renderer_->top_cell_blank(col);
  }

  bool direct_active() const { return direct_ && direct_->active(); }

  void relayout() {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    const int pad = static_cast<int>(std::round(o_.padding * SDL_GetWindowDisplayScale(window_)));
    const int top = grid_top();
    Grid g;
    g.cell_w = renderer_->cell_w();
    g.cell_h = renderer_->cell_h();
    g.cols = static_cast<uint16_t>(std::max(1, (w - 2 * pad) / static_cast<int>(g.cell_w)));
    g.rows = static_cast<uint16_t>(std::max(1, (h - top - pad) / static_cast<int>(g.cell_h)));
    layout_.width = w;
    layout_.height = h;
    layout_.grid = g;
    // Centre the grid across; down, it starts below the title bar (or centred, with the system's bar).
    layout_.left = std::max(0, (w - static_cast<int>(g.cols * g.cell_w)) / 2);
    layout_.top = o_.titlebar == Titlebar::Native || fullscreen() ? std::max(0, (h - static_cast<int>(g.rows * g.cell_h)) / 2) : top;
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

  bool enabled(Command c) const {
    switch (c) {
      case Command::Copy:
        return !direct_->active() && Selection::active(session_->terminal());
      case Command::SelectAll:
        return !direct_->active();
      case Command::Paste:
        return SDL_HasClipboardText();
      case Command::Settings:
        return settings_;
      case Command::DisconnectAgents:
        return agent_shown_;
      default:
        return true;
    }
  }

  void perform(Command c) {
    GhosttyTerminal term = session_->terminal();
    switch (c) {
      case Command::CheckForUpdates:
        updates_->check_now();
        break;
      case Command::Quit:
        quit_ = true;
        break;
      case Command::SessionEnding:
        updates_->not_now();
        quit_ = true;
        break;
      case Command::CloseWindow:
        if (o_.menubar) hide();
        else quit_ = true;
        break;
      case Command::Settings:
        open_settings();
        break;
      case Command::DisconnectAgents:
        if (agents_) agents_->disconnect();
        break;
      case Command::ClickedAway:
        if (o_.menubar && !dialogs_ && !other_window_open(window_)) hide();
        break;
      case Command::Toggle:
        toggle();
        break;
      case Command::Copy:
        if (const std::string text = Selection::text(term); !text.empty()) SDL_SetClipboardText(text.c_str());
        break;
      case Command::Paste:
        if (char* text = SDL_GetClipboardText()) {
          if (direct_->active()) {
            direct_->send(tuitron::wire::Value::message("paste").set("text", text));
            SDL_free(text);
            break;
          }
          if (selection_.clear(term)) dirty_ = true;
          scroll_to_bottom();
          send(input_.paste(term, text));
          SDL_free(text);
        }
        break;
      case Command::SelectAll:
        if (selection_.select_all(term)) dirty_ = true;
        break;
      case Command::ZoomIn:
        zoom(renderer_->points() + 1);
        break;
      case Command::ZoomOut:
        zoom(renderer_->points() - 1);
        break;
      case Command::ZoomReset:
        zoom(default_points_);
        break;
      case Command::ToggleFullscreen:
        SDL_SetWindowFullscreen(window_, !(SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN));
        break;
      case Command::Minimize:
        SDL_MinimizeWindow(window_);
        break;
    }
  }

  // Shortcuts the window handles itself: Cmd on macOS, Ctrl+Shift elsewhere. On macOS the menu
  // bar runs them, so the key events SDL also reports for them are only swallowed here.
  bool shortcut(const SDL_KeyboardEvent& e) {
#if defined(__APPLE__)
    const bool primary = (e.mod & SDL_KMOD_GUI) && !(e.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT));
    const bool from_menu = true;
#else
    const bool primary = (e.mod & SDL_KMOD_CTRL) && (e.mod & SDL_KMOD_SHIFT) && !(e.mod & SDL_KMOD_ALT);
    const bool from_menu = false;
#endif
    // A program's own menu items. On macOS the menu runs them.
    if (e.down && !menu_keys_.empty())
      if (const KeyCombo k = combo_of(e); std::find(menu_keys_.begin(), menu_keys_.end(), k) != menu_keys_.end()) {
        if (!from_menu && !e.repeat) run_command_for(k);
        return true;
      }
    if (!primary || !e.down) return false;
    std::optional<Command> c;
    switch (e.key) {
      case SDLK_Q: c = Command::Quit; break;
      case SDLK_W: c = Command::CloseWindow; break;
      case SDLK_C: c = Command::Copy; break;
      case SDLK_V: c = Command::Paste; break;
      case SDLK_A: c = Command::SelectAll; break;
      case SDLK_M: c = Command::Minimize; break;
      case SDLK_EQUALS: c = Command::ZoomIn; break;
      case SDLK_MINUS: c = Command::ZoomOut; break;
      case SDLK_0: c = Command::ZoomReset; break;
      case SDLK_PLUS:  // Cmd-Shift-= isn't a menu shortcut, so it's handled here everywhere
        perform(Command::ZoomIn);
        return true;
      // Where there's no app menu to find these in.
      case SDLK_COMMA:
        if (from_menu || !settings_) return from_menu;
        c = Command::Settings;
        break;
      case SDLK_U:
        if (from_menu || !updates_->enabled()) return false;
        c = Command::CheckForUpdates;
        break;
      case SDLK_D:
        if (from_menu || !agent_shown_) return false;
        c = Command::DisconnectAgents;
        break;
      case SDLK_H:
        return from_menu;  // Hide, on macOS
      default:
        return false;
    }
    if (e.key == SDLK_EQUALS && (e.mod & SDL_KMOD_SHIFT)) c = Command::ZoomIn;  // Cmd-+ on layouts where + is Shift-=
    if (!from_menu || (e.key == SDLK_EQUALS && (e.mod & SDL_KMOD_SHIFT))) perform(*c);
    return true;
  }

  void flush_pending() {
    if (!pending_) return;
    key_out(*pending_, "");
    pending_.reset();
  }

  // A key, with the text it typed: to the program's drawing-mode socket, or its terminal.
  void key_out(const SDL_KeyboardEvent& k, const std::string& text) {
    if (direct_->active()) direct_->send(direct_key(k, text));
    else send(input_.key(session_->terminal(), k, text));
  }

  static tuitron::wire::Value mods_of(SDL_Keymod m) {
    auto a = tuitron::wire::Value::array();
    if (m & SDL_KMOD_SHIFT) a.items.emplace_back("shift");
    if (m & SDL_KMOD_CTRL) a.items.emplace_back("ctrl");
    if (m & SDL_KMOD_ALT) a.items.emplace_back("alt");
    if (m & SDL_KMOD_GUI) a.items.emplace_back("super");
    return a;
  }

  static tuitron::wire::Value direct_key(const SDL_KeyboardEvent& k, const std::string& text) {
    const char* name = "Char";
    switch (k.scancode) {
      case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: name = "Enter"; break;
      case SDL_SCANCODE_TAB: name = "Tab"; break;
      case SDL_SCANCODE_BACKSPACE: name = "Backspace"; break;
      case SDL_SCANCODE_DELETE: name = "Delete"; break;
      case SDL_SCANCODE_ESCAPE: name = "Escape"; break;
      case SDL_SCANCODE_UP: name = "Up"; break;
      case SDL_SCANCODE_DOWN: name = "Down"; break;
      case SDL_SCANCODE_LEFT: name = "Left"; break;
      case SDL_SCANCODE_RIGHT: name = "Right"; break;
      case SDL_SCANCODE_HOME: name = "Home"; break;
      case SDL_SCANCODE_END: name = "End"; break;
      case SDL_SCANCODE_PAGEUP: name = "PageUp"; break;
      case SDL_SCANCODE_PAGEDOWN: name = "PageDown"; break;
      default:
        if (k.scancode >= SDL_SCANCODE_F1 && k.scancode <= SDL_SCANCODE_F12) {
          static const char* f[] = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"};
          name = f[k.scancode - SDL_SCANCODE_F1];
        }
    }
    auto m = tuitron::wire::Value::message("key");
    m.set("action", !k.down ? "release" : k.repeat ? "repeat" : "press").set("key", name);
    if (std::string(name) == "Char") {
      const SDL_Keycode base = SDL_GetKeyFromScancode(k.scancode, SDL_KMOD_NONE, false);
      if (base == 0 || base >= 0x110000 || base < 0x20) return tuitron::wire::Value();  // a key with no character: nothing to say
      std::string ch;
      tuitron::wire::detail::Parser::utf8(ch, static_cast<uint32_t>(base));
      m.set("char", ch);
    }
    m.set("text", text).set("mods", mods_of(k.mod));
    return m;
  }

  // Mouse positions on the surface, from the window's.
  float surface_x(float window_x) const { return to_pixels(window_x) - static_cast<float>(layout_.left); }
  float surface_y(float window_y) const { return to_pixels(window_y) - static_cast<float>(layout_.top); }

  // Input while the program draws its own pixels. Returns true if it was handled.
  bool handle_direct(const SDL_Event& e) {
    using tuitron::wire::Value;
    switch (e.type) {
      case SDL_EVENT_KEY_DOWN:
        flush_pending();
        if (shortcut(e.key) || !composing_.empty() || Input::is_modifier(e.key)) return true;
        if (Input::types_text(e.key)) pending_ = e.key;
        else if (Value k = direct_key(e.key, ""); k.kind == Value::Kind::Object) direct_->send(k);
        return true;
      case SDL_EVENT_KEY_UP:
        flush_pending();
        if (!composing_.empty() || Input::is_modifier(e.key)) return true;
        if (Value k = direct_key(e.key, ""); k.kind == Value::Kind::Object) direct_->send(k);
        return true;
      case SDL_EVENT_TEXT_INPUT:
        if (!composing_.empty()) composing_.clear(), dirty_ = true;
        if (pending_) {
          if (Value k = direct_key(*pending_, e.text.text); k.kind == Value::Kind::Object) direct_->send(k);
          else direct_->send(Value::message("text").set("text", e.text.text));
          pending_.reset();
        } else {
          direct_->send(Value::message("text").set("text", e.text.text));
        }
        return true;
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
      case SDL_EVENT_MOUSE_BUTTON_UP: {
        float x, y;
        click_position(e.button, x, y);
        const int button = e.button.button == SDL_BUTTON_LEFT ? 0 : e.button.button == SDL_BUTTON_MIDDLE ? 1 : e.button.button == SDL_BUTTON_RIGHT ? 2 : -1;
        if (button < 0) return true;
        held_button_ = e.button.down ? button : -1;
        direct_->send(Value::message("mouse")
                          .set("action", e.button.down ? "press" : "release")
                          .set("button", button)
                          .set("x", surface_x(x))
                          .set("y", surface_y(y))
                          .set("mods", mods_of(SDL_GetModState())));
        return true;
      }
      case SDL_EVENT_MOUSE_MOTION:
        direct_->send(Value::message("mouse")
                          .set("action", "move")
                          .set("button", held_button_)
                          .set("x", surface_x(e.motion.x))
                          .set("y", surface_y(e.motion.y))
                          .set("mods", mods_of(SDL_GetModState())));
        return true;
      case SDL_EVENT_MOUSE_WHEEL: {
        wheel_x_ += e.wheel.x;
        wheel_y_ += e.wheel.y;
        auto notch = [&](float& acc, bool vertical) {
          while (std::fabs(acc) >= 1) {
            const int dir = acc > 0 ? 1 : -1;
            acc -= static_cast<float>(dir);
            direct_->send(Value::message("wheel")
                              .set("dx", vertical ? 0 : dir)
                              .set("dy", vertical ? dir : 0)
                              .set("x", surface_x(e.wheel.mouse_x))
                              .set("y", surface_y(e.wheel.mouse_y))
                              .set("mods", mods_of(SDL_GetModState())));
          }
        };
        notch(wheel_y_, true);
        notch(wheel_x_, false);
        return true;
      }
      case SDL_EVENT_WINDOW_FOCUS_GAINED:
      case SDL_EVENT_WINDOW_FOCUS_LOST:
        focused_ = e.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
        direct_->send(Value::message("focus").set("focused", focused_));
        dirty_ = true;
        return true;
      case SDL_EVENT_DROP_COMPLETE:
        if (!dropped_.empty()) direct_->send(Value::message("paste").set("text", dropped_));
        dropped_.clear();
        return true;
      default:
        return false;
    }
  }

  // What the program asks for in drawing mode.
  void handle_direct_messages() {
    bool changed = false;
    auto messages = direct_->pump(changed);
    if (changed) {
      dirty_ = true;
      pending_.reset();
      held_button_ = -1;
      if (direct_->active()) {
        if (selection_.clear(session_->terminal())) dirty_ = true;
      } else {
        if (surface_tex_) SDL_DestroyTexture(surface_tex_), surface_tex_ = nullptr;
        caret_ = {};
        caret_set_ = false;
      }
    }
    if (native_shown_ && !direct_->connected()) {
      clear_native();
      menu_keys_.clear();
      menus_ = {};
      settings_ = false;
    }
    native_shown_ = direct_->connected();
    if (!native_shown_) return;
    if (direct_->active()) direct_->resize(direct_metrics());
    for (const auto& m : messages) {
      const std::string t = m.type();
      if (t == "present" || t == "caret") {
        if (!direct_->active()) continue;
      }
      if (t == "present") {
        present_surface(m);
        direct_->presented(m);
      } else if (t == "title") {
        if (!o_.lock_title) set_title(m.str("text", o_.title));
      } else if (t == "caret") {
        caret_ = {static_cast<float>(m.num("x")), static_cast<float>(m.num("y")), static_cast<float>(m.num("w", 1)), static_cast<float>(m.num("h"))};
        caret_set_ = true;
        dirty_ = true;
      } else if (t == "copy") {
        SDL_SetClipboardText(m.str("text").c_str());
      } else if (t == "notify") {
        notify(m);
      } else if (t == "menu") {
        set_program_menus(m);
      } else if (t == "dialog") {
        open_dialog(m);
      } else if (t == "badge") {
        set_badge(m.str("text"));
      } else if (t == "progress") {
        set_progress(m.num("value", -1));
      } else if (t == "settings") {
        settings_ = true;
        set_settings(m);
        if (m.flag("open")) open_settings();
      } else if (t == "window") {
        const std::string action = m.str("action");
        if (action == "show") show();
        else if (action == "hide") hide();
      }
    }
  }

  void set_program_menus(const tuitron::wire::Value& m) {
    menus_ = m;
    menu_keys_.clear();
    each_command([&](const std::string&, const tuitron::wire::Value& item) {
      if (const auto k = parse_keys(item.str("key")); k && k->modified()) menu_keys_.push_back(local_keys(*k));
    });
    set_menus(m);
  }

  // The first item with this shortcut, if it can be used now.
  void run_command_for(const KeyCombo& keys) {
    std::optional<std::string> id;
    bool on = false;
    each_command([&](const std::string&, const tuitron::wire::Value& item) {
      const auto k = parse_keys(item.str("key"));
      if (!id && k && local_keys(*k) == keys) id = item.str("id"), on = item.flag("enabled", true);
    });
    if (id && on) direct_->send(tuitron::wire::Value::message("menu").set("id", *id));
  }

  // Every item in the program's menus, with its menu's title.
  template <typename F>
  void each_command(F&& f) const {
    using tuitron::wire::Value;
    const Value* menus = menus_.get("menus");
    if (!menus) return;
    for (const Value& menu : menus->items)
      if (const Value* items = menu.get("items"))
        for (const Value& item : items->items)
          if (!item.flag("separator") && !item.str("id").empty()) f(menu.str("title"), item);
  }

  struct Dialog {
    std::string id, error;
    std::vector<std::string> paths;
    std::vector<std::pair<std::string, std::string>> names;  // the filters' text, which SDL only points at
    std::vector<SDL_DialogFileFilter> filters;
    Uint32 event = 0;
  };

  void open_dialog(const tuitron::wire::Value& m) {
    using tuitron::wire::Value;
    auto d = std::make_unique<Dialog>();
    d->id = m.str("id");
    d->event = dialog_event_;
    if (const Value* filters = m.get("filters"))
      for (const Value& f : filters->items) {
        std::string pattern;
        if (const Value* ext = f.get("extensions"))
          for (const Value& e : ext->items) {
            const std::string bare = !e.s.empty() && e.s[0] == '.' ? e.s.substr(1) : e.s;
            if (!bare.empty() && bare.find_first_of(";*/") == std::string::npos) pattern += (pattern.empty() ? "" : ";") + bare;
          }
        if (!pattern.empty()) d->names.emplace_back(f.str("name", pattern), pattern);
      }
    for (const auto& [name, pattern] : d->names) d->filters.push_back({name.c_str(), pattern.c_str()});
    const std::string kind = m.str("kind", "open");
    const SDL_FileDialogType type = kind == "save" ? SDL_FILEDIALOG_SAVEFILE : kind == "folder" ? SDL_FILEDIALOG_OPENFOLDER : SDL_FILEDIALOG_OPENFILE;
    const SDL_PropertiesID props = SDL_CreateProperties();
    if (!d->filters.empty() && kind != "folder") {
      SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, d->filters.data());
      SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, static_cast<Sint64>(d->filters.size()));
    }
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, window_);
    if (const std::string path = m.str("path"); !path.empty()) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, path.c_str());
    if (const std::string title = m.str("title"); !title.empty()) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, title.c_str());
    SDL_SetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, m.flag("multiple"));
    ++dialogs_;
    show();
    // Called later, on any thread: the answer goes back to the main loop as an event.
    SDL_ShowFileDialogWithProperties(
        type,
        [](void* user, const char* const* files, int) {
          auto* d = static_cast<Dialog*>(user);
          if (!files) d->error = SDL_GetError();
          else
            for (; *files; ++files) d->paths.emplace_back(*files);
          SDL_Event e{};
          e.type = d->event;
          e.user.data1 = d;
          SDL_PushEvent(&e);
        },
        d.release(), props);
    SDL_DestroyProperties(props);
  }

  void dialog_done(std::unique_ptr<Dialog> d) {
    using tuitron::wire::Value;
    --dialogs_;
    auto paths = Value::array();
    for (const auto& p : d->paths) paths.items.emplace_back(p);
    auto m = Value::message("dialog").set("id", d->id).set("paths", std::move(paths));
    if (!d->error.empty()) m.set("error", d->error);
    if (direct_->connected()) direct_->send(m);
  }

  // ---- Agents ----

  void start_agents() {
    Agents::App app;
    app.approve = [this](const std::string& name) { return approve_agent(name); };
    app.call = [this](const std::string& tool, const tuitron::wire::Value& args) { return agent_call(tool, args); };
    agents_ = std::make_unique<Agents>(std::move(app), waker());
    if (std::string error; !agents_->listen(agent_socket(o_.id), error)) {
      std::fprintf(stderr, "tuitron-host: %s\n", error.c_str());
      agents_.reset();
    }
  }

  bool approve_agent(const std::string& name) {
    ++dialogs_;
    show();
    const std::string title = "Let an agent use " + o_.title + "?";
    const std::string text = "A program that calls itself \u201c" + name + "\u201d wants to use " + o_.title +
                             ". It could read everything the app shows and press any key, as you can.\n\n"
                             "Allow it only if you asked for this. It lasts until the agent disconnects or the app closes.";
    const bool yes = ask_permission(window_, title, text);
    --dialogs_;
    return yes;
  }

  tuitron::wire::Value agent_call(const std::string& tool, const tuitron::wire::Value& args) {
    using tuitron::wire::Value;
    auto error = [](const char* text) { return Value::object().set("error", text); };
    GhosttyTerminal term = session_->terminal();
    if (tool == "list_commands") {
      auto list = Value::array();
      each_command([&](const std::string& menu, const Value& item) {
        list.items.push_back(Value::object().set("id", item.str("id")).set("menu", menu).set("title", item.str("title"))
                                 .set("enabled", item.flag("enabled", true)).set("checked", item.flag("checked")));
      });
      return Value::object().set("commands", std::move(list));
    }
    if (tool == "read_screen") {
      if (direct_->active()) return error("This app draws its own pixels, so its screen can't be read as text. Its keys and commands still work.");
      uint16_t x = 0, y = 0;
      bool visible = false;
      ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_CURSOR_X, &x);
      ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_CURSOR_Y, &y);
      ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_CURSOR_VISIBLE, &visible);
      return Value::object().set("screen", session_->screen_text()).set("title", title_.empty() ? o_.title : title_)
          .set("cols", layout_.grid.cols).set("rows", layout_.grid.rows).set("cursor_col", x + 1).set("cursor_row", y + 1)
          .set("cursor_visible", visible).set("stopped", ended_ || stopped_);
    }
    if (ended_ || stopped_) return error("The program has stopped. The user can open the app again.");
    if (tool == "press_keys") {
      const Value* keys = args.get("keys");
      std::vector<KeyCombo> combos;
      if (keys && keys->kind == Value::Kind::Array)
        for (const Value& k : keys->items) {
          const auto c = parse_keys(k.s);
          if (!c) return Value::object().set("error", "\"" + k.s + "\" isn't a key. Nothing was pressed. To type words, use type_text.");
          combos.push_back(*c);
        }
      if (combos.empty()) return error("press_keys needs a list of keys");
      for (const auto& c : combos) press(c);
      return Value::object();
    }
    if (tool == "type_text") {
      const std::string text = args.str("text");
      if (text.empty()) return error("type_text needs text");
      std::string run;
      auto flush = [&] {
        if (run.empty()) return;
        if (direct_->active()) direct_->send(Value::message("text").set("text", run));
        else send(input_.text(term, run));
        run.clear();
      };
      for (char ch : text) {
        const auto u = static_cast<unsigned char>(ch);
        if (ch == '\n') flush(), press({.key = "enter"});
        else if (ch == '\t') flush(), press({.key = "tab"});
        else if (u >= 0x20 && u != 0x7f) run += ch;  // other control characters are keys, for press_keys
      }
      flush();
      return Value::object();
    }
    if (tool == "click") {
      const int col = static_cast<int>(args.num("column")) - 1, row = static_cast<int>(args.num("row")) - 1;
      if (col < 0 || row < 0 || col >= layout_.grid.cols || row >= layout_.grid.rows) return error("That's outside the screen. Rows and columns count from 1.");
      const std::string name = args.str("button", "left");
      const int button = name == "right" ? 2 : name == "middle" ? 1 : 0;
      const float x = (static_cast<float>(col) + 0.5f) * static_cast<float>(layout_.grid.cell_w), y = (static_cast<float>(row) + 0.5f) * static_cast<float>(layout_.grid.cell_h);
      if (!direct_->active() && !app_reads_mouse(term)) return error("This app doesn't use the mouse. Use its keys.");
      for (const bool down : {true, false}) {
        if (direct_->active())
          direct_->send(Value::message("mouse").set("action", down ? "press" : "release").set("button", button).set("x", x).set("y", y).set("mods", Value::array()));
        else
          send(input_.mouse_button(term, layout_, static_cast<float>(layout_.left) + x, static_cast<float>(layout_.top) + y,
                                   static_cast<Uint8>(button + 1), down, SDL_KMOD_NONE));
      }
      return Value::object();
    }
    if (tool == "run_command") {
      const std::string id = args.str("id");
      bool found = false, on = false;
      each_command([&](const std::string&, const Value& item) {
        if (item.str("id") == id) found = true, on = item.flag("enabled", true);
      });
      if (!found) return error("There's no command with that id. See list_commands.");
      if (!on) return error("That command isn't available now.");
      direct_->send(Value::message("menu").set("id", id));
      return Value::object();
    }
    return error("unknown tool");
  }

  static const std::vector<std::pair<const char*, SDL_Scancode>>& named_keys() {
    static const std::vector<std::pair<const char*, SDL_Scancode>> keys = {
        {"enter", SDL_SCANCODE_RETURN}, {"tab", SDL_SCANCODE_TAB}, {"space", SDL_SCANCODE_SPACE}, {"escape", SDL_SCANCODE_ESCAPE},
        {"backspace", SDL_SCANCODE_BACKSPACE}, {"delete", SDL_SCANCODE_DELETE}, {"up", SDL_SCANCODE_UP}, {"down", SDL_SCANCODE_DOWN},
        {"left", SDL_SCANCODE_LEFT}, {"right", SDL_SCANCODE_RIGHT}, {"home", SDL_SCANCODE_HOME}, {"end", SDL_SCANCODE_END},
        {"pageup", SDL_SCANCODE_PAGEUP}, {"pagedown", SDL_SCANCODE_PAGEDOWN}, {"f1", SDL_SCANCODE_F1}, {"f2", SDL_SCANCODE_F2},
        {"f3", SDL_SCANCODE_F3}, {"f4", SDL_SCANCODE_F4}, {"f5", SDL_SCANCODE_F5}, {"f6", SDL_SCANCODE_F6}, {"f7", SDL_SCANCODE_F7},
        {"f8", SDL_SCANCODE_F8}, {"f9", SDL_SCANCODE_F9}, {"f10", SDL_SCANCODE_F10}, {"f11", SDL_SCANCODE_F11}, {"f12", SDL_SCANCODE_F12}};
    return keys;
  }

  static KeyCombo combo_of(const SDL_KeyboardEvent& e) {
    KeyCombo c;
    c.cmd = e.mod & SDL_KMOD_GUI, c.ctrl = e.mod & SDL_KMOD_CTRL, c.alt = e.mod & SDL_KMOD_ALT, c.shift = e.mod & SDL_KMOD_SHIFT;
    for (const auto& [name, code] : named_keys())
      if (e.scancode == code) c.key = name;
    if (c.key.empty())
      if (const SDL_Keycode k = SDL_GetKeyFromScancode(e.scancode, SDL_KMOD_NONE, false); k > 0x20 && k < 0x7f) c.key = std::string(1, static_cast<char>(k));
    return c;
  }

  // Presses and releases a key for an agent, as if it had been typed. The window's own shortcuts don't see it.
  void press(const KeyCombo& c) {
    SDL_KeyboardEvent k{};
    k.mod = static_cast<SDL_Keymod>((c.cmd ? SDL_KMOD_LGUI : 0) | (c.ctrl ? SDL_KMOD_LCTRL : 0) | (c.alt ? SDL_KMOD_LALT : 0) | (c.shift ? SDL_KMOD_LSHIFT : 0));
    std::string text;
    for (const auto& [name, code] : named_keys())
      if (c.key == name) k.scancode = code;
    if (c.key == "space") text = " ";
    if (k.scancode == SDL_SCANCODE_UNKNOWN) {
      SDL_Keymod needs = SDL_KMOD_NONE;
      k.scancode = SDL_GetScancodeFromKey(static_cast<SDL_Keycode>(c.key[0]), &needs);
      k.mod |= needs;
      text = c.key;
      if (c.shift)
        if (const SDL_Keycode shifted = SDL_GetKeyFromScancode(k.scancode, SDL_KMOD_LSHIFT, false); shifted > 0x20 && shifted < 0x7f)
          text = std::string(1, static_cast<char>(shifted));
    }
    if (c.modified()) text.clear();
    k.key = SDL_GetKeyFromScancode(k.scancode, k.mod, false);
    for (const bool down : {true, false}) {
      k.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
      k.down = down;
      key_out(k, down ? text : "");
    }
  }

  Direct::Metrics direct_metrics() const {
    Direct::Metrics m;
    m.cell_w = static_cast<int>(layout_.grid.cell_w);
    m.cell_h = static_cast<int>(layout_.grid.cell_h);
    m.width = layout_.grid.cols * m.cell_w;
    m.height = layout_.grid.rows * m.cell_h;
    m.scale = SDL_GetWindowDisplayScale(window_);
    char hex[8];
    std::snprintf(hex, sizeof hex, "%02x%02x%02x", o_.background.r, o_.background.g, o_.background.b);
    m.background = hex;
    std::snprintf(hex, sizeof hex, "%02x%02x%02x", o_.foreground.r, o_.foreground.g, o_.foreground.b);
    m.foreground = hex;
    return m;
  }

  // Copies the parts of the surface the program changed into the window's texture.
  void present_surface(const tuitron::wire::Value& present) {
    const auto rects = direct_->rects(present);
    const Direct::Surface& s = direct_->surface();
    if (rects.empty() || !s.pixels) return;
    if (!surface_tex_ || surface_gen_ != s.generation) {
      if (surface_tex_) SDL_DestroyTexture(surface_tex_);
      surface_tex_ = SDL_CreateTexture(sdl_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, s.width, s.height);
      if (!surface_tex_) return;
      SDL_SetTextureBlendMode(surface_tex_, SDL_BLENDMODE_BLEND);
      SDL_SetTextureScaleMode(surface_tex_, SDL_SCALEMODE_NEAREST);
      surface_gen_ = s.generation;
      // A new texture holds garbage: take the whole surface the first time.
      const SDL_Rect all{0, 0, s.width, s.height};
      SDL_UpdateTexture(surface_tex_, &all, s.pixels, s.stride);
    } else {
      for (const auto& r : rects) {
        const SDL_Rect sr{r.x, r.y, r.w, r.h};
        SDL_UpdateTexture(surface_tex_, &sr, s.pixels + static_cast<size_t>(r.y) * s.stride + static_cast<size_t>(r.x) * 4, s.stride);
      }
    }
    frames_presented_++;
    dirty_ = true;
  }

  void draw_direct() {
    SDL_SetRenderDrawColor(sdl_, o_.background.r, o_.background.g, o_.background.b, 255);
    SDL_RenderClear(sdl_);
    if (surface_tex_) {
      float tw = 0, th = 0;
      SDL_GetTextureSize(surface_tex_, &tw, &th);
      const SDL_FRect dst{static_cast<float>(layout_.left), static_cast<float>(layout_.top), tw, th};
      SDL_RenderTexture(sdl_, surface_tex_, nullptr, &dst);
    }
    if (!composing_.empty() && caret_set_) {
      const GhosttyColorRgb fg{o_.foreground.r, o_.foreground.g, o_.foreground.b}, bg{o_.background.r, o_.background.g, o_.background.b};
      renderer_->draw_composing(composing_, static_cast<float>(layout_.left) + caret_.x, static_cast<float>(layout_.top) + caret_.y, fg, bg);
    }
  }

  void handle(const SDL_Event& e) {
    GhosttyTerminal term = session_->terminal();
    if (e.type == dialog_event_) {
      dialog_done(std::unique_ptr<Dialog>(static_cast<Dialog*>(e.user.data1)));
      return;
    }
    if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) hidden_ = false;  // from the Dock, say
    // A dropdown closes when the user goes elsewhere, but not into one of its own windows.
    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST && o_.menubar && !dialogs_ && !other_window_open(window_)) hide();
    if (ended_ && e.type == SDL_EVENT_KEY_DOWN) {
      // Only its last output is left. A key held since before it stopped doesn't count.
      const bool close = e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER || e.key.key == SDLK_ESCAPE;
      if (!shortcut(e.key) && close && !e.key.repeat) {
        if (o_.menubar) stopped_ = true, hide();  // opening it again starts the program again
        else quit_ = true;
      }
      return;
    }
    if (g_log && e.type != wake_event_) std::fprintf(g_log, "%8llu event 0x%x\n", static_cast<unsigned long long>(SDL_GetTicks()), e.type);
    if (direct_->active() && handle_direct(e)) return;
    if (updates_->handle(e, window_, quit_)) return;
    switch (e.type) {
      case SDL_EVENT_QUIT:
        quit_ = true;
        break;
      case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        perform(Command::CloseWindow);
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
        if (!composing_.empty()) break;  // the input method has this key
        if (!Input::is_modifier(e.key) && selection_.clear(term)) dirty_ = true;
        scroll_to_bottom();
        // Keys that type text wait for SDL_EVENT_TEXT_INPUT, which follows with the text (after
        // keyboard layout, dead keys and IME), so both go out as one event.
        if (Input::types_text(e.key)) pending_ = e.key;
        else send(input_.key(term, e.key, ""));
        break;
      case SDL_EVENT_KEY_UP:
        flush_pending();
        if (!composing_.empty()) break;
        send(input_.key(term, e.key, ""));
        break;
      case SDL_EVENT_TEXT_EDITING:
        // An input method is composing text (Japanese, Chinese, Korean, accents held down...). The key
        // that started it isn't sent; the finished text comes as SDL_EVENT_TEXT_INPUT.
        pending_.reset();
        composing_ = e.edit.text ? e.edit.text : "";
        dirty_ = true;
        break;
      case SDL_EVENT_DROP_BEGIN:
        dropped_.clear();
        break;
      case SDL_EVENT_DROP_FILE:
        if (e.drop.data) dropped_ += (dropped_.empty() ? "" : " ") + quote_path(e.drop.data);
        break;
      case SDL_EVENT_DROP_TEXT:
        if (e.drop.data) dropped_ += e.drop.data;
        break;
      case SDL_EVENT_DROP_COMPLETE:
        // Dropped files are typed as their paths, quoted for a shell, as terminals do.
        if (!dropped_.empty()) {
          scroll_to_bottom();
          send(input_.paste(term, dropped_ + " "));
          dropped_.clear();
        }
        break;
      case SDL_EVENT_TEXT_INPUT:
        if (!composing_.empty()) {
          composing_.clear();
          dirty_ = true;
        }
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
        const float px = to_pixels(x), py = to_pixels(y);
        // The left button selects text, unless the program reads the mouse; Shift selects anyway.
        const bool left = e.button.button == SDL_BUTTON_LEFT;
        if (left && e.button.down && (!app_reads_mouse(term) || (SDL_GetModState() & SDL_KMOD_SHIFT))) {
          selecting_ = true;
          if (selection_.press(term, layout_, px, py, SDL_GetTicksNS())) dirty_ = true;
          break;
        }
        if (left && !e.button.down && selecting_) {
          selecting_ = false;
          selection_.release(term, layout_, px, py);
          break;
        }
        if (e.button.down && selection_.clear(term)) dirty_ = true;
        send(input_.mouse_button(term, layout_, px, py, e.button.button, e.button.down, SDL_GetModState()));
      }
        break;
      case SDL_EVENT_MOUSE_MOTION:
        if (selecting_) {
          // Option (Alt) selects a rectangle.
          if (selection_.drag(term, layout_, to_pixels(e.motion.x), to_pixels(e.motion.y), SDL_GetModState() & SDL_KMOD_ALT)) dirty_ = true;
          break;
        }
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
        if (e.type == command_event_) perform(static_cast<Command>(e.user.code));
        break;
    }
  }

  // Tells the input method where the cursor is, so its candidate list opens beside it.
  void update_input_area() {
    Renderer::CursorRect c = renderer_->cursor_rect();
    if (direct_->active()) {
      if (!caret_set_) return;
      c = {true, static_cast<float>(layout_.left) + caret_.x, static_cast<float>(layout_.top) + caret_.y, std::max(1.0f, caret_.w), caret_.h};
    }
    if (!c.visible) return;
    const float d = SDL_GetWindowPixelDensity(window_);
    const SDL_Rect r{static_cast<int>(c.x / d), static_cast<int>(c.y / d), static_cast<int>(std::ceil(c.w / d)), static_cast<int>(std::ceil(c.h / d))};
    if (r.x == input_area_.x && r.y == input_area_.y && r.w == input_area_.w && r.h == input_area_.h) return;
    input_area_ = r;
    SDL_SetTextInputArea(window_, &r, 0);
  }

  static std::string quote_path(const std::string& path) {
#if defined(_WIN32)
    return path.find_first_of(" &()[]{}^=;!'+,`~") == std::string::npos ? path : "\"" + path + "\"";
#else
    const bool plain = !path.empty() && path.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-./+@%:,") == std::string::npos;
    if (plain) return path;
    std::string out = "'";
    for (char ch : path) out += ch == '\'' ? std::string("'\\''") : std::string(1, ch);
    return out + "'";
#endif
  }

  static bool app_reads_mouse(GhosttyTerminal term) {
    bool tracking = false;
    ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
    return tracking;
  }

  void loop() {
    while (!quit_) {
      SDL_Event e;
      int timeout = -1;
      const bool draw = dirty_ && !hidden_;  // a hidden window is drawn when it shows again
      if (draw) timeout = session_->held() ? 8 : 0;
      if (selection_.autoscrolling()) timeout = timeout < 0 ? kAutoscrollMs : std::min(timeout, kAutoscrollMs);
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

      if (selection_.autoscrolling() && SDL_GetTicks() >= last_tick_ + kAutoscrollMs) {
        last_tick_ = SDL_GetTicks();
        if (selection_.tick(session_->terminal(), layout_)) dirty_ = true;
      }
      if (session_->pump()) dirty_ = true;
      handle_direct_messages();
      if (title_changed_) {
        title_changed_ = false;
        const std::string t = o_.lock_title ? std::string() : session_->title();
        set_title(t.empty() ? o_.title : t);
      }
      if (agents_) {
        agents_->pump();
        if (const bool on = agents_->connected(); on != agent_shown_) {
          agent_shown_ = on;
          set_title(title_);
        }
      }
      if (!ended_ && !stopped_ && session_->finished()) {
        const int code = session_->exit_code();
        if (!Session::failed(code)) {
          if (!o_.menubar) break;
          // The app stays in the menu bar, and opening it starts the program afresh.
          stopped_ = true;
          hide();
          continue;
        }
        // It failed: keep the window, so what it said can be read.
        ended_ = true;
        flush_pending();
        composing_.clear();
        session_->show_exit(o_.title);
        scroll_to_bottom();
        std::fprintf(stderr, "tuitron-host: %s stopped with exit code %d\n", o_.argv[0].c_str(), code);
        dirty_ = true;
      }
      if (next_frame_at_ && SDL_GetTicks() >= next_frame_at_) dirty_ = true, next_frame_at_ = 0;

      if (hidden_) {
        // Nothing to draw on.
      } else if (dirty_ && direct_->active()) {
        draw_direct();
        SDL_RenderPresent(sdl_);
        update_input_area();
        dirty_ = false;
      } else if (dirty_ && !session_->held()) {
        const int64_t next = renderer_->draw(session_->terminal(), layout_, focused_, composing_);
        SDL_RenderPresent(sdl_);
        update_input_area();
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
  Selection selection_;
  Layout layout_;
  TitlebarArea titlebar_;
  float band_ = 30;  // points: inline and none's first row, with room around it
  Uint32 wake_event_ = 0, command_event_ = 0;
  static constexpr int kAutoscrollMs = 15;
  Uint64 last_tick_ = 0;
  bool selecting_ = false;
  std::string composing_, dropped_;
  // Drawing mode.
  std::unique_ptr<Direct> direct_;
  std::unique_ptr<Updates> updates_;
  SDL_Texture* surface_tex_ = nullptr;
  uint64_t surface_gen_ = 0, frames_presented_ = 0;
  struct {
    float x = 0, y = 0, w = 0, h = 0;
  } caret_;
  bool caret_set_ = false;
  int held_button_ = -1;
  SDL_Rect input_area_{-1, -1, 0, 0};
  std::optional<SDL_KeyboardEvent> pending_;
  float default_points_ = 13;
  std::optional<SpawnOptions> spawn_;
  // Hidden: in the menu bar, or by the global shortcut. Stopped: the program quit, and showing starts it again.
  bool hidden_ = false, stopped_ = false;
  Uint64 hidden_at_ = 0;
  // The native API.
  Uint32 dialog_event_ = 0;
  int dialogs_ = 0;  // open now, agents' question included
  bool native_shown_ = false, settings_ = false;
  tuitron::wire::Value menus_;
  std::vector<KeyCombo> menu_keys_;
  std::unique_ptr<Agents> agents_;
  bool agent_shown_ = false;
  std::string title_;
  float wheel_x_ = 0, wheel_y_ = 0;
  Uint64 next_frame_at_ = 0;
  bool dirty_ = true, quit_ = false, ended_ = false, focused_ = true, title_changed_ = false;
};

}  // namespace

int main(int argc, char** argv) {
#if defined(_WIN32)
  // This is a window's program, so what --help and errors say needs the console it was started from, if any.
  if (!GetStdHandle(STD_OUTPUT_HANDLE) && AttachConsole(ATTACH_PARENT_PROCESS)) {
    FILE* f = nullptr;
    freopen_s(&f, "CONOUT$", "w", stdout);
    freopen_s(&f, "CONOUT$", "w", stderr);
  }
#endif
  if (const char* path = std::getenv("TUITRON_HOST_LOG")) g_log = std::fopen(path, "a");
  auto options = parse(argc, argv);
  if (!options) return 2;
  if (options->mcp) {
    if (!options->agent) {
      std::fprintf(stderr, "tuitron-host: %s doesn't let agents in: its tuitron.toml needs [agent] enabled = true\n", options->title.c_str());
      return 1;
    }
#if defined(_WIN32)
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    return run_mcp(options->title, options->version, agent_socket(options->id), std::cin, std::cout);
  }
#if defined(_WIN32)
  update::after_relaunch();
  // The taskbar and Start menu tell apps apart by this, and the uninstaller looks for the mutex to see if one is open.
  SetCurrentProcessExplicitAppUserModelID(widen(options->id).c_str());
  CreateMutexW(nullptr, FALSE, widen("tuitron-app-" + options->id).c_str());
#endif
  return App(std::move(*options)).run();
}
