// The platform-specific parts of `tuitron build` and `tuitron package`: bundling shared libraries,
// signing, disk images and notarization. They drive the platform's own tools (otool,
// install_name_tool, codesign, hdiutil, notarytool on macOS; ldd, patchelf, appimagetool on Linux).
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "config.hpp"

namespace tuihost::pkg {

namespace fs = std::filesystem;

// Quotes an argument for the shell.
std::string quote(const std::string& s);
// Runs a shell command. Captures stdout and stderr together into output if given.
bool run(const std::string& command, std::string* output = nullptr);
bool have(const char* tool);

// True for an executable or library in the platform's format (Mach-O, ELF or PE).
bool is_native_binary(const fs::path& file);

// Copies every non-system shared library `binary` needs, and what those need, into lib_dir, and
// points binary and the copies at them by relative paths, so the app runs on machines without
// them installed. Paths to libraries outside the app (rpaths) are removed.
// original: where binary was copied from, if it was, for finding libraries it names by relative paths
// (a tuitron-host from a release, whose libraries sit in ../lib beside it).
// macOS and Linux; on Windows the DLLs beside tuitron-host are copied by the caller instead.
bool bundle_libraries(const fs::path& binary, const fs::path& lib_dir, std::string& error, const fs::path& original = {});

// ---- macOS ----

// The newest macOS any program or library in the app was built for, and which one that is.
// Empty if none says.
struct Minimum {
  std::string version;
  fs::path file;
};
Minimum newest_minimum(const fs::path& app);

// Signs everything in an .app, innermost first, with the identity in mac.sign ("-" is ad hoc).
// A real identity also gets the hardened runtime and a secure timestamp, which notarization needs.
bool sign_app(const fs::path& app, const MacConfig& mac, std::string& error);
bool sign_file(const fs::path& file, const std::string& identity, std::string& error);

// Makes a compressed disk image holding the app and a link to /Applications.
bool make_dmg(const fs::path& app, const fs::path& dmg, const std::string& volume_name, std::string& error);

// ---- Notarization ----
//
// Credentials, first found wins, so a CI job can override a profile named in tuitron.toml:
//   TUITRON_NOTARY_KEY (a .p8 path, or the key's text), TUITRON_NOTARY_KEY_ID, TUITRON_NOTARY_ISSUER (team keys)
//   TUITRON_NOTARY_APPLE_ID, TUITRON_NOTARY_TEAM_ID, TUITRON_NOTARY_PASSWORD (an app-specific password)
//   a keychain profile saved with `xcrun notarytool store-credentials`
// Secrets stay in the environment: commands refer to them as $VARIABLES, so they never appear in
// what tuitron builds or prints.
class NotaryAuth {
 public:
  NotaryAuth() = default;
  NotaryAuth(NotaryAuth&&) noexcept;
  NotaryAuth& operator=(NotaryAuth&&) noexcept;
  ~NotaryAuth();

  std::string args;         // notarytool arguments
  std::string description;  // "the keychain profile x", for messages
  fs::path temp_key;        // a key written from TUITRON_NOTARY_KEY's text, removed afterwards
};

// profile may be empty. Explains every way to provide credentials when none is found.
std::optional<NotaryAuth> notary_auth(const std::string& profile, std::string& error);

struct Submission {
  std::string id;
  std::string status;  // Accepted, Invalid, Rejected or In Progress
  std::string message;
};

// Checks a file is signed well enough to be accepted, so a doomed upload fails here instead.
bool check_notarizable(const fs::path& file, std::string& error);

// Uploads a .dmg, .pkg, .zip or .app (zipped for the upload). With wait, returns once Apple has
// decided, or after timeout; then submission.status says how it went.
bool notary_submit(const fs::path& file, const NotaryAuth& auth, bool wait, Submission& submission, std::string& error,
                   const std::function<void(const std::string&)>& say);
bool notary_info(const std::string& id, const NotaryAuth& auth, Submission& submission, std::string& error);
// Apple's report on a submission: what was wrong with each file, for a rejected one.
std::string notary_log(const std::string& id, const NotaryAuth& auth);
// Attaches the ticket to the file, so it opens without a network check.
bool staple(const fs::path& file, std::string& error);

// ---- Windows ----

// Puts the app's icon (from c.icon, if it has one) and its name and version into the .exe, and writes the icon to ico.
bool set_exe_details(const fs::path& exe, const AppConfig& c, const fs::path& ico, std::string& error);

// Inno Setup's compiler, or empty if it isn't installed. TUITRON_ISCC says where it is.
std::string find_inno_setup();
// Makes a Setup.exe that installs a built app for one user: no administrator, a Start menu entry and an uninstaller.
bool make_installer(const fs::path& app_dir, const fs::path& launcher, const AppConfig& c, const fs::path& ico, const fs::path& out, std::string& error);

// ---- Linux ----

// Makes an AppImage from a built app folder with appimagetool.
bool make_appimage(const fs::path& app_dir, const AppConfig& config, const fs::path& out, std::string& error);

}  // namespace tuihost::pkg
