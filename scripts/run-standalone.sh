#!/usr/bin/env bash
# Build (dev preset) and launch the Modulith standalone app (the plugin's Standalone format).
set -euo pipefail
cd "$(dirname "$0")/.."

preset="${MODULITH_PRESET:-dev}"
if [ ! -f "build/${preset}/CMakeCache.txt" ]; then
  cmake --preset "${preset}"
fi
cmake --build --preset "${preset}" --target modulith_plugin_Standalone

exec "$(dirname "$0")/run-quick.sh"
