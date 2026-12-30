// Windows: the icon in the notification area (the tray) and its dropdown, the global shortcut, and what programs add
// through the native API: a menu bar, the taskbar button's badge and progress, a settings window and notifications.
#include "win.hpp"

#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <map>

#include "native.hpp"

#if defined(_MSC_VER)
// Version 6 of the common controls: today's look, and TaskDialogIndirect.
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

using tuitron::wire::Value;

namespace tuihost {
namespace {

constexpr UINT kTrayMessage = WM_APP + 1, kTrayId = 1;
constexpr UINT kCheckItem = 0x1000;  // in the window's own menu, whose ids are multiples of 16
constexpr UINT kFirstItem = 1000;  // menu ids: commands are below, the program's items from here

MenuHooks g_hooks;
Reply g_reply;
std::wstring g_name = L"App";
HWND g_window = nullptr;   // the app's
HWND g_helper = nullptr;   // hidden: gets the tray's messages and the shortcut
HWND g_settings = nullptr;
bool g_menubar = false, g_tray_shown = false;
HICON g_tray_icon = nullptr, g_badge_icon = nullptr;
ITaskbarList3* g_taskbar = nullptr;
std::string g_badge;
double g_progress = -1;
Value g_menus, g_settings_spec;
std::vector<std::string> g_item_ids;  // of the program's menus, by number
std::string g_notified;               // the id of the notification on the screen
std::map<int, std::string> g_fields;  // the settings window's controls, by number

void reply(Value v) {
  if (g_reply) g_reply(std::move(v));
}

void push_command(Command c) {
  SDL_Event e{};
  e.type = g_hooks.event;
  e.user.code = static_cast<Sint32>(c);
  SDL_PushEvent(&e);
}

HWND handle(SDL_Window* w) {
  return static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
}

int scaled(HWND w, int v) { return MulDiv(v, static_cast<int>(GetDpiForWindow(w)), 96); }

HFONT ui_font(HWND w) {
  NONCLIENTMETRICSW m{};
  m.cbSize = sizeof m;
  SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof m, &m, 0, GetDpiForWindow(w));
  return CreateFontIndirectW(&m.lfMessageFont);
}

// ---- The program's menus ----

std::wstring menu_text(const Value& item) {
  std::wstring text;
  for (wchar_t c : widen(item.str("title"))) text += c == L'&' ? std::wstring(L"&&") : std::wstring(1, c);
  const auto k = parse_keys(item.str("key"));
  if (!k || !k->modified()) return text;
  const KeyCombo here = local_keys(*k);
  std::string keys = std::string(here.ctrl ? "Ctrl+" : "") + (here.alt ? "Alt+" : "") + (here.shift ? "Shift+" : "") + here.key;
  const size_t last = keys.size() - here.key.size();
  keys[last] = static_cast<char>(std::toupper(static_cast<unsigned char>(keys[last])));
  return text + L"\t" + widen(keys);
}

// The menus as a menu bar, or to go inside another menu. Numbers items from kFirstItem.
HMENU build_menus(bool bar) {
  g_item_ids.clear();
  const Value* menus = g_menus.get("menus");
  if (!menus || menus->items.empty()) return nullptr;
  HMENU top = bar ? CreateMenu() : CreatePopupMenu();
  for (const Value& m : menus->items) {
    HMENU menu = CreatePopupMenu();
    if (const Value* items = m.get("items"))
      for (const Value& i : items->items) {
        if (i.flag("separator")) {
          AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
          continue;
        }
        const UINT flags = MF_STRING | (i.flag("enabled", true) ? 0 : MF_GRAYED) | (i.flag("checked") ? MF_CHECKED : 0);
        AppendMenuW(menu, flags, kFirstItem + g_item_ids.size(), menu_text(i).c_str());
        g_item_ids.push_back(i.str("id"));
      }
    AppendMenuW(top, MF_POPUP, reinterpret_cast<UINT_PTR>(menu), widen(m.str("title", "Menu")).c_str());
  }
  return top;
}

void chosen(UINT id) {
  if (id >= kFirstItem && id - kFirstItem < g_item_ids.size()) reply(Value::message("menu").set("id", g_item_ids[id - kFirstItem]));
  else if (id) push_command(static_cast<Command>(id));
}

LRESULT CALLBACK window_proc(HWND w, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
  if (m == WM_QUERYENDSESSION) return TRUE;
  if (m == WM_ENDSESSION) {
    // An installer replacing the app, or the user signing out. Even in the tray, where closing the window only hides it.
    if (wp) push_command(Command::SessionEnding);
    return 0;
  }
  if (m == WM_SYSCOMMAND && (wp & 0xfff0) == kCheckItem) {
    push_command(Command::CheckForUpdates);
    return 0;
  }
  if (m == WM_COMMAND && lp == 0 && HIWORD(wp) == 0) {
    chosen(LOWORD(wp));
    return 0;
  }
  return DefSubclassProc(w, m, wp, lp);
}

// ---- The tray ----

void tray(DWORD what, UINT flags, const std::wstring& title = {}, const std::wstring& body = {}) {
  NOTIFYICONDATAW d{};
  d.cbSize = sizeof d;
  d.hWnd = g_helper;
  d.uID = kTrayId;
  d.uFlags = flags | NIF_SHOWTIP;
  d.uCallbackMessage = kTrayMessage;
  d.hIcon = g_tray_icon;
  std::wstring tip = g_name;
  if (!g_badge.empty()) tip += L" \x2013 " + widen(g_badge);
  else if (g_progress >= 0) tip += L" \x2013 " + std::to_wstring(std::lround(std::min(g_progress, 1.0) * 100)) + L"%";
  lstrcpynW(d.szTip, tip.c_str(), static_cast<int>(std::size(d.szTip)));
  lstrcpynW(d.szInfoTitle, title.c_str(), static_cast<int>(std::size(d.szInfoTitle)));
  lstrcpynW(d.szInfo, body.c_str(), static_cast<int>(std::size(d.szInfo)));
  d.dwInfoFlags = NIIF_USER | NIIF_RESPECT_QUIET_TIME;
  Shell_NotifyIconW(what, &d);
}

void show_tray_icon() {
  if (g_tray_shown) return;
  tray(NIM_ADD, NIF_MESSAGE | NIF_ICON | NIF_TIP);
  g_tray_shown = true;
}

void hide_tray_icon() {
  if (g_tray_shown) tray(NIM_DELETE, 0);
  g_tray_shown = false;
}

void tray_menu() {
  HMENU menu = build_menus(false);
  if (!menu) menu = CreatePopupMenu();
  else AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  auto add = [&](const wchar_t* text, Command c) { AppendMenuW(menu, MF_STRING, static_cast<UINT_PTR>(c), text); };
  auto on = [](Command c) { return g_hooks.enabled && g_hooks.enabled(c); };
  add(L"Show or Hide", Command::Toggle);
  if (on(Command::Settings)) add(L"Settings\x2026", Command::Settings);
  if (g_hooks.updates) add(L"Check for Updates\x2026", Command::CheckForUpdates);
  if (on(Command::DisconnectAgents)) add(L"Disconnect Agents", Command::DisconnectAgents);
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  add(L"Quit", Command::Quit);
  POINT p;
  GetCursorPos(&p);
  SetForegroundWindow(g_helper);  // or the menu stays when the user clicks elsewhere
  const UINT id = static_cast<UINT>(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, p.x, p.y, 0, g_helper, nullptr));
  PostMessageW(g_helper, WM_NULL, 0, 0);
  chosen(id);
  DestroyMenu(menu);
}

LRESULT CALLBACK helper_proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
  static const UINT restarted = RegisterWindowMessageW(L"TaskbarCreated");
  if (m == restarted && g_tray_shown) {  // Explorer started again, and has forgotten the icon
    g_tray_shown = false;
    show_tray_icon();
    return 0;
  }
  if (m == WM_HOTKEY) {
    push_command(Command::Toggle);
    return 0;
  }
  if (m == kTrayMessage) {
    switch (LOWORD(lp)) {
      case WM_LBUTTONUP:
        push_command(Command::Toggle);
        break;
      case WM_RBUTTONUP:
        tray_menu();
        break;
      case NIN_BALLOONUSERCLICK:
        if (!g_notified.empty()) reply(Value::message("notify").set("id", g_notified).set("action", "default"));
        [[fallthrough]];
      case NIN_BALLOONTIMEOUT:
        if (!g_menubar) hide_tray_icon();  // it was only there for the notification
        break;
      default:
        break;
    }
    return 0;
  }
  return DefWindowProcW(w, m, wp, lp);
}

void make_helper() {
  if (g_helper) return;
  WNDCLASSW c{};
  c.lpfnWndProc = helper_proc;
  c.hInstance = GetModuleHandleW(nullptr);
  c.lpszClassName = L"TuitronHelper";
  RegisterClassW(&c);
  // Not a message-only window: those don't hear that Explorer has started again.
  g_helper = CreateWindowExW(WS_EX_TOOLWINDOW, c.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, nullptr);
  g_tray_icon = LoadIconW(c.hInstance, MAKEINTRESOURCEW(1));
  if (!g_tray_icon) g_tray_icon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512))  /* IDI_APPLICATION */;
}

// Whether the taskbar is light, so an icon drawn as a shape can be seen on it.
bool light_taskbar() {
  DWORD v = 0, size = sizeof v;
  RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &size);
  return v != 0;
}

// An icon from RGBA pixels, not premultiplied.
HICON icon_from(const uint8_t* rgba, int w, int h, int pitch) {
  BITMAPV5HEADER b{};
  b.bV5Size = sizeof b;
  b.bV5Width = w, b.bV5Height = -h, b.bV5Planes = 1, b.bV5BitCount = 32, b.bV5Compression = BI_BITFIELDS;
  b.bV5RedMask = 0x00ff0000, b.bV5GreenMask = 0x0000ff00, b.bV5BlueMask = 0x000000ff, b.bV5AlphaMask = 0xff000000;
  void* bits = nullptr;
  HBITMAP color = CreateDIBSection(nullptr, reinterpret_cast<BITMAPINFO*>(&b), DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!color) return nullptr;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const uint8_t* s = rgba + y * pitch + x * 4;
      uint8_t* d = static_cast<uint8_t*>(bits) + (y * w + x) * 4;
      d[0] = s[2], d[1] = s[1], d[2] = s[0], d[3] = s[3];
    }
  HBITMAP mask = CreateBitmap(w, h, 1, 1, nullptr);
  ICONINFO info{TRUE, 0, 0, mask, color};
  HICON icon = CreateIconIndirect(&info);
  DeleteObject(color);
  DeleteObject(mask);
  return icon;
}

// A red disc with the text on it, for the corner of the taskbar button.
HICON badge_icon(const std::wstring& text) {
  constexpr int n = 32;
  BITMAPINFO b{};
  b.bmiHeader = {sizeof b.bmiHeader, n, -n, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
  void* bits = nullptr;
  HDC dc = CreateCompatibleDC(nullptr);
  HBITMAP bitmap = CreateDIBSection(dc, &b, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bitmap) return DeleteDC(dc), nullptr;
  HGDIOBJ old = SelectObject(dc, bitmap);
  HFONT font = CreateFontW(text.size() > 2 ? -14 : -22, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
  HGDIOBJ old_font = SelectObject(dc, font);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, RGB(255, 255, 255));
  RECT r{0, 0, n, n};
  DrawTextW(dc, text.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  GdiFlush();
  // GDI leaves no alpha: what it drew in white is how much of each pixel is text.
  std::vector<uint8_t> rgba(n * n * 4);
  for (int y = 0; y < n; ++y)
    for (int x = 0; x < n; ++x) {
      const float text_part = static_cast<const uint8_t*>(bits)[(y * n + x) * 4 + 1] / 255.0f;
      const float dx = static_cast<float>(x) - 15.5f, dy = static_cast<float>(y) - 15.5f;
      const float disc = std::clamp(16.0f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);
      auto mix = [&](int base) { return static_cast<uint8_t>(static_cast<float>(base) + (255.0f - static_cast<float>(base)) * text_part); };
      uint8_t* p = &rgba[static_cast<size_t>(y * n + x) * 4];
      p[0] = mix(209), p[1] = mix(52), p[2] = mix(56), p[3] = static_cast<uint8_t>(disc * 255);
    }
  SelectObject(dc, old_font);
  SelectObject(dc, old);
  DeleteObject(font);
  DeleteObject(bitmap);
  DeleteDC(dc);
  return icon_from(rgba.data(), n, n, n * 4);
}

void show_status() {
  if (g_menubar) {
    if (g_tray_shown) tray(NIM_MODIFY, NIF_TIP);
    return;
  }
  if (!g_window) return;
  if (!g_taskbar) {
    [[maybe_unused]] const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_taskbar)))) return;
    g_taskbar->HrInit();
  }
  if (g_badge_icon) DestroyIcon(g_badge_icon);
  g_badge_icon = g_badge.empty() ? nullptr : badge_icon(widen(g_badge));
  g_taskbar->SetOverlayIcon(g_window, g_badge_icon, widen(g_badge).c_str());
  if (g_progress < 0) g_taskbar->SetProgressState(g_window, TBPF_NOPROGRESS);
  else g_taskbar->SetProgressValue(g_window, static_cast<ULONGLONG>(std::clamp(g_progress, 0.0, 1.0) * 1000), 1000);
}

// ---- The settings window ----

std::wstring text_of(HWND w) {
  std::wstring s(static_cast<size_t>(GetWindowTextLengthW(w)) + 1, L'\0');
  s.resize(static_cast<size_t>(GetWindowTextW(w, s.data(), static_cast<int>(s.size()))));
  return s;
}

// A number as people write it: 25, not 25.000000.
std::wstring number_text(double v) {
  wchar_t b[32];
  swprintf(b, std::size(b), L"%.10g", v);
  return b;
}

void changed(int id) {
  const auto it = g_fields.find(id);
  if (it == g_fields.end()) return;
  HWND control = GetDlgItem(g_settings, id);
  for (auto& [name, fields] : g_settings_spec.fields) {
    if (name != "fields") continue;
    for (Value& f : fields.items) {
      if (f.str("key") != it->second) continue;
      const std::string type = f.str("type", "text");
      Value v;
      if (type == "toggle") {
        v = Value(Button_GetCheck(control) == BST_CHECKED);
      } else if (type == "number") {
        const std::wstring text = text_of(control);
        wchar_t* end = nullptr;
        const double n = std::wcstod(text.c_str(), &end);
        if (end == text.c_str() || *end || !std::isfinite(n)) {  // not a number: back to the one before
          SetWindowTextW(control, number_text(f.num("value")).c_str());
          return;
        }
        v = Value(n);
      } else {
        v = Value(narrow(text_of(control)));
      }
      // Kept, so a window opened again shows it.
      const Value* before = f.get("value");
      if (before && tuitron::wire::dump(*before) == tuitron::wire::dump(v)) return;
      f.fields.erase(std::remove_if(f.fields.begin(), f.fields.end(), [](const auto& kv) { return kv.first == "value"; }), f.fields.end());
      f.set("value", v);
      reply(Value::message("setting").set("key", it->second).set("value", v));
      return;
    }
  }
}

LRESULT CALLBACK settings_proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
  switch (m) {
    case WM_COMMAND: {
      const int id = LOWORD(wp), what = HIWORD(wp);
      if (id == IDCANCEL || id == IDOK) {  // Esc and Enter, from IsDialogMessage
        SetFocus(w);                       // takes in what's being typed
        if (id == IDCANCEL) DestroyWindow(w);
      } else if (lp && (what == BN_CLICKED || what == EN_KILLFOCUS)) {
        changed(id);
      } else if (lp && what == CBN_SELCHANGE) {
        PostMessageW(w, WM_APP, static_cast<WPARAM>(id), 0);  // the box shows the new choice only after this
      }
      return 0;
    }
    case WM_APP:
      changed(static_cast<int>(wp));
      return 0;
    case WM_CTLCOLORSTATIC:
      return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    case WM_CLOSE:
      SetFocus(w);
      DestroyWindow(w);
      return 0;
    case WM_DESTROY:
      g_settings = nullptr;
      return 0;
    default:
      return DefWindowProcW(w, m, wp, lp);
  }
}

// Tab, arrows and Esc in the settings window, which SDL's loop knows nothing about.
bool SDLCALL dialog_keys(void*, MSG* m) { return !(g_settings && IsDialogMessageW(g_settings, m)); }

}  // namespace

// ---- native.hpp ----

void install_menu(const std::string& app_name, MenuHooks hooks) {
  g_hooks = std::move(hooks);
  g_name = widen(app_name);
  // There's no app menu, so it goes in the one behind the title bar's icon.
  if (g_hooks.updates && g_window && !g_menubar) {
    HMENU menu = GetSystemMenu(g_window, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCheckItem, L"Check for Updates\x2026");
  }
}
std::string font_file_for(char32_t) { return ""; }

void set_window_dark(SDL_Window* window, bool dark) {
  const BOOL on = dark;
  DwmSetWindowAttribute(handle(window), 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &on, sizeof on);
}

TitlebarArea style_titlebar(SDL_Window* window, Titlebar style, float, std::function<bool(float, float)> draggable) {
  g_window = handle(window);
  SetWindowSubclass(g_window, window_proc, 1, 0);
  // Without a way to colour the system's title bar here, transparent and inline keep it as it is.
  if (style == Titlebar::None) {
    static std::function<bool(float, float)> drag;
    drag = std::move(draggable);
    SDL_SetWindowBordered(window, false);
    SDL_SetWindowHitTest(
        window,
        [](SDL_Window*, const SDL_Point* p, void*) {
          return drag && drag(static_cast<float>(p->x), static_cast<float>(p->y)) ? SDL_HITTEST_DRAGGABLE : SDL_HITTEST_NORMAL;
        },
        nullptr);
  }
  return {};
}

bool ask_permission(SDL_Window* window, const std::string& title, const std::string& text) {
  const std::wstring t = widen(title), body = widen(text);
  constexpr int kAllow = 100;
  const TASKDIALOG_BUTTON buttons[] = {{kAllow, L"Allow"}, {IDCANCEL, L"Don't Allow"}};
  TASKDIALOGCONFIG c{};
  c.cbSize = sizeof c;
  c.hwndParent = handle(window);
  c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_CALLBACK_TIMER | TDF_POSITION_RELATIVE_TO_WINDOW;
  c.pszWindowTitle = g_name.c_str();
  c.pszMainIcon = TD_WARNING_ICON;
  c.pszMainInstruction = t.c_str();
  c.pszContent = body.c_str();
  c.pButtons = buttons;
  c.cButtons = 2;
  c.nDefaultButton = IDCANCEL;
  c.lpCallbackData = static_cast<LONG_PTR>(GetTickCount64());
  c.pfCallback = [](HWND w, UINT what, WPARAM wp, LPARAM, LONG_PTR opened) -> HRESULT {
    // Allow can't be chosen at once, so a key or click meant for what was there before doesn't land on it. Looking
    // disabled isn't enough: another program's message can press a disabled button.
    const bool early = GetTickCount64() - static_cast<ULONGLONG>(opened) < 1000;
    if (what == TDN_BUTTON_CLICKED && wp == kAllow && early) return S_FALSE;
    if (what == TDN_CREATED) SendMessageW(w, TDM_ENABLE_BUTTON, kAllow, FALSE), SetForegroundWindow(w);
    if (what == TDN_TIMER && !early) SendMessageW(w, TDM_ENABLE_BUTTON, kAllow, TRUE);
    return S_OK;
  };
  int chosen = IDCANCEL;
  return SUCCEEDED(TaskDialogIndirect(&c, &chosen, nullptr, nullptr)) && chosen == kAllow;
}

void set_reply(Reply r) { g_reply = std::move(r); }

std::vector<std::string> native_features() {
  return {"menu", "dialog", "badge", "progress", "notify", "settings", "window", "copy", "title"};
}

void set_menus(const Value& message) {
  g_menus = message;
  if (g_menubar || !g_window) return;  // in the tray they're in the icon's menu, made when it opens
  HMENU before = GetMenu(g_window);
  RECT was, now, frame;
  GetClientRect(g_window, &was);
  SetMenu(g_window, build_menus(true));
  if (before) DestroyMenu(before);
  // The menu bar takes its room from the program's: make the window taller by as much, and back when it goes.
  GetClientRect(g_window, &now);
  if (now.bottom != was.bottom && !IsZoomed(g_window) && !IsIconic(g_window)) {
    GetWindowRect(g_window, &frame);
    SetWindowPos(g_window, nullptr, 0, 0, frame.right - frame.left, frame.bottom - frame.top + was.bottom - now.bottom, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
}

void set_badge(const std::string& text) {
  if (text == g_badge) return;
  g_badge = text;
  show_status();
}

void set_progress(double value) {
  if (value == g_progress) return;
  g_progress = value;
  show_status();
}

void set_settings(const Value& message) {
  g_settings_spec = message;
  if (g_settings) {
    DestroyWindow(g_settings);
    open_settings();
  }
}

void open_settings() {
  if (g_settings_spec.kind != Value::Kind::Object) return;
  if (g_settings) {
    SetForegroundWindow(g_settings);
    return;
  }
  static const bool registered = [] {
    WNDCLASSW c{};
    c.lpfnWndProc = settings_proc;
    c.hInstance = GetModuleHandleW(nullptr);
    c.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512))  /* IDC_ARROW */;
    c.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    c.lpszClassName = L"TuitronSettings";
    SDL_SetWindowsMessageHook(dialog_keys, nullptr);
    return RegisterClassW(&c) != 0;
  }();
  (void)registered;
  const HINSTANCE self = GetModuleHandleW(nullptr);
  HWND w = CreateWindowExW(WS_EX_DLGMODALFRAME | (g_menubar ? WS_EX_TOPMOST : 0), L"TuitronSettings", widen(g_settings_spec.str("title", "Settings")).c_str(),
                           WS_POPUP | WS_CAPTION | WS_SYSMENU, 0, 0, 10, 10, g_window, nullptr, self, nullptr);
  if (!w) return;
  g_settings = w;
  g_fields.clear();
  static HFONT font = nullptr;
  if (font) DeleteObject(font);
  font = ui_font(w);
  auto px = [&](int v) { return scaled(w, v); };
  const Value* fields = g_settings_spec.get("fields");
  // The labels' column is as wide as the widest.
  int label_w = 0;
  HDC dc = GetDC(w);
  SelectObject(dc, font);
  auto width = [&](const std::wstring& s) {
    SIZE size{};
    GetTextExtentPoint32W(dc, s.c_str(), static_cast<int>(s.size()), &size);
    return static_cast<int>(size.cx);
  };
  if (fields)
    for (const Value& f : fields->items)
      if (f.str("type") != "toggle") label_w = std::max(label_w, width(widen(f.str("label") + ":")));
  const int left = px(20) + label_w + px(10), row = px(34), control_w = px(240);
  int y = px(18), id = 200, right = left + control_w;
  auto add = [&](const wchar_t* kind, const std::wstring& text, DWORD style, DWORD ex, int x, int width, int height, int number) {
    HWND c = CreateWindowExW(ex, kind, text.c_str(), WS_CHILD | WS_VISIBLE | style, x, y, width, height, w, reinterpret_cast<HMENU>(static_cast<INT_PTR>(number)), self, nullptr);
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return c;
  };
  if (fields)
    for (const Value& f : fields->items) {
      const std::string type = f.str("type", "text");
      const std::wstring label = widen(f.str("label"));
      g_fields[id] = f.str("key");
      if (type == "toggle") {
        const int need = width(label) + px(30);
        HWND c = add(L"BUTTON", label, BS_AUTOCHECKBOX | WS_TABSTOP, 0, left, need, px(24), id);
        Button_SetCheck(c, f.flag("value") ? BST_CHECKED : BST_UNCHECKED);
        right = std::max(right, left + need);
      } else {
        y += px(4);
        add(L"STATIC", label + L":", SS_RIGHT, 0, px(20), label_w, px(20), 0);
        y -= px(4);
        if (type == "choice") {
          HWND c = add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, left, control_w, px(220), id);
          if (const Value* options = f.get("options"))
            for (const Value& o : options->items) SendMessageW(c, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(widen(o.s).c_str()));
          SendMessageW(c, CB_SETCURSEL, static_cast<WPARAM>(SendMessageW(c, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(widen(f.str("value")).c_str()))), 0);
        } else {
          const bool number = type == "number";
          add(L"EDIT", number ? number_text(f.num("value")) : widen(f.str("value")), ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, left, number ? px(90) : control_w, px(24), id);
        }
      }
      ++id;
      y += row;
    }
  ReleaseDC(w, dc);
  RECT r{0, 0, right + px(20), y + px(8)};
  AdjustWindowRectExForDpi(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME, GetDpiForWindow(w));
  MONITORINFO mon{};
  mon.cbSize = sizeof mon;
  GetMonitorInfoW(MonitorFromWindow(g_window, MONITOR_DEFAULTTONEAREST), &mon);
  const int ww = r.right - r.left, wh = r.bottom - r.top;
  SetWindowPos(w, nullptr, (mon.rcWork.left + mon.rcWork.right - ww) / 2, (mon.rcWork.top + mon.rcWork.bottom - wh) / 2, ww, wh, SWP_NOZORDER);
  ShowWindow(w, SW_SHOW);
  SetForegroundWindow(w);
  if (HWND first = GetNextDlgTabItem(w, nullptr, FALSE)) SetFocus(first);
}

bool notify(const Value& message) {
  // As elsewhere: only while the app isn't in front.
  if (GetForegroundWindow() == g_window) return true;
  make_helper();
  show_tray_icon();
  const std::wstring title = widen(message.str("title")), body = widen(message.str("body"));
  g_notified = message.str("id");
  // With an empty body Windows shows nothing at all.
  tray(NIM_MODIFY, NIF_INFO, title.empty() ? g_name : title, body.empty() ? L" " : body);
  return true;
}
bool notify(const std::string& title, const std::string& body) { return notify(Value::message("notify").set("title", title).set("body", body)); }

void clear_native() {
  set_menus(Value());
  set_badge("");
  set_progress(-1);
  g_settings_spec = Value();
  if (g_settings) DestroyWindow(g_settings);
}

bool start_menubar(SDL_Window* window, const std::string& app_name, const std::string& icon_file) {
  g_window = handle(window);
  if (!g_window) return false;
  g_menubar = true;
  g_name = widen(app_name);
  make_helper();
#if SDL_VERSION_ATLEAST(3, 4, 0)
  if (!icon_file.empty())
    if (SDL_Surface* file = SDL_LoadPNG(icon_file.c_str())) {
      if (SDL_Surface* s = SDL_ConvertSurface(file, SDL_PIXELFORMAT_RGBA32)) {
        // Only its shape counts, drawn to suit the taskbar.
        const uint8_t shade = light_taskbar() ? 0 : 255;
        for (int y = 0; y < s->h; ++y)
          for (int x = 0; x < s->w; ++x) {
            uint8_t* p = static_cast<uint8_t*>(s->pixels) + y * s->pitch + x * 4;
            p[0] = p[1] = p[2] = shade;
          }
        if (HICON icon = icon_from(static_cast<const uint8_t*>(s->pixels), s->w, s->h, s->pitch)) g_tray_icon = icon;
        SDL_DestroySurface(s);
      }
      SDL_DestroySurface(file);
    }
#else
  (void)icon_file;
#endif
  show_tray_icon();
  std::atexit(hide_tray_icon);  // or it stays until the mouse passes over it
  // Not on the taskbar or in Alt+Tab, and above other windows.
  SetWindowLongPtrW(g_window, GWL_EXSTYLE, (GetWindowLongPtrW(g_window, GWL_EXSTYLE) | WS_EX_TOOLWINDOW) & ~static_cast<LONG_PTR>(WS_EX_APPWINDOW));
  SDL_SetWindowAlwaysOnTop(window, true);
  const DWORD round = 2;  // DWMWCP_ROUND, on Windows 11
  DwmSetWindowAttribute(g_window, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof round);
  return true;
}

bool register_hotkey(const KeyCombo& keys) {
  static const std::map<std::string, UINT> named = {
      {"enter", VK_RETURN}, {"tab", VK_TAB}, {"space", VK_SPACE}, {"escape", VK_ESCAPE}, {"backspace", VK_BACK}, {"delete", VK_DELETE},
      {"up", VK_UP}, {"down", VK_DOWN}, {"left", VK_LEFT}, {"right", VK_RIGHT}, {"home", VK_HOME}, {"end", VK_END},
      {"pageup", VK_PRIOR}, {"pagedown", VK_NEXT}, {"f1", VK_F1}, {"f2", VK_F2}, {"f3", VK_F3}, {"f4", VK_F4}, {"f5", VK_F5},
      {"f6", VK_F6}, {"f7", VK_F7}, {"f8", VK_F8}, {"f9", VK_F9}, {"f10", VK_F10}, {"f11", VK_F11}, {"f12", VK_F12}};
  UINT key = 0;
  if (const auto it = named.find(keys.key); it != named.end()) key = it->second;
  else if (const SHORT v = VkKeyScanW(static_cast<wchar_t>(keys.key[0])); v != -1) key = LOBYTE(v);
  if (!key) return false;
  make_helper();
  const KeyCombo here = local_keys(keys);
  return RegisterHotKey(g_helper, 1, MOD_NOREPEAT | (here.ctrl ? MOD_CONTROL : 0) | (here.alt ? MOD_ALT : 0) | (here.shift ? MOD_SHIFT : 0), key);
}

void show_app(SDL_Window* window) {
  HWND w = handle(window);
  if (g_menubar) {
    // Beside its icon. When that's in the overflow, or the taskbar is hidden, at the corner nearest to it.
    NOTIFYICONIDENTIFIER id{};
    id.cbSize = sizeof id;
    id.hWnd = g_helper;
    id.uID = kTrayId;
    RECT icon{};
    if (FAILED(Shell_NotifyIconGetRect(&id, &icon))) {
      SystemParametersInfoW(SPI_GETWORKAREA, 0, &icon, 0);
      icon.left = icon.right, icon.top = icon.bottom;
    }
    MONITORINFO mon{};
    mon.cbSize = sizeof mon;
    GetMonitorInfoW(MonitorFromRect(&icon, MONITOR_DEFAULTTONEAREST), &mon);
    const RECT room = mon.rcWork;
    RECT r;
    GetWindowRect(w, &r);
    const LONG gap = scaled(w, 8);
    const LONG width = std::min(r.right - r.left, room.right - room.left - 2 * gap), height = std::min(r.bottom - r.top, room.bottom - room.top - 2 * gap);
    const LONG x = std::clamp((icon.left + icon.right - width) / 2, room.left + gap, room.right - gap - width);
    const LONG y = icon.top > (room.top + room.bottom) / 2 ? room.bottom - gap - height : room.top + gap;
    SetWindowPos(w, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);
  }
  if (IsIconic(w)) SDL_RestoreWindow(window);
  SDL_ShowWindow(window);
  SDL_RaiseWindow(window);
  SetForegroundWindow(w);
}

void hide_app(SDL_Window* window) {
  // An ordinary window has to stay on the taskbar, or there'd be no way back without the shortcut.
  if (g_menubar) SDL_HideWindow(window);
  else SDL_MinimizeWindow(window);
}

bool other_window_open(SDL_Window*) { return g_settings != nullptr; }

}  // namespace tuihost
