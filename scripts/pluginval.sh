#!/usr/bin/env bash
# Validate a plugin with pluginval, pinned (spec map B34, DESIGN.md T18):
#   scripts/pluginval.sh <plugin> [pluginval options...]
#
# Gets Tracktion's pluginval release for this OS into build/pluginval (download/ holds the
# archive, kept for the next run; bin/ is unpacked from it every run), checks the archive's
# SHA-256 before anything is unpacked or run, and validates <plugin> (a .vst3 bundle, or a
# .component the system has registered) at strictness 8. Extra options are passed on, for
# example --skip-gui-tests or --output-dir <dir>.
#
# Exit status: pluginval's (0 every test passed, 1 a test failed); 2 usage; 3 no SHA-256 is
# pinned for this OS (nothing downloaded or run); 4 the download failed or its SHA-256 did
# not match (the archive is deleted).
#
# Environment: PLUGINVAL_DIR (default build/pluginval), PLUGINVAL_STRICTNESS (default 8).
set -euo pipefail

VERSION=v1.0.4
# SHA-256 of each release archive (GitHub publishes no digests for this release). macOS:
# hashed from the archive whose app carries Tracktion's Developer ID signature, notarized.
# Linux and Windows: NOT PINNED YET; until they are, this script refuses to run there (exit 3).
pinned_sha256() {
  case "$1" in
    macOS) echo "3c4c533bda0c5059eea3ddaea752d757ee2025041f0f47e6bcb0e87f6082b29f" ;;
    Linux) echo "" ;;
    Windows) echo "" ;;
  esac
}

if [ $# -lt 1 ] || [ "$1" = "-h" ] || [ "$1" = "--help" ]; then
  awk 'NR == 1 { next } /^#/ { sub(/^# ?/, ""); print; next } { exit }' "$0"
  [ $# -lt 1 ] && exit 2
  exit 0
fi
if [ ! -e "$1" ]; then
  echo "pluginval.sh: no plugin at '$1'" >&2
  exit 2
fi
plugin="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"  # absolute: the script changes directory
shift

case "$(uname -s)" in
  Darwin) os=macOS exe=bin/pluginval.app/Contents/MacOS/pluginval ;;
  Linux) os=Linux exe=bin/pluginval ;;
  MINGW* | MSYS* | CYGWIN*) os=Windows exe=bin/pluginval.exe ;;
  *) echo "pluginval.sh: unsupported OS $(uname -s)" >&2; exit 2 ;;
esac
sha="$(pinned_sha256 "$os")"
if [ -z "$sha" ]; then
  echo "pluginval.sh: no SHA-256 is pinned for pluginval_$os.zip ($VERSION); not downloading or running it" >&2
  exit 3
fi

cd "$(dirname "$0")/.."
dir="${PLUGINVAL_DIR:-build/pluginval}"
zip="$dir/download/pluginval_$os.zip"
mkdir -p "$dir/download"
sha_of() { cmake -E sha256sum "$1" | cut -d ' ' -f 1; }
if [ ! -f "$zip" ]; then
  url="https://github.com/Tracktion/pluginval/releases/download/$VERSION/pluginval_$os.zip"
  echo "pluginval.sh: downloading $url"
  if ! curl -fsSL --retry 3 -o "$zip.part" "$url"; then
    rm -f "$zip.part"
    echo "pluginval.sh: download failed" >&2
    exit 4
  fi
  mv "$zip.part" "$zip"
fi
actual="$(sha_of "$zip")"
if [ "$actual" != "$sha" ]; then
  rm -f "$zip"
  echo "pluginval.sh: SHA-256 mismatch for pluginval_$os.zip: got $actual, pinned $sha (archive deleted)" >&2
  exit 4
fi

rm -rf "${dir:?}/bin"
mkdir -p "$dir/bin"
(cd "$dir/bin" && cmake -E tar xf "../download/pluginval_$os.zip")
[ "$os" = Windows ] || chmod +x "$dir/$exe"

echo "pluginval.sh: pluginval $VERSION ($os, SHA-256 checked), strictness ${PLUGINVAL_STRICTNESS:-8}: $plugin"
"$dir/$exe" --strictness-level "${PLUGINVAL_STRICTNESS:-8}" "$@" --validate "$plugin"
