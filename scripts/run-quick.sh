#!/usr/bin/env bash
# Launch the last-built Modulith standalone app without building.
set -euo pipefail
cd "$(dirname "$0")/.."

preset="${MODULITH_PRESET:-dev}"
case "${preset}" in
  release|package|ci-*) config="Release" ;;
  relwithdebinfo) config="RelWithDebInfo" ;;
  *) config="Debug" ;;
esac
artefacts="build/${preset}/src/modulith_plugin_artefacts/${config}/Standalone"

case "$(uname -s)" in
  Darwin)
    app="${artefacts}/Modulith.app"
    [ -d "${app}" ] || { echo "Not built yet: ${app} (run scripts/run-standalone.sh)"; exit 1; }
    exec open "${app}" ;;
  Linux)
    exec "${artefacts}/Modulith" "$@" ;;
  *)
    exec "${artefacts}/Modulith.exe" "$@" ;;
esac
