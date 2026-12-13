// macOS: the menu bar (the app, Edit, View and Window menus, with the standard shortcuts) and
// notifications through the Notification Center.
#import <Cocoa/Cocoa.h>
#import <UserNotifications/UserNotifications.h>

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

}  // namespace axhost
