# Releasing TUItron Desktop

Releases are built by [.github/workflows/release.yml](../.github/workflows/release.yml) when a `v*` tag is pushed.

## Cutting one

1. Set the version in `project(tuitron VERSION …)` in [CMakeLists.txt](../CMakeLists.txt) (and in
   `desktop/CMakeLists.txt` and `vcpkg.json`). The workflow fails if the tag and the built `tuitron --version` differ.
2. In [CHANGELOG.md](../CHANGELOG.md), move what's under `[Unreleased]` into a `## [X.Y.Z] - date` section. That
   section becomes the release notes.
3. Commit, then tag and push:
   ```sh
   git tag v0.2.0 && git push origin main v0.2.0
   ```
4. The workflow builds every platform (about 15 minutes) and makes a **draft** release. Look it over, then publish it.
5. Publishing updates the Homebrew formula in [govijr/homebrew-tap](https://github.com/govijr/homebrew-tap), if the
   `HOMEBREW_TAP_TOKEN` secret is set: a fine-grained token with *Contents: read and write* on that repository only.
   Without it, copy `tuitron.rb` from the release to `Formula/tuitron.rb` in the tap by hand.

To try the builds without releasing, run the workflow from the Actions tab: the archives are kept as the run's
artifacts and nothing is published.

## What a release holds

| File | For |
|---|---|
| `tuitron-macos-arm64.tar.gz`, `tuitron-macos-x86_64.tar.gz` | macOS 12+ |
| `tuitron-linux-x86_64.tar.gz`, `tuitron-linux-arm64.tar.gz` | glibc 2.39+ (built on Ubuntu 24.04) |
| `tuitron-windows-x86_64.zip` | Windows 10+ |
| `SHA256SUMS` | checked by `install.sh` |
| `tuitron.rb` | the Homebrew formula for these files |

Each archive is a `tuitron/` folder made by `tuitron-dist`: `bin/tuitron`, `bin/tuitron-host`, and `lib/` with SDL3,
SDL3_ttf and the libraries they need, found by relative paths. `tuitron build` copies the host and its libraries
from there into every app, so apps made from a release run on machines with nothing installed.

On macOS, SDL3 and SDL3_ttf (with FreeType and HarfBuzz built in) and libghostty-vt are built for macOS 12 rather
than taken from Homebrew, whose libraries only run on the macOS they were built for. The binaries are signed ad hoc:
`install.sh` and Homebrew download with curl, which doesn't mark files as quarantined, so they run. A `.tar.gz`
downloaded with a browser is quarantined, and macOS refuses it until the quarantine is removed
(`xattr -dr com.apple.quarantine tuitron`).

## Not done yet

- The release binaries are not signed with a Developer ID or notarized.
- Linux archives bundle libcurl and the TLS library it uses; their certificate path is Debian's, so updates over
  HTTPS may fail on distributions that keep certificates elsewhere.
- No winget or Scoop package for Windows.
