#!/usr/bin/env bash
# Copy the built plugins into the current user's plugin folders.
# Usage: scripts/install-plugins.sh [preset]   (default: release)
# Builds never do this implicitly (COPY_PLUGIN_AFTER_BUILD is off).
set -euo pipefail
cd "$(dirname "$0")/.."

preset="${1:-release}"
case "${preset}" in
  debug|dev|asan|tsan|tidy|cppcheck) config="Debug" ;;
  relwithdebinfo) config="RelWithDebInfo" ;;
  *) config="Release" ;;
esac
artefacts="build/${preset}/src/modulith_plugin_artefacts/${config}"
fx_artefacts="build/${preset}/src/modulith_fx_artefacts/${config}"
[ -d "${artefacts}" ] || { echo "No plugin build found at ${artefacts}"; exit 1; }

copy() {
  local source="$1" destination="$2"
  [ -e "${source}" ] || return 0
  mkdir -p "${destination}"
  rm -rf "${destination}/$(basename "${source}")"
  cp -R "${source}" "${destination}/"
  echo "Installed $(basename "${source}") -> ${destination}"
}

case "$(uname -s)" in
  Darwin)
    copy "${artefacts}/VST3/Modulith.vst3" "${HOME}/Library/Audio/Plug-Ins/VST3"
    copy "${artefacts}/AU/Modulith.component" "${HOME}/Library/Audio/Plug-Ins/Components"
    copy "${fx_artefacts}/VST3/Modulith FX.vst3" "${HOME}/Library/Audio/Plug-Ins/VST3"
    copy "${fx_artefacts}/AU/Modulith FX.component" "${HOME}/Library/Audio/Plug-Ins/Components"
    # Make the AU visible to hosts without logging out.
    killall -9 AudioComponentRegistrar 2>/dev/null || true ;;
  Linux)
    copy "${artefacts}/VST3/Modulith.vst3" "${HOME}/.vst3"
    copy "${artefacts}/LV2/Modulith.lv2" "${HOME}/.lv2"
    copy "${fx_artefacts}/VST3/Modulith FX.vst3" "${HOME}/.vst3"
    copy "${fx_artefacts}/LV2/Modulith FX.lv2" "${HOME}/.lv2" ;;
  *)
    copy "${artefacts}/VST3/Modulith.vst3" "${LOCALAPPDATA:-$HOME}/Programs/Common/VST3"
    copy "${fx_artefacts}/VST3/Modulith FX.vst3" "${LOCALAPPDATA:-$HOME}/Programs/Common/VST3" ;;
esac

# The sampled instruments the factory presets use (scripts/fetch-samples.sh fetches them), into
# the Multisamples folder beside the presets.
samples="$(cd "$(dirname "$0")/.." && pwd)/samples"
if [ -d "${samples}" ]; then
  for instrument in "${samples}"/*/; do
    [ -d "${instrument}" ] && copy "${instrument%/}" "${HOME}/Music/Modulith/Multisamples/Factory"
  done
else
  echo "No sampled instruments to install (run scripts/fetch-samples.sh for the sampled piano presets)"
fi
