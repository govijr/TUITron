#!/usr/bin/env bash
# Writes the Homebrew formula for a release, from its SHA256SUMS.
#   formula.sh VERSION SHA256SUMS > tuitron.rb
set -euo pipefail
version=$1 sums=$2
repo=${GITHUB_REPOSITORY:-govijr/TUITron}
sha() { awk -v f="$1" '$2 == f || $2 == "*" f {print $1}' "$sums"; }
url() { echo "https://github.com/$repo/releases/download/v$version/$1"; }
for f in tuitron-macos-arm64.tar.gz tuitron-macos-x86_64.tar.gz tuitron-linux-arm64.tar.gz tuitron-linux-x86_64.tar.gz; do
  [ -n "$(sha "$f")" ] || { echo "formula.sh: $f isn't in $sums" >&2; exit 1; }
done
cat <<RUBY
# Written by .github/release/formula.sh in $repo for v$version.
class Tuitron < Formula
  desc "Ship terminal UI programs as desktop apps"
  homepage "https://github.com/$repo"
  version "$version"
  license "MIT"

  on_macos do
    on_arm do
      url "$(url tuitron-macos-arm64.tar.gz)"
      sha256 "$(sha tuitron-macos-arm64.tar.gz)"
    end
    on_intel do
      url "$(url tuitron-macos-x86_64.tar.gz)"
      sha256 "$(sha tuitron-macos-x86_64.tar.gz)"
    end
  end

  on_linux do
    on_arm do
      url "$(url tuitron-linux-arm64.tar.gz)"
      sha256 "$(sha tuitron-linux-arm64.tar.gz)"
    end
    on_intel do
      url "$(url tuitron-linux-x86_64.tar.gz)"
      sha256 "$(sha tuitron-linux-x86_64.tar.gz)"
    end
  end

  def install
    # tuitron finds tuitron-host beside itself, and both find their libraries in ../lib.
    libexec.install "bin", "lib"
    bin.install_symlink libexec/"bin/tuitron"
  end

  test do
    assert_match version.to_s, shell_output("#{bin}/tuitron --version")
  end
end
RUBY
