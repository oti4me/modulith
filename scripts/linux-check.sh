#!/usr/bin/env bash
# Build and test Modulith on Linux in a container, the way the CI Linux job does
# (Ubuntu 24.04, ci-linux preset, tests under Xvfb, CPack).
#
#   scripts/linux-check.sh            # run (needs docker, e.g. Docker Desktop or colima)
#
# The source is mounted read-only and copied inside the container (without build/), so the
# host tree is never written. Logs and packages land in build/linux-check/. The container's
# CPU architecture is the host's (arm64 on Apple Silicon); the CI runner is x86_64, and ARM
# Linux builds use OpenGL ES (JUCE_OPENGL_ES=1).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
out="$root/build/linux-check"
mkdir -p "$out"

cat > "$out/run.sh" <<'EOF'
#!/bin/bash
set -eo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -q >/dev/null
apt-get install -y -q --no-install-recommends \
  build-essential cmake ninja-build git ca-certificates pkg-config xvfb xauth file dpkg-dev \
  libasound2-dev libjack-jackd2-dev libfreetype-dev libfontconfig1-dev \
  libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev \
  libxrender-dev libxi-dev libegl-dev libglu1-mesa-dev mesa-common-dev libfftw3-dev libgl1-mesa-dri >/dev/null
git config --global --add safe.directory '*'
mkdir -p /work
tar -C /src --exclude=./build --exclude=./.cache -cf - . | tar -C /work -xf -
cd /work
cmake --preset ci-linux -B /build > /out/configure.log
cmake --build /build -j"$(nproc)" > /out/build.log 2>&1 || { grep -E "error" /out/build.log | head -40; exit 1; }
cd /build
xvfb-run -a ctest -j2 --output-on-failure > /out/ctest.log 2>&1 || { tail -60 /out/ctest.log; exit 1; }
grep -E "tests passed" /out/ctest.log
headless=$(find /build/src/modulith_headless_artefacts -type f -name modulith-headless | head -1)
"$headless" -o /out/smoke.wav -l 2 -m C3,E3,G3 && test -s /out/smoke.wav && echo "smoke render ok"
cpack > /out/cpack.log 2>&1 && cp /build/*.tar.gz /build/*.deb /out/ && grep generated /out/cpack.log
EOF
chmod +x "$out/run.sh"

docker run --rm -v "$root:/src:ro" -v "$out:/out" ubuntu:24.04 /out/run.sh
echo "Logs and packages: $out"
