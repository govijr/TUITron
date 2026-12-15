#!/bin/sh
# Installs AXTUI Desktop (the axtui command) from a GitHub release, on macOS or Linux.
#
#   curl -fsSL https://raw.githubusercontent.com/govijr/TUITron/main/install.sh | sh
#
# Settings, as environment variables:
#   AXTUI_VERSION      a version such as 0.2.0 (default: the latest release)
#   AXTUI_HOME         where it's unpacked (default: ~/.axtui)
#   AXTUI_BIN_DIR      where the axtui link goes (default: ~/.local/bin)
#   AXTUI_RELEASES     where releases are downloaded from (default: this repository's GitHub releases)
#
# Nothing outside those two folders is touched, and nothing needs sudo. To uninstall:
#   rm -rf ~/.axtui ~/.local/bin/axtui
set -eu

repo=govijr/TUITron
home=${AXTUI_HOME:-$HOME/.axtui}
bin_dir=${AXTUI_BIN_DIR:-$HOME/.local/bin}
releases=${AXTUI_RELEASES:-https://github.com/$repo/releases}

say() { printf 'axtui: %s\n' "$*"; }
die() { printf 'axtui: %s\n' "$*" >&2; exit 1; }

case "$(uname -s)" in
  Darwin) os=macos ;;
  Linux) os=linux ;;
  *) die "this installer is for macOS and Linux; on Windows, download axtui-windows-x86_64.zip from $releases" ;;
esac
case "$(uname -m)" in
  arm64 | aarch64) arch=arm64 ;;
  x86_64 | amd64) arch=x86_64 ;;
  *) die "no release for $(uname -m) yet; build from source: https://github.com/$repo#building" ;;
esac
# A shell running under Rosetta reports x86_64 on an Apple silicon Mac; take the native build there.
if [ "$os" = macos ] && [ "$arch" = x86_64 ] && [ "$(sysctl -n sysctl.proc_translated 2>/dev/null)" = 1 ]; then arch=arm64; fi

file=axtui-$os-$arch.tar.gz
if [ -n "${AXTUI_VERSION:-}" ]; then
  base=$releases/download/v${AXTUI_VERSION#v}
else
  base=$releases/latest/download
fi

command -v curl >/dev/null 2>&1 || die "curl is needed"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

say "downloading $file"
curl -fsSL "$base/$file" -o "$tmp/$file" || die "couldn't download $base/$file"
curl -fsSL "$base/SHA256SUMS" -o "$tmp/SHA256SUMS" || die "couldn't download $base/SHA256SUMS"

want=$(awk -v f="$file" '$2 == f || $2 == "*" f {print $1}' "$tmp/SHA256SUMS")
[ -n "$want" ] || die "SHA256SUMS doesn't list $file"
if command -v sha256sum >/dev/null 2>&1; then
  got=$(sha256sum "$tmp/$file" | awk '{print $1}')
else
  got=$(shasum -a 256 "$tmp/$file" | awk '{print $1}')
fi
[ "$got" = "$want" ] || die "$file doesn't match its checksum; not installing it"

tar -xzf "$tmp/$file" -C "$tmp"
[ -x "$tmp/axtui/bin/axtui" ] || die "$file doesn't hold axtui/bin/axtui"
version=$("$tmp/axtui/bin/axtui" --version 2>/dev/null | awk '{print $2}') || die "the downloaded axtui doesn't run on this machine"

# Each version gets its own folder, and `current` points at the one in use, so an update replaces nothing in place.
mkdir -p "$home" "$bin_dir"
rm -rf "$home/$version"
mv "$tmp/axtui" "$home/$version"
ln -sfn "$version" "$home/current"
ln -sf "$home/current/bin/axtui" "$bin_dir/axtui"
say "installed axtui $version in $home/$version"

case ":$PATH:" in
  *":$bin_dir:"*) say "run: axtui --help" ;;
  *)
    say "$bin_dir isn't on your PATH. Add it, for example:"
    printf '    echo '\''export PATH="%s:$PATH"'\'' >> ~/.%src\n' "$bin_dir" "$(basename "${SHELL:-sh}")"
    ;;
esac
