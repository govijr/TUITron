#!/usr/bin/env bash
# Checks a release folder made by tuitron-dist: both programs report the tag's version, and nothing in it
# loads a library from the build machine (Homebrew, the SDL built in $HOME, the build tree).
#   check.sh DIST_DIR REF      REF is the tag (v1.2.3); anything else skips the version check
set -euo pipefail
dir=$1 ref=$2
abs=$(cd "$dir" && pwd -P)
fail() { echo "check: $*" >&2; exit 1; }

for p in tuitron tuitron-host; do
  got=$("$dir/bin/$p" --version)
  echo "$got"
  if [[ $ref == v* && $got != "$p ${ref#v}" ]]; then
    fail "the tag is $ref but $p says '$got': change project(VERSION) in CMakeLists.txt"
  fi
done

bad='/opt/homebrew|/usr/local|'"$HOME"'|/build/'
for f in "$dir"/bin/* "$dir"/lib/*; do
  [ -f "$f" ] || continue
  case "$(uname)" in
    Darwin)
      if otool -L "$f" | tail -n +2 | grep -E "$bad"; then fail "$f loads a library from the build machine"; fi
      if otool -l "$f" | grep -A2 LC_RPATH | grep -E "path ($bad)"; then fail "$f has an rpath on the build machine"; fi
      codesign --verify "$f" || fail "$f isn't signed" ;;
    Linux)
      deps=$(env -u LD_LIBRARY_PATH ldd "$f" || true)
      if grep -q "not found" <<<"$deps"; then echo "$deps"; fail "$f needs a library that isn't in the release"; fi
      # ldd prints full paths, and the release folder itself may be under $HOME: only paths outside it count.
      outside=$(grep "=> /" <<<"$deps" | grep -v "=> $abs/" || true)
      if grep -E "=> ($bad)" <<<"$outside"; then fail "$f loads a library from the build machine"; fi ;;
  esac
done
echo "check: $dir is self-contained"
