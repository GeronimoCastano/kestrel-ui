#!/usr/bin/env bash
# Prints the Homebrew formula for a KUI source release. The release asset holds
# the repository tree (kui/, engine/, third_party/, CMakeLists.txt and assets).
#
#   tools/package/homebrew_formula.sh 1.0.0 SHA256SUMS > Formula/kestrel-ui.rb
set -euo pipefail

version=${1#v}
sums=$2
base=${3:-https://github.com/GeronimoCastano/kestrel-ui/releases/download/v$version}
asset="kestrel-ui-$version.tar.gz"
line=$(grep -E "[[:space:]]\*?$asset\$" "$sums") || { echo "$sums has no $asset" >&2; exit 1; }
sha=${line%% *}

cat <<FORMULA
class KestrelUi < Formula
  desc "Native UI framework for Kestrel"
  homepage "https://github.com/GeronimoCastano/kestrel-ui"
  url "$base/$asset"
  version "$version"
  sha256 "$sha"
  license "MIT"

  livecheck do
    url :stable
    strategy :github_latest
  end

  depends_on "cmake" => :build
  depends_on "ninja" => :build
  depends_on "pkgconf" => :build
  depends_on "freetype"
  depends_on "fribidi"
  depends_on "harfbuzz"
  depends_on "libunibreak"
  depends_on "sdl3"
  depends_on "sqlite"

  uses_from_macos "curl"

  # AccessKit, which joins apps to Linux screen readers, publishes no library for ARM.
  on_linux do
    on_arm do
      depends_on "rust" => :build
    end
  end

  def install
    system "cmake", "-S", ".", "-B", "build", "-G", "Ninja",
      "-DCMAKE_BUILD_TYPE=Release", *std_cmake_args
    system "cmake", "--build", "build", "--target", "kui"
    system "cmake", "--install", "build"
  end

  test do
    assert_path_exists lib/"libkui.a"
    assert_path_exists share/"kestrel-ui/kui/app.kes"
  end
end
FORMULA
