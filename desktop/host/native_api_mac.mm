// macOS: what programs add to the app through the native API (menus, the Dock's badge and progress, a settings
// window, notifications with buttons), the menu bar dropdown and the global shortcut.
#import <Carbon/Carbon.h>
#import <Cocoa/Cocoa.h>
#import <UserNotifications/UserNotifications.h>

#include <algorithm>
#include <cmath>

#include "native.hpp"

using tuitron::wire::Value;

namespace tuihost {
void push_command(Command c);  // native_mac.mm
}

namespace {
tuihost::Reply g_reply;
NSMutableArray<NSMenuItem*>* g_menus = nil;  // the program's, in the menu bar
NSStatusItem* g_status = nil;
NSString* g_badge = @"";
double g_progress = -1;
NSWindow* g_settings = nil;
Value g_settings_spec;

NSString* ns(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }

void reply(Value v) {
  if (g_reply) g_reply(std::move(v));
}

NSWindow* cocoa(SDL_Window* w) {
  return (__bridge NSWindow*)SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
}

// AppKit's name for a key: itself, or a character from its private range.
NSString* equivalent(const std::string& key) {
  static NSDictionary<NSString*, NSNumber*>* named = @{
    @"enter" : @(NSCarriageReturnCharacter), @"tab" : @(NSTabCharacter), @"space" : @(' '), @"escape" : @(0x1b),
    @"backspace" : @(NSBackspaceCharacter), @"delete" : @(NSDeleteFunctionKey), @"up" : @(NSUpArrowFunctionKey),
    @"down" : @(NSDownArrowFunctionKey), @"left" : @(NSLeftArrowFunctionKey), @"right" : @(NSRightArrowFunctionKey),
    @"home" : @(NSHomeFunctionKey), @"end" : @(NSEndFunctionKey), @"pageup" : @(NSPageUpFunctionKey), @"pagedown" : @(NSPageDownFunctionKey)
  };
  if (key.size() == 1) return ns(key);
  unichar c = 0;
  if (NSNumber* n = named[ns(key)]) c = n.unsignedShortValue;
  else if (key[0] == 'f') c = static_cast<unichar>(NSF1FunctionKey + std::stoi(key.substr(1)) - 1);
  return [NSString stringWithCharacters:&c length:1];
}
}  // namespace

// Draws the Dock icon with a progress bar over it.
@interface TuitronDockProgress : NSView
@end
@implementation TuitronDockProgress
- (void)drawRect:(NSRect)rect {
  [NSApp.applicationIconImage drawInRect:self.bounds];
  const NSRect track = NSMakeRect(12, 10, NSWidth(self.bounds) - 24, 12);
  [[NSColor colorWithWhite:0 alpha:0.65] setFill];
  [[NSBezierPath bezierPathWithRoundedRect:track xRadius:6 yRadius:6] fill];
  NSRect done = NSInsetRect(track, 2, 2);
  done.size.width = std::max<CGFloat>(8, NSWidth(done) * std::clamp(g_progress, 0.0, 1.0));
  [NSColor.whiteColor setFill];
  [[NSBezierPath bezierPathWithRoundedRect:done xRadius:4 yRadius:4] fill];
}
@end

@interface TuitronNative : NSObject <UNUserNotificationCenterDelegate, NSTextFieldDelegate>
@end
@implementation TuitronNative
- (void)menu:(NSMenuItem*)item {
  reply(Value::message("menu").set("id", std::string([item.representedObject UTF8String])));
}

- (void)status:(id)sender {
  NSEvent* e = NSApp.currentEvent;
  if (e.type != NSEventTypeRightMouseDown && !(e.modifierFlags & NSEventModifierFlagControl)) {
    tuihost::push_command(tuihost::Command::Toggle);
    return;
  }
  NSMenu* menu = [[NSMenu alloc] init];
  auto add = [&](NSString* title, tuihost::Command c) {
    NSMenuItem* i = [menu addItemWithTitle:title action:@selector(command:) keyEquivalent:@""];
    i.target = self;
    i.tag = static_cast<NSInteger>(c);
  };
  add(@"Show or Hide", tuihost::Command::Toggle);
  if (g_settings_spec.kind == Value::Kind::Object) add(@"Settings…", tuihost::Command::Settings);
  [menu addItem:[NSMenuItem separatorItem]];
  add(@"Quit", tuihost::Command::Quit);
  // Shown by hand, so a plain click still reaches this method instead of opening a menu.
  [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, NSHeight(g_status.button.bounds) + 4) inView:g_status.button];
}
- (void)command:(NSMenuItem*)item {
  tuihost::push_command(static_cast<tuihost::Command>(item.tag));
}

- (void)changed:(NSControl*)control {
  const std::string key = control.identifier.UTF8String;
  Value v;
  if ([control isKindOfClass:NSPopUpButton.class]) v = Value(std::string(static_cast<NSPopUpButton*>(control).titleOfSelectedItem.UTF8String ?: ""));
  else if ([control isKindOfClass:NSButton.class]) v = Value(static_cast<NSButton*>(control).state == NSControlStateValueOn);
  else if (control.formatter) v = Value(control.doubleValue);
  else v = Value(std::string(control.stringValue.UTF8String));
  // Kept, so a window opened again shows it.
  for (auto& [name, fields] : g_settings_spec.fields) {
    if (name != "fields") continue;
    for (Value& f : fields.items) {
      if (f.str("key") != key) continue;
      const Value* before = f.get("value");
      if (before && tuitron::wire::dump(*before) == tuitron::wire::dump(v)) return;  // left a text field without changing it
      f.fields.erase(std::remove_if(f.fields.begin(), f.fields.end(), [](const auto& kv) { return kv.first == "value"; }), f.fields.end());
      f.set("value", v);
    }
  }
  reply(Value::message("setting").set("key", key).set("value", v));
}
- (void)controlTextDidEndEditing:(NSNotification*)n {
  [self changed:n.object];
}

- (void)userNotificationCenter:(UNUserNotificationCenter*)center
    didReceiveNotificationResponse:(UNNotificationResponse*)response
             withCompletionHandler:(void (^)(void))done {
  NSString* id = response.notification.request.content.userInfo[@"id"];
  NSString* action = response.actionIdentifier;
  if ([action isEqualToString:UNNotificationDefaultActionIdentifier]) action = @"default";
  if (id.length && ![action isEqualToString:UNNotificationDismissActionIdentifier])
    dispatch_async(dispatch_get_main_queue(), ^{
      reply(Value::message("notify").set("id", std::string(id.UTF8String)).set("action", std::string(action.UTF8String)));
    });
  done();
}
@end

namespace tuihost {
namespace {
TuitronNative* native() {
  static TuitronNative* n = [[TuitronNative alloc] init];
  return n;
}

// The badge: on the Dock icon, or beside the icon in the menu bar when there's no Dock icon.
void show_status() {
  if (g_status) {
    NSString* text = g_badge;
    if (!text.length && g_progress >= 0) text = [NSString stringWithFormat:@"%d%%", static_cast<int>(std::lround(std::min(g_progress, 1.0) * 100))];
    g_status.button.title = text.length ? [@" " stringByAppendingString:text] : @"";
    return;
  }
  NSDockTile* dock = NSApp.dockTile;
  dock.badgeLabel = g_badge.length ? g_badge : nil;
  dock.contentView = g_progress >= 0 ? [[TuitronDockProgress alloc] initWithFrame:NSMakeRect(0, 0, dock.size.width, dock.size.height)] : nil;
  [dock display];
}
}  // namespace

bool ask_permission(SDL_Window* window, const std::string& title, const std::string& text) {
  @autoreleasepool {
    NSAlert* alert = [[NSAlert alloc] init];
    alert.alertStyle = NSAlertStyleWarning;
    alert.messageText = ns(title);
    alert.informativeText = ns(text);
    NSButton* no = [alert addButtonWithTitle:@"Don't Allow"];
    NSButton* yes = [alert addButtonWithTitle:@"Allow"];
    no.keyEquivalent = @"\r";
    yes.keyEquivalent = @"";
    // Not at once, so a click meant for what was there before doesn't land on it.
    yes.enabled = NO;
    NSTimer* later = [NSTimer timerWithTimeInterval:1 repeats:NO block:^(NSTimer*) { yes.enabled = YES; }];
    [NSRunLoop.mainRunLoop addTimer:later forMode:NSModalPanelRunLoopMode];
    alert.window.level = std::max<NSInteger>(cocoa(window).level + 1, NSModalPanelWindowLevel);
    [NSApp activateIgnoringOtherApps:YES];
    const NSModalResponse answer = [alert runModal];
    [later invalidate];
    return answer == NSAlertSecondButtonReturn;
  }
}

void set_reply(Reply r) { g_reply = std::move(r); }

std::vector<std::string> native_features() {
  return {"menu", "dialog", "badge", "progress", "notify", "settings", "window", "copy", "title"};
}

void set_menus(const Value& message) {
  @autoreleasepool {
    NSMenu* bar = NSApp.mainMenu;
    if (!bar) return;
    for (NSMenuItem* m in g_menus) [bar removeItem:m];
    g_menus = [NSMutableArray array];
    const Value* menus = message.get("menus");
    if (!menus || menus->kind != Value::Kind::Array) return;
    NSInteger at = NSApp.windowsMenu ? [bar indexOfItemWithSubmenu:NSApp.windowsMenu] : bar.numberOfItems;
    for (const Value& m : menus->items) {
      NSMenu* menu = [[NSMenu alloc] initWithTitle:ns(m.str("title", "Menu"))];
      menu.autoenablesItems = NO;
      if (const Value* items = m.get("items"); items && items->kind == Value::Kind::Array)
        for (const Value& i : items->items) {
          if (i.flag("separator")) {
            [menu addItem:[NSMenuItem separatorItem]];
            continue;
          }
          NSMenuItem* item = [menu addItemWithTitle:ns(i.str("title")) action:@selector(menu:) keyEquivalent:@""];
          item.target = native();
          item.representedObject = ns(i.str("id"));
          item.enabled = i.flag("enabled", true);
          item.state = i.flag("checked") ? NSControlStateValueOn : NSControlStateValueOff;
          if (const auto k = parse_keys(i.str("key")); k && k->modified()) {
            item.keyEquivalent = equivalent(k->key);
            item.keyEquivalentModifierMask = (k->cmd ? NSEventModifierFlagCommand : 0) | (k->ctrl ? NSEventModifierFlagControl : 0) |
                                             (k->alt ? NSEventModifierFlagOption : 0) | (k->shift ? NSEventModifierFlagShift : 0);
          }
        }
      NSMenuItem* holder = [[NSMenuItem alloc] initWithTitle:menu.title action:nil keyEquivalent:@""];
      holder.submenu = menu;
      [bar insertItem:holder atIndex:at++];
      [g_menus addObject:holder];
    }
  }
}

void set_badge(const std::string& text) {
  g_badge = ns(text);
  show_status();
}

void set_progress(double value) {
  g_progress = value;
  show_status();
}

void set_settings(const Value& message) {
  g_settings_spec = message;
  if (g_settings.visible) open_settings();
}

void open_settings() {
  if (g_settings_spec.kind != Value::Kind::Object) return;
  @autoreleasepool {
    NSMutableArray<NSArray<NSView*>*>* rows = [NSMutableArray array];
    const Value* fields = g_settings_spec.get("fields");
    if (fields && fields->kind == Value::Kind::Array)
      for (const Value& f : fields->items) {
        const std::string type = f.str("type", "text");
        const Value* value = f.get("value");
        NSTextField* label = [NSTextField labelWithString:type == "toggle" ? @"" : ns(f.str("label") + ":")];
        NSControl* control;
        if (type == "toggle") {
          NSButton* b = [NSButton checkboxWithTitle:ns(f.str("label")) target:native() action:@selector(changed:)];
          b.state = f.flag("value") ? NSControlStateValueOn : NSControlStateValueOff;
          control = b;
        } else if (type == "choice") {
          NSPopUpButton* p = [[NSPopUpButton alloc] init];
          if (const Value* options = f.get("options"); options && options->kind == Value::Kind::Array)
            for (const Value& o : options->items) [p addItemWithTitle:ns(o.s)];
          [p selectItemWithTitle:ns(f.str("value"))];
          p.target = native();
          p.action = @selector(changed:);
          control = p;
        } else {
          NSTextField* t = [NSTextField textFieldWithString:@""];
          if (type == "number") {
            NSNumberFormatter* n = [[NSNumberFormatter alloc] init];
            n.numberStyle = NSNumberFormatterDecimalStyle;
            n.usesGroupingSeparator = NO;
            t.formatter = n;
            t.doubleValue = value ? value->n : 0;
          } else {
            t.stringValue = ns(f.str("value"));
          }
          t.delegate = native();
          [t.widthAnchor constraintGreaterThanOrEqualToConstant:type == "number" ? 80 : 240].active = YES;
          control = t;
        }
        control.identifier = ns(f.str("key"));
        control.accessibilityLabel = ns(f.str("label"));
        [rows addObject:@[ label, control ]];
      }
    NSGridView* grid = [NSGridView gridViewWithViews:rows];
    grid.rowSpacing = 12;
    grid.columnSpacing = 8;
    grid.rowAlignment = NSGridRowAlignmentFirstBaseline;
    if (rows.count) [grid columnAtIndex:0].xPlacement = NSGridCellPlacementTrailing;
    grid.translatesAutoresizingMaskIntoConstraints = NO;
    NSView* content = [[NSView alloc] init];
    [content addSubview:grid];
    [NSLayoutConstraint activateConstraints:@[
      [grid.topAnchor constraintEqualToAnchor:content.topAnchor constant:20], [grid.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:24],
      [content.trailingAnchor constraintEqualToAnchor:grid.trailingAnchor constant:24], [content.bottomAnchor constraintEqualToAnchor:grid.bottomAnchor constant:20]
    ]];
    const bool first = !g_settings;
    if (first) {
      g_settings = [[NSWindow alloc] initWithContentRect:NSZeroRect styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                 backing:NSBackingStoreBuffered defer:YES];
      g_settings.releasedWhenClosed = NO;
    }
    g_settings.title = ns(g_settings_spec.str("title", "Settings"));
    g_settings.contentView = content;
    [g_settings setContentSize:content.fittingSize];
    if (first) [g_settings center];
    // Above the dropdown, which floats over other windows.
    g_settings.level = g_status ? NSStatusWindowLevel + 1 : NSNormalWindowLevel;
    [NSApp activateIgnoringOtherApps:YES];
    [g_settings makeKeyAndOrderFront:nil];
  }
}

bool notify(const Value& message) {
  @autoreleasepool {
    if (!NSBundle.mainBundle.bundleIdentifier) return false;  // the Notification Center needs a bundled app
    UNUserNotificationCenter* center = UNUserNotificationCenter.currentNotificationCenter;
    center.delegate = native();
    UNMutableNotificationContent* content = [[UNMutableNotificationContent alloc] init];
    NSString* title = ns(message.str("title"));
    content.title = title.length ? title : (NSString*)([NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleName"] ?: @"");
    content.body = ns(message.str("body"));
    content.sound = UNNotificationSound.defaultSound;
    const std::string id = message.str("id");
    content.userInfo = @{@"id" : ns(id)};
    if (const Value* actions = message.get("actions"); actions && actions->kind == Value::Kind::Array && !actions->items.empty()) {
      // Buttons belong to a category, registered beforehand: one for each different set of buttons.
      static NSMutableDictionary<NSString*, UNNotificationCategory*>* categories = [NSMutableDictionary dictionary];
      NSString* name = ns(tuitron::wire::dump(*actions));
      if (!categories[name]) {
        NSMutableArray<UNNotificationAction*>* buttons = [NSMutableArray array];
        for (const Value& a : actions->items)
          [buttons addObject:[UNNotificationAction actionWithIdentifier:ns(a.str("id")) title:ns(a.str("title"))
                                                                options:a.flag("foreground") ? UNNotificationActionOptionForeground : 0]];
        categories[name] = [UNNotificationCategory categoryWithIdentifier:name actions:buttons intentIdentifiers:@[] options:0];
        [center setNotificationCategories:[NSSet setWithArray:categories.allValues]];
      }
      content.categoryIdentifier = name;
    }
    // A later notification with the same id replaces the one before.
    UNNotificationRequest* request = [UNNotificationRequest requestWithIdentifier:id.empty() ? NSUUID.UUID.UUIDString : ns(id) content:content trigger:nil];
    // Asking again after the user has answered returns their answer without showing anything.
    [center requestAuthorizationWithOptions:(UNAuthorizationOptionAlert | UNAuthorizationOptionSound)
                          completionHandler:^(BOOL granted, NSError*) {
                            if (granted) [center addNotificationRequest:request withCompletionHandler:nil];
                          }];
    return true;
  }
}

bool notify(const std::string& title, const std::string& body) { return notify(Value::message("notify").set("title", title).set("body", body)); }

void clear_native() {
  set_menus(Value::message("menu"));
  g_badge = @"";
  g_progress = -1;
  show_status();
  g_settings_spec = Value();
  [g_settings orderOut:nil];
}

// ---- Showing and hiding ----

namespace {
// Centres the dropdown under its icon, within the screen.
void place_dropdown(NSWindow* w) {
  const NSRect icon = g_status.button.window.frame;
  NSScreen* screen = g_status.button.window.screen ?: NSScreen.mainScreen;
  const NSRect room = screen.visibleFrame;
  NSRect f = w.frame;
  f.size.width = std::min(NSWidth(f), NSWidth(room));
  f.size.height = std::min(NSHeight(f), NSHeight(room) - 8);
  f.origin.x = std::clamp(NSMidX(icon) - NSWidth(f) / 2, NSMinX(room) + 8, std::max(NSMinX(room) + 8, NSMaxX(room) - NSWidth(f) - 8));
  f.origin.y = NSMaxY(room) - NSHeight(f) - 4;
  [w setFrame:f display:YES];
}
}  // namespace

bool start_menubar(SDL_Window* window, const std::string& app_name, const std::string& icon_file) {
  @autoreleasepool {
    NSWindow* w = cocoa(window);
    if (!w) return false;
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    g_status = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
    NSImage* icon = icon_file.empty() ? nil : [[NSImage alloc] initWithContentsOfFile:ns(icon_file)];
    if (icon) icon.size = NSMakeSize(18 * icon.size.width / std::max<CGFloat>(1, icon.size.height), 18);
    else if (@available(macOS 11.0, *)) icon = [NSImage imageWithSystemSymbolName:@"terminal" accessibilityDescription:ns(app_name)];
    [icon setTemplate:YES];  // drawn in the menu bar's own colour
    g_status.button.image = icon;
    g_status.button.imagePosition = NSImageLeading;
    g_status.button.toolTip = ns(app_name);
    g_status.button.accessibilityLabel = ns(app_name);
    g_status.button.target = native();
    g_status.button.action = @selector(status:);
    [g_status.button sendActionOn:NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown];
    // macOS puts the icon in its place a moment after it's made, and moves it when others come and go.
    [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidMoveNotification object:g_status.button.window queue:nil
                                                usingBlock:^(NSNotification*) {
                                                  if (w.visible) place_dropdown(w);
                                                }];
    // A click in another app closes it, even if it never had the keyboard. (Clicks in this app don't come here.)
    [NSEvent addGlobalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown
                                           handler:^(NSEvent*) {
                                             if (w.visible) push_command(Command::ClickedAway);
                                           }];
    w.level = NSStatusWindowLevel;
    w.movable = NO;
    // On the space in front, full-screen apps' included.
    w.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace | NSWindowCollectionBehaviorFullScreenAuxiliary;
    return true;
  }
}

bool register_hotkey(const KeyCombo& keys) {
  // Carbon's is still the way to do this that needs no permission from the user. It takes a key's place on the
  // keyboard, so the character is looked up in the current layout.
  static const std::pair<const char*, UInt32> codes[] = {
      {"enter", kVK_Return}, {"tab", kVK_Tab}, {"space", kVK_Space}, {"escape", kVK_Escape}, {"backspace", kVK_Delete},
      {"delete", kVK_ForwardDelete}, {"up", kVK_UpArrow}, {"down", kVK_DownArrow}, {"left", kVK_LeftArrow}, {"right", kVK_RightArrow},
      {"home", kVK_Home}, {"end", kVK_End}, {"pageup", kVK_PageUp}, {"pagedown", kVK_PageDown}, {"f1", kVK_F1}, {"f2", kVK_F2},
      {"f3", kVK_F3}, {"f4", kVK_F4}, {"f5", kVK_F5}, {"f6", kVK_F6}, {"f7", kVK_F7}, {"f8", kVK_F8}, {"f9", kVK_F9},
      {"f10", kVK_F10}, {"f11", kVK_F11}, {"f12", kVK_F12}};
  UInt32 code = UINT32_MAX;
  for (const auto& [name, c] : codes)
    if (keys.key == name) code = c;
  if (code == UINT32_MAX) {
    TISInputSourceRef source = TISCopyCurrentASCIICapableKeyboardLayoutInputSource();
    auto data = source ? static_cast<CFDataRef>(TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData)) : nullptr;
    for (UInt16 c = 0; data && c < 128 && code == UINT32_MAX; ++c) {
      UInt32 dead = 0;
      UniChar out[4];
      UniCharCount n = 0;
      if (UCKeyTranslate(reinterpret_cast<const UCKeyboardLayout*>(CFDataGetBytePtr(data)), c, kUCKeyActionDown, 0, LMGetKbdType(),
                         kUCKeyTranslateNoDeadKeysMask, &dead, 4, &n, out) == noErr &&
          n == 1 && out[0] == static_cast<UniChar>(keys.key[0]))
        code = c;
    }
    if (source) CFRelease(source);
  }
  if (code == UINT32_MAX) return false;
  static const EventTypeSpec pressed = {kEventClassKeyboard, kEventHotKeyPressed};
  InstallApplicationEventHandler(
      [](EventHandlerCallRef, EventRef, void*) -> OSStatus {
        push_command(Command::Toggle);
        return noErr;
      },
      1, &pressed, nullptr, nullptr);
  const UInt32 mods = (keys.cmd ? cmdKey : 0) | (keys.ctrl ? controlKey : 0) | (keys.alt ? optionKey : 0) | (keys.shift ? shiftKey : 0);
  EventHotKeyRef ref = nullptr;
  return RegisterEventHotKey(code, mods, EventHotKeyID{'tuit', 1}, GetApplicationEventTarget(), 0, &ref) == noErr;
}

void show_app(SDL_Window* window) {
  @autoreleasepool {
    NSWindow* w = cocoa(window);
    if (g_status && w) place_dropdown(w);
    if (NSApp.hidden) [NSApp unhideWithoutActivation];
    SDL_ShowWindow(window);
    [w makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    // Coming back from hidden, macOS may drop the request: ask again once it has settled.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
      if (NSApp.active || !w.visible) return;
      [NSRunningApplication.currentApplication activateWithOptions:NSApplicationActivateAllWindows];
      [w makeKeyAndOrderFront:nil];
    });
  }
}

void hide_app(SDL_Window* window) {
  if (g_status) SDL_HideWindow(window);
  [NSApp hide:nil];  // the app before comes back in front
}

bool other_window_open(SDL_Window* window) {
  NSWindow* w = cocoa(window);
  return g_settings.visible || NSApp.modalWindow || w.attachedSheet;
}

}  // namespace tuihost
