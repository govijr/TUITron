#!/bin/sh
# Installs TUItron Desktop (the tuitron command) from a GitHub release, on macOS or Linux.
#
#   curl -fsSL https://raw.githubusercontent.com/govijr/TUITron/main/install.sh | sh
#
# Settings, as environment variables:
#   TUITRON_VERSION    a version such as 0.2.0 (default: the latest release)
#   TUITRON_HOME       where it's unpacked (default: ~/.tuitron)
#   TUITRON_BIN_DIR    where the tuitron link goes (default: ~/.local/bin)
#   TUITRON_RELEASES   where releases are downloaded from (default: this repository's GitHub releases)
#
# Nothing outside those two folders is touched, and nothing needs sudo. To uninstall:
#   rm -rf ~/.tuitron ~/.local/bin/tuitron
set -eu

repo=govijr/TUITron
home=${TUITRON_HOME:-$HOME/.tuitron}
bin_dir=${TUITRON_BIN_DIR:-$HOME/.local/bin}
releases=${TUITRON_RELEASES:-https://github.com/$repo/releases}

say() { printf 'tuitron: %s\n' "$*"; }
die() { printf 'tuitron: %s\n' "$*" >&2; exit 1; }

case "$(uname -s)" in
  Darwin) os=macos ;;
  Linux) os=linux ;;
  *) die "this installer is for macOS and Linux; on Windows, download tuitron-windows-x86_64.zip from $releases" ;;
esac
case "$(uname -m)" in
  arm64 | aarch64) arch=arm64 ;;
  x86_64 | amd64) arch=x86_64 ;;
  *) die "no release for $(uname -m) yet; build from source: https://github.com/$repo#building" ;;
esac
# A shell running under Rosetta reports x86_64 on an Apple silicon Mac; take the native build there.
if [ "$os" = macos ] && [ "$arch" = x86_64 ] && [ "$(sysctl -n sysctl.proc_translated 2>/dev/null)" = 1 ]; then arch=arm64; fi

file=tuitron-$os-$arch.tar.gz
if [ -n "${TUITRON_VERSION:-}" ]; then
  base=$releases/download/v${TUITRON_VERSION#v}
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
[ -x "$tmp/tuitron/bin/tuitron" ] || die "$file doesn't hold tuitron/bin/tuitron"
version=$("$tmp/tuitron/bin/tuitron" --version 2>/dev/null | awk '{print $2}') || die "the downloaded tuitron doesn't run on this machine"

# Each version gets its own folder, and `current` points at the one in use, so an update replaces nothing in place.
mkdir -p "$home" "$bin_dir"
rm -rf "$home/$version"
mv "$tmp/tuitron" "$home/$version"
ln -sfn "$version" "$home/current"
ln -sf "$home/current/bin/tuitron" "$bin_dir/tuitron"
say "installed tuitron $version in $home/$version"

case ":$PATH:" in
  *":$bin_dir:"*) say "run: tuitron --help" ;;
  *)
    say "$bin_dir isn't on your PATH. Add it, for example:"
    printf '    echo '\''export PATH="%s:$PATH"'\'' >> ~/.%src\n' "$bin_dir" "$(basename "${SHELL:-sh}")"
    ;;
esac
