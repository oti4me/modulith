#!/bin/bash
# Builds the macOS installer (a .pkg) from a release folder laid out as
#   <folder>/VST3/Modulith.vst3, Modulith FX.vst3
#   <folder>/Components/Modulith.component, Modulith FX.component
#   <folder>/Applications/Modulith.app, Modulith FX.app
#
#   scripts/make-macos-installer.sh <folder> <version> <output.pkg>
#
# Each bundle is its own choice (Customize leaves any out). It installs for all users
# (/Library, /Applications) or for the current user only (~/Library, ~/Applications). The
# package is not signed with a Developer ID yet: macOS asks to allow it on first open.

set -euo pipefail

if [ $# -ne 3 ]; then
  echo "usage: $0 <release folder> <version> <output.pkg>" >&2
  exit 2
fi
source_dir="$(cd "$1" && pwd)"
version="$2"
output="$3"
here="$(cd "$(dirname "$0")/.." && pwd)"
resources_in="$here/packaging/macos/resources"
scripts_dir="$here/packaging/macos/scripts"

work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/packages" "$work/resources"

# One component package per bundle: <choice id>|<bundle path in the folder>|<install folder>
components=(
  "synth-vst3|VST3/Modulith.vst3|/Library/Audio/Plug-Ins/VST3"
  "synth-au|Components/Modulith.component|/Library/Audio/Plug-Ins/Components"
  "synth-app|Applications/Modulith.app|/Applications"
  "fx-vst3|VST3/Modulith FX.vst3|/Library/Audio/Plug-Ins/VST3"
  "fx-au|Components/Modulith FX.component|/Library/Audio/Plug-Ins/Components"
  "fx-app|Applications/Modulith FX.app|/Applications"
)

for entry in "${components[@]}"; do
  IFS='|' read -r id bundle location <<< "$entry"
  test -d "$source_dir/$bundle" || { echo "missing: $source_dir/$bundle" >&2; exit 1; }
  root="$work/root-$id"
  mkdir -p "$root"
  ditto "$source_dir/$bundle" "$root/$(basename "$bundle")"
  # Installed where it is meant to go, never moved to wherever an older copy happens to be.
  plist="$work/$id.plist"
  pkgbuild --analyze --root "$root" "$plist" > /dev/null
  i=0
  while plutil -extract "$i" xml1 -o - "$plist" > /dev/null 2>&1; do
    plutil -replace "$i.BundleIsRelocatable" -bool NO "$plist"
    i=$((i + 1))
  done
  scripts=()
  case "$id" in *-au) scripts=(--scripts "$scripts_dir") ;; esac
  pkgbuild --root "$root" --component-plist "$plist" --install-location "$location" \
    --identifier "io.github.oti4me.modulith.pkg.$id" --version "$version" \
    ${scripts[@]+"${scripts[@]}"} "$work/packages/$id.pkg" > /dev/null
done

for page in welcome.html conclusion.html; do
  sed "s/@VERSION@/$version/g" "$resources_in/$page" > "$work/resources/$page"
done

choice() { # id, title, description
  printf '  <choice id="%s" title="%s" description="%s">\n    <pkg-ref id="io.github.oti4me.modulith.pkg.%s"/>\n  </choice>\n' "$1" "$2" "$3" "$1"
}

{
  cat <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>Modulith $version</title>
  <welcome file="welcome.html" mime-type="text/html"/>
  <conclusion file="conclusion.html" mime-type="text/html"/>
  <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
  <domains enable_localSystem="true" enable_currentUserHome="true" enable_anywhere="false"/>
  <volume-check>
    <allowed-os-versions><os-version min="12.0"/></allowed-os-versions>
  </volume-check>
  <choices-outline>
    <line choice="synth">
      <line choice="synth-vst3"/>
      <line choice="synth-au"/>
      <line choice="synth-app"/>
    </line>
    <line choice="fx">
      <line choice="fx-vst3"/>
      <line choice="fx-au"/>
      <line choice="fx-app"/>
    </line>
  </choices-outline>
  <choice id="synth" title="Modulith" description="The synthesizer: an instrument for MIDI tracks."/>
  <choice id="fx" title="Modulith FX" description="The lanes, effects and modulation as an audio effect."/>
XML
  choice synth-vst3 "VST3" "Modulith as a VST3 plugin."
  choice synth-au "Audio Unit" "Modulith as an Audio Unit (Logic, GarageBand and other AU hosts)."
  choice synth-app "Standalone app" "Modulith as an app of its own, in Applications."
  choice fx-vst3 "VST3" "Modulith FX as a VST3 plugin."
  choice fx-au "Audio Unit" "Modulith FX as an Audio Unit."
  choice fx-app "Standalone app" "Modulith FX as an app of its own, in Applications."
  for entry in "${components[@]}"; do
    IFS='|' read -r id _ _ <<< "$entry"
    printf '  <pkg-ref id="io.github.oti4me.modulith.pkg.%s" version="%s">%s.pkg</pkg-ref>\n' "$id" "$version" "$id"
  done
  echo '</installer-gui-script>'
} > "$work/distribution.xml"

productbuild --distribution "$work/distribution.xml" --resources "$work/resources" \
  --package-path "$work/packages" "$output" > /dev/null
echo "Built $output"
