// No menu bar on Linux and Windows yet: the commands have keyboard shortcuts.
#include "native.hpp"

namespace axhost {
void install_menu(const std::string&, MenuHooks) {}
bool notify(const std::string&, const std::string&) { return false; }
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
}  // namespace axhost
