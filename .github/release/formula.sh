#!/usr/bin/env bash
# Writes the Homebrew formula for a release, from its SHA256SUMS.
#   formula.sh VERSION SHA256SUMS > axtui.rb
set -euo pipefail
version=$1 sums=$2
repo=${GITHUB_REPOSITORY:-govijr/TUITron}
sha() { awk -v f="$1" '$2 == f || $2 == "*" f {print $1}' "$sums"; }
url() { echo "https://github.com/$repo/releases/download/v$version/$1"; }
for f in axtui-macos-arm64.tar.gz axtui-macos-x86_64.tar.gz axtui-linux-arm64.tar.gz axtui-linux-x86_64.tar.gz; do
  [ -n "$(sha "$f")" ] || { echo "formula.sh: $f isn't in $sums" >&2; exit 1; }
done
cat <<RUBY
# Written by .github/release/formula.sh in $repo for v$version.
class Axtui < Formula
  desc "Ship terminal UI programs as desktop apps"
  homepage "https://github.com/$repo"
  version "$version"
  license "MIT"

  on_macos do
    on_arm do
      url "$(url axtui-macos-arm64.tar.gz)"
      sha256 "$(sha axtui-macos-arm64.tar.gz)"
    end
    on_intel do
      url "$(url axtui-macos-x86_64.tar.gz)"
      sha256 "$(sha axtui-macos-x86_64.tar.gz)"
    end
  end

  on_linux do
    on_arm do
      url "$(url axtui-linux-arm64.tar.gz)"
      sha256 "$(sha axtui-linux-arm64.tar.gz)"
    end
    on_intel do
      url "$(url axtui-linux-x86_64.tar.gz)"
      sha256 "$(sha axtui-linux-x86_64.tar.gz)"
    end
  end

  def install
    # axtui finds axtui-host beside itself, and both find their libraries in ../lib.
    libexec.install "bin", "lib"
    bin.install_symlink libexec/"bin/axtui"
  end

  test do
    assert_match version.to_s, shell_output("#{bin}/axtui --version")
  end
end
RUBY
