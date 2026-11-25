#!/bin/bash
# Fetches the sampled instruments the factory presets use (kept out of git) into samples/.
#
#   Upright Piano KW, FreePats, CC0 1.0 public domain (https://github.com/freepats/upright-piano-KW),
#   pinned to the commit the presets were made with. About 33 MB.
#
# install-plugins.sh copies what is here into ~/Music/Modulith/Multisamples/Factory.

set -euo pipefail
cd "$(dirname "$0")/.."

PIANO_COMMIT=570f6c60ed2eff67accad3b85d5b452e57a3ad28
PIANO_DIR="samples/Upright Piano KW"

if [ -f "$PIANO_DIR/UprightPianoKW-20220221.sfz" ]; then
  echo "Upright Piano KW: already here"
  exit 0
fi

mkdir -p samples
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT
git clone --quiet --depth 1 https://github.com/freepats/upright-piano-KW.git "$work/repo"
if [ "$(git -C "$work/repo" rev-parse HEAD)" != "$PIANO_COMMIT" ]; then
  git -C "$work/repo" fetch --quiet --depth 1 origin "$PIANO_COMMIT"
  git -C "$work/repo" -c advice.detachedHead=false checkout --quiet "$PIANO_COMMIT"
fi
mkdir -p "$PIANO_DIR"
cp -R "$work/repo/UprightPianoKW-20220221.sfz" "$work/repo/samples" "$work/repo/LICENSE" "$work/repo/README.md" "$PIANO_DIR/"
echo "Upright Piano KW: fetched into $PIANO_DIR"
