// Linux: no menu bar yet: the commands have keyboard shortcuts.
#include "native.hpp"

namespace tuihost {
void install_menu(const std::string&, MenuHooks) {}
bool notify(const std::string&, const std::string&) { return false; }
bool notify(const tuitron::wire::Value&) { return false; }
bool ask_permission(SDL_Window* window, const std::string& title, const std::string& text) {
  const SDL_MessageBoxButtonData buttons[] = {
      {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Don't Allow"},
      {0, 1, "Allow"},
  };
  SDL_MessageBoxData box{};
  box.flags = SDL_MESSAGEBOX_WARNING;
  box.window = window;
  box.title = title.c_str();
  box.message = text.c_str();
  box.numbuttons = 2;
  box.buttons = buttons;
  int chosen = 0;
  return SDL_ShowMessageBox(&box, &chosen) && chosen == 1;
}
void set_window_dark(SDL_Window*, bool) {}
void set_reply(Reply) {}
std::vector<std::string> native_features() { return {"dialog", "window", "copy", "title"}; }
void set_menus(const tuitron::wire::Value&) {}
void set_badge(const std::string&) {}
void set_progress(double) {}
void set_settings(const tuitron::wire::Value&) {}
void open_settings() {}
void clear_native() {}
bool start_menubar(SDL_Window*, const std::string&, const std::string&) { return false; }
bool register_hotkey(const KeyCombo&) { return false; }
void show_app(SDL_Window* window) {
  SDL_ShowWindow(window);
  SDL_RaiseWindow(window);
}
void hide_app(SDL_Window* window) { SDL_HideWindow(window); }
bool other_window_open(SDL_Window*) { return false; }
std::string font_file_for(char32_t) { return ""; }

namespace {
std::function<bool(float, float)> g_draggable;
SDL_HitTestResult hit_test(SDL_Window*, const SDL_Point* p, void*) {
  return g_draggable && g_draggable(static_cast<float>(p->x), static_cast<float>(p->y)) ? SDL_HITTEST_DRAGGABLE
                                                                                         : SDL_HITTEST_NORMAL;
}
}  // namespace

TitlebarArea style_titlebar(SDL_Window* window, Titlebar style, float, std::function<bool(float, float)> draggable) {
  // Without a way to colour the system's title bar here, transparent and inline keep it as it is.
  if (style == Titlebar::None) {
    g_draggable = std::move(draggable);
    SDL_SetWindowBordered(window, false);
    SDL_SetWindowHitTest(window, hit_test, nullptr);
  }
  return {};
}
}  // namespace tuihost
