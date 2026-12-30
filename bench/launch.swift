import AppKit
import Darwin
// Starts a program and times, from outside, until its window shows text. The same way for every app.
typealias Shot = @convention(c) (CGRect, UInt32, UInt32, UInt32) -> Unmanaged<CGImage>?
let shot = unsafeBitCast(dlsym(dlopen("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics", RTLD_NOW), "CGWindowListCreateImage")!, to: Shot.self)
func now() -> Double { Double(clock_gettime_nsec_np(CLOCK_UPTIME_RAW)) / 1e6 }
func ink(_ id: UInt32) -> Double {
  guard let i = shot(.null, 8, id, 1 | 16)?.takeRetainedValue(), let d = i.dataProvider?.data, let p = CFDataGetBytePtr(d) else { return 0 }  // including the window; no frame, nominal size
  let w = i.width, h = i.height, bpr = i.bytesPerRow; var dark = 0, n = 0
  for y in stride(from: h / 3, to: h * 9 / 10, by: 2) { for x in stride(from: w / 20, to: w * 19 / 20, by: 2) { let q = p + y * bpr + x * 4; n += 1; if Int(q[0]) + Int(q[1]) + Int(q[2]) < 330 { dark += 1 } } }
  return n == 0 ? 0 : Double(dark) / Double(n)
}
let args = Array(CommandLine.arguments.dropFirst())
var pid: pid_t = 0
var c: [UnsafeMutablePointer<CChar>?] = args.map { strdup($0) } + [nil]
var fa: posix_spawn_file_actions_t?; posix_spawn_file_actions_init(&fa)
posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0); posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0)
let t0 = now()
posix_spawn(&pid, args[0], &fa, nil, &c, environ)
var window = 0.0, text = 0.0, polls = 0, id: UInt32 = 0
while now() - t0 < 15000 {
  if id == 0 {
    for w in (CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as? [[String: Any]]) ?? [] where w["kCGWindowOwnerPID"] as? pid_t == pid && ((w["kCGWindowBounds"] as? [String: Double])?["Height"] ?? 0) > 200 { id = w["kCGWindowNumber"] as! UInt32; window = now() - t0 }
    if id == 0 { usleep(1000); continue }
  }
  polls += 1
  if ink(id) > 0.03 { text = now() - t0; break }
}
print(String(format: "%d %.1f %.1f %d", pid, window, text, polls))
