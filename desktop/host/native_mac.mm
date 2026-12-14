// macOS: the menu bar (the app, Edit, View and Window menus, with the standard shortcuts) and
// notifications through the Notification Center.
#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>
#import <UserNotifications/UserNotifications.h>

#include <algorithm>
#include <cmath>

#include "native.hpp"

namespace {
axhost::MenuHooks g_hooks;
}

@interface AxtuiMenuTarget : NSObject <NSMenuItemValidation>
@end

@implementation AxtuiMenuTarget
- (void)perform:(NSMenuItem*)item {
  SDL_Event e;
  SDL_zero(e);
  e.type = g_hooks.event;
  e.user.code = static_cast<Sint32>(item.tag);
  SDL_PushEvent(&e);
}
- (BOOL)validateMenuItem:(NSMenuItem*)item {
  return !g_hooks.enabled || g_hooks.enabled(static_cast<axhost::Command>(item.tag));
}
@end

namespace axhost {
namespace {

AxtuiMenuTarget* g_target = nil;

NSMenuItem* command(NSMenu* menu, NSString* title, Command c, NSString* key, NSEventModifierFlags mods = NSEventModifierFlagCommand) {
  NSMenuItem* item = [menu addItemWithTitle:title action:@selector(perform:) keyEquivalent:key];
  item.target = g_target;
  item.tag = static_cast<NSInteger>(c);
  item.keyEquivalentModifierMask = mods;
  return item;
}

// Standard actions that AppKit itself handles, sent to the first responder.
NSMenuItem* standard(NSMenu* menu, NSString* title, SEL action, NSString* key, NSEventModifierFlags mods = NSEventModifierFlagCommand) {
  NSMenuItem* item = [menu addItemWithTitle:title action:action keyEquivalent:key];
  item.keyEquivalentModifierMask = mods;
  return item;
}

NSMenu* submenu(NSMenu* bar, NSString* title) {
  NSMenuItem* holder = [bar addItemWithTitle:title action:nil keyEquivalent:@""];
  NSMenu* menu = [[NSMenu alloc] initWithTitle:title];
  holder.submenu = menu;
  return menu;
}

}  // namespace

void install_menu(const std::string& app_name, MenuHooks hooks) {
  @autoreleasepool {
    g_hooks = std::move(hooks);
    if (!g_target) g_target = [[AxtuiMenuTarget alloc] init];
    NSString* name = [NSString stringWithUTF8String:app_name.c_str()];
    if (!name) name = @"App";
    NSMenu* bar = [[NSMenu alloc] initWithTitle:@""];

    NSMenu* app = submenu(bar, name);
    standard(app, [@"About " stringByAppendingString:name], @selector(orderFrontStandardAboutPanel:), @"");
    if (g_hooks.updates) command(app, @"Check for Updates…", Command::CheckForUpdates, @"", 0);
    [app addItem:[NSMenuItem separatorItem]];
    NSMenu* services = [[NSMenu alloc] initWithTitle:@"Services"];
    [app addItemWithTitle:@"Services" action:nil keyEquivalent:@""].submenu = services;
    NSApp.servicesMenu = services;
    [app addItem:[NSMenuItem separatorItem]];
    standard(app, [@"Hide " stringByAppendingString:name], @selector(hide:), @"h");
    standard(app, @"Hide Others", @selector(hideOtherApplications:), @"h", NSEventModifierFlagCommand | NSEventModifierFlagOption);
    standard(app, @"Show All", @selector(unhideAllApplications:), @"", 0);
    [app addItem:[NSMenuItem separatorItem]];
    command(app, [@"Quit " stringByAppendingString:name], Command::Quit, @"q");

    // macOS adds Start Dictation and Emoji & Symbols to a menu called Edit by itself.
    NSMenu* edit = submenu(bar, @"Edit");
    command(edit, @"Copy", Command::Copy, @"c");
    command(edit, @"Paste", Command::Paste, @"v");
    command(edit, @"Select All", Command::SelectAll, @"a");

    NSMenu* view = submenu(bar, @"View");
    command(view, @"Actual Size", Command::ZoomReset, @"0");
    command(view, @"Zoom In", Command::ZoomIn, @"=");
    command(view, @"Zoom Out", Command::ZoomOut, @"-");
    [view addItem:[NSMenuItem separatorItem]];
    command(view, @"Toggle Full Screen", Command::ToggleFullscreen, @"f", NSEventModifierFlagCommand | NSEventModifierFlagControl);

    NSMenu* window = submenu(bar, @"Window");
    command(window, @"Minimize", Command::Minimize, @"m");
    standard(window, @"Zoom", @selector(performZoom:), @"", 0);
    [window addItem:[NSMenuItem separatorItem]];
    command(window, @"Close", Command::CloseWindow, @"w");
    [window addItem:[NSMenuItem separatorItem]];
    standard(window, @"Bring All to Front", @selector(arrangeInFront:), @"", 0);

    NSMenu* help = submenu(bar, @"Help");  // macOS puts a search field here

    NSApp.mainMenu = bar;
    NSApp.windowsMenu = window;
    NSApp.helpMenu = help;
  }
}

bool notify(const std::string& title, const std::string& body) {
  @autoreleasepool {
    // The Notification Center needs a bundle identifier: a plain axtui-host binary has none.
    if (!NSBundle.mainBundle.bundleIdentifier) return false;
    NSString* t = [NSString stringWithUTF8String:title.c_str()];
    NSString* b = [NSString stringWithUTF8String:body.c_str()];
    if (!b) return false;
    UNMutableNotificationContent* content = [[UNMutableNotificationContent alloc] init];
    content.title = t.length ? t : (NSString*)([NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleName"] ?: @"");
    content.body = b;
    content.sound = UNNotificationSound.defaultSound;
    UNNotificationRequest* request = [UNNotificationRequest requestWithIdentifier:[NSUUID UUID].UUIDString content:content trigger:nil];
    UNUserNotificationCenter* center = UNUserNotificationCenter.currentNotificationCenter;
    // Asking again after the user has answered returns their answer without showing anything.
    [center requestAuthorizationWithOptions:(UNAuthorizationOptionAlert | UNAuthorizationOptionSound)
                          completionHandler:^(BOOL granted, NSError*) {
                            if (granted) [center addNotificationRequest:request withCompletionHandler:nil];
                          }];
    return true;
  }
}

std::string font_file_for(char32_t c) {
  // Core Text's own choice for the character, as other Mac apps would show it.
  UniChar units[2];
  CFIndex n = 1;
  if (c > 0xFFFF) {
    units[0] = static_cast<UniChar>(0xD800 + ((c - 0x10000) >> 10));
    units[1] = static_cast<UniChar>(0xDC00 + ((c - 0x10000) & 0x3FF));
    n = 2;
  } else {
    units[0] = static_cast<UniChar>(c);
  }
  CFStringRef str = CFStringCreateWithCharacters(nullptr, units, n);
  CTFontRef base = CTFontCreateWithName(CFSTR("Menlo"), 13, nullptr);
  CTFontRef found = str && base ? CTFontCreateForString(base, str, CFRangeMake(0, n)) : nullptr;
  std::string path;
  if (found) {
    // LastResort claims every character, and draws each as a box: a box is drawn anyway.
    CFStringRef ps = CTFontCopyPostScriptName(found);
    const bool last_resort = ps && CFStringHasPrefix(ps, CFSTR("LastResort"));
    if (ps) CFRelease(ps);
    CGGlyph glyphs[2] = {};
    if (!last_resort && CTFontGetGlyphsForCharacters(found, units, glyphs, n) && glyphs[0] != 0)
      if (CFURLRef url = static_cast<CFURLRef>(CTFontCopyAttribute(found, kCTFontURLAttribute))) {
        char buf[PATH_MAX];
        if (CFURLGetFileSystemRepresentation(url, true, reinterpret_cast<UInt8*>(buf), sizeof buf)) path = buf;
        CFRelease(url);
      }
    CFRelease(found);
  }
  if (base) CFRelease(base);
  if (str) CFRelease(str);
  return path;
}

namespace {

struct TitlebarState {
  NSWindow* window = nil;
  Titlebar style = Titlebar::Native;
  float band = 0;
  std::function<bool(float, float)> draggable;
  id resize_observer = nil, fullscreen_observer = nil, event_monitor = nil;
};
TitlebarState g_titlebar;

// Centres the window buttons in the band, keeping their spacing. AppKit puts them back on every resize, so this runs
// after each one, as Electron's trafficLightPosition does.
void place_buttons() {
  NSWindow* w = g_titlebar.window;
  if (!w || g_titlebar.style != Titlebar::Inline || (w.styleMask & NSWindowStyleMaskFullScreen)) return;
  NSButton* close = [w standardWindowButton:NSWindowCloseButton];
  NSButton* mini = [w standardWindowButton:NSWindowMiniaturizeButton];
  NSButton* zoom = [w standardWindowButton:NSWindowZoomButton];
  NSView* container = close.superview.superview;
  if (!close || !mini || !zoom || !container) return;
  const CGFloat h = NSHeight(close.frame), band = std::max<CGFloat>(g_titlebar.band, h + 8);
  const CGFloat space = NSMinX(mini.frame) - NSMinX(close.frame);
  const CGFloat left = std::max<CGFloat>(NSMinX(close.frame), std::round((band - h) / 2));
  NSRect bar = container.frame;
  bar.size.height = band;
  bar.origin.y = NSHeight(w.frame) - band;
  container.frame = bar;
  int i = 0;
  for (NSButton* b : @[ close, mini, zoom ]) {
    NSRect f = b.frame;
    f.origin.x = left + space * i++;
    f.origin.y = std::round((band - h) / 2);
    b.frame = f;
  }
}

// What a double-click on a title bar does, as set in System Settings (Desktop & Dock).
void double_click(NSWindow* w) {
  NSString* action = [[NSUserDefaults standardUserDefaults] stringForKey:@"AppleActionOnDoubleClick"];
  if ([action isEqualToString:@"Minimize"]) [w performMiniaturize:nil];
  else if (![action isEqualToString:@"None"]) [w performZoom:nil];
}

}  // namespace

TitlebarArea style_titlebar(SDL_Window* window, Titlebar style, float band, std::function<bool(float, float)> draggable) {
  TitlebarArea area;
  if (style == Titlebar::Native) return area;
  @autoreleasepool {
    NSWindow* w = (__bridge NSWindow*)SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
    if (!w) return area;
    g_titlebar.window = w;
    g_titlebar.style = style;
    g_titlebar.band = band;
    g_titlebar.draggable = std::move(draggable);

    w.styleMask |= NSWindowStyleMaskFullSizeContentView;
    w.titlebarAppearsTransparent = YES;
    w.titleVisibility = style == Titlebar::Transparent ? NSWindowTitleVisible : NSWindowTitleHidden;
    if (@available(macOS 11.0, *)) w.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
    for (NSWindowButton b : {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton})
      [w standardWindowButton:b].hidden = style == Titlebar::None;
    area.height = static_cast<float>(NSHeight(w.frame) - NSHeight(w.contentLayoutRect));

    if (style == Titlebar::Inline) {
      place_buttons();
      NSNotificationCenter* nc = [NSNotificationCenter defaultCenter];
      g_titlebar.resize_observer = [nc addObserverForName:NSWindowDidResizeNotification object:w queue:nil
                                               usingBlock:^(NSNotification*) { place_buttons(); }];
      g_titlebar.fullscreen_observer = [nc addObserverForName:NSWindowDidExitFullScreenNotification object:w queue:nil
                                                   usingBlock:^(NSNotification*) { place_buttons(); }];
      area.controls = static_cast<float>(NSMaxX([w standardWindowButton:NSWindowZoomButton].frame) + 8);
    }

    // The program's content is under the bar, so pressing where it has nothing drags the window, and a double-click
    // does what a title bar's would. The buttons themselves get their clicks first.
    g_titlebar.event_monitor = [NSEvent
        addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown
                                     handler:^NSEvent*(NSEvent* e) {
                                       NSWindow* win = g_titlebar.window;
                                       if (e.window != win || !g_titlebar.draggable || (win.styleMask & NSWindowStyleMaskFullScreen))
                                         return e;
                                       const NSPoint p = e.locationInWindow;
                                       const float x = static_cast<float>(p.x);
                                       const float y = static_cast<float>(NSHeight(win.contentView.frame) - p.y);
                                       if (!g_titlebar.draggable(x, y)) return e;
                                       if (e.clickCount == 2) double_click(win);
                                       else [win performWindowDragWithEvent:e];
                                       return nil;
                                     }];
  }
  return area;
}

}  // namespace axhost
