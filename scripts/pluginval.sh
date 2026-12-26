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
# On Linux it runs under gdb, if there is one, and is run again if it dies of a fault that this
# release brings with it (scripts/pluginval_linux.py).
#
# Exit status: pluginval's (0 every test passed, 1 a test failed or it crashed); 2 usage, or an
# OS with no pinned archive (nothing downloaded or run); 4 the download failed or its SHA-256
# did not match (the archive is deleted).
#
# Environment: PLUGINVAL_DIR (default build/pluginval), PLUGINVAL_STRICTNESS (default 8),
# PLUGINVAL_SILENCE_MS (default 300000): how long a test may say nothing before the run is ended.
set -euo pipefail

VERSION=v1.0.4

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

# The release archive for this OS, its SHA-256 and the executable in it. GitHub publishes no
# digests for this release (2024-12-04), so each archive was hashed when it was pinned:
# macOS's from the archive whose app carries Tracktion's Developer ID signature, notarized;
# Linux's (an x86-64 executable, glibc 2.35 or later) and Windows's (an x86-64 executable)
# from the archives the release served on 2026-12-05, of the sizes GitHub lists for them.
case "$(uname -s)" in
  Darwin)
    os=macOS exe=bin/pluginval.app/Contents/MacOS/pluginval
    sha=3c4c533bda0c5059eea3ddaea752d757ee2025041f0f47e6bcb0e87f6082b29f ;;
  Linux)
    os=Linux exe=bin/pluginval
    sha=c01c49d8063965c4c2dea8324468336768f5c9139e0b1caebde14c2400b55352 ;;
  MINGW* | MSYS* | CYGWIN*)
    os=Windows exe=bin/pluginval.exe
    sha=c08e61ce3b96db41636f8ec7e76f4c7e2c13ebdac7fa1b5a1f52b4f32ec715ab ;;
  *) echo "pluginval.sh: no pluginval archive is pinned for $(uname -s)" >&2; exit 2 ;;
esac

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
# pluginval takes a test for hung that has said nothing for 30 s, unless it is told otherwise. Its test
# "auval" is one long silence: at this strictness Apple's auval plays 20 simulated seconds of audio, with
# other threads at the plugin meanwhile (-stress 20). The whole piano needs more than 30 s for them on
# GitHub's Macs. A plugin that does hang is still found, five minutes later.
set -- "$dir/$exe" --strictness-level "${PLUGINVAL_STRICTNESS:-8}" \
  --timeout-ms "${PLUGINVAL_SILENCE_MS:-300000}" "$@" --validate "$plugin"
# On Linux this pluginval may crash by a fault of its own as it deletes the plugin, after its last test.
if [ "$os" = Linux ]; then
  python3 scripts/pluginval_linux.py "$@"
else
  "$@"
fi
