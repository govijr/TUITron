// tuitron-dist: lays out a release of TUItron Desktop that runs without a build environment.
//
//   tuitron-dist BUILD_BIN OUT
//
// copies tuitron and tuitron-host from BUILD_BIN (cmake's build/bin) into OUT/bin, and the shared libraries they need
// (SDL3, SDL3_ttf and what those need) into OUT/lib, pointing the programs at them by relative paths. On macOS
// everything is then signed ad hoc, since changing a binary breaks its signature. On Windows the DLLs beside
// tuitron-host go into OUT/bin with it.
//
// `tuitron build` copies the host from wherever tuitron is, so apps built from a release bundle the same libraries.
// Used by .github/workflows/release.yml.
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "package.hpp"

namespace fs = std::filesystem;
using namespace tuihost;

namespace {

#if defined(_WIN32)
constexpr const char* kExe = ".exe";
#else
constexpr const char* kExe = "";
#endif

int die(const std::string& message) {
  std::fprintf(stderr, "tuitron-dist: %s\n", message.c_str());
  return 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: tuitron-dist BUILD_BIN OUT\n");
    return 2;
  }
  const fs::path from = argv[1], out = argv[2];
  const fs::path bin = out / "bin", lib = out / "lib";
  try {
    if (fs::exists(out) && !fs::is_empty(out)) return die(out.string() + " isn't empty");
    fs::create_directories(bin);
    std::vector<fs::path> programs;
    for (const char* name : {"tuitron", "tuitron-host"}) {
      const fs::path src = from / (std::string(name) + kExe);
      if (!fs::is_regular_file(src)) return die("no " + src.string() + "; build first");
      const fs::path dst = bin / src.filename();
      fs::copy_file(src, dst);
      programs.push_back(dst);
#if !defined(_WIN32)
      std::string error;
      if (!pkg::bundle_libraries(dst, lib, error, src)) return die(error);
#endif
    }
#if defined(_WIN32)
    for (const auto& e : fs::directory_iterator(from))
      if (e.is_regular_file() && e.path().extension() == ".dll") fs::copy_file(e.path(), bin / e.path().filename());
#elif defined(__APPLE__)
    // Libraries first: a binary's signature covers what it loads only by name, but sign inside out anyway.
    std::vector<fs::path> sign;
    if (fs::exists(lib))
      for (const auto& e : fs::directory_iterator(lib)) sign.push_back(e.path());
    sign.insert(sign.end(), programs.begin(), programs.end());
    for (const auto& f : sign) {
      std::string error;
      if (!pkg::sign_file(f, "-", error)) return die(error);
    }
#endif
    for (const auto& p : fs::recursive_directory_iterator(out))
      if (p.is_regular_file()) std::printf("%s\n", p.path().lexically_relative(out).generic_string().c_str());
  } catch (const fs::filesystem_error& e) {
    return die(e.what());
  }
  return 0;
}
