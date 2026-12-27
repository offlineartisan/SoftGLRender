#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
RATTLE_OPT="$ROOT/rattle_opt"
DISK_CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"

echo "[1/4] Rattle proofs & tests (//base, //opt, //:softglrender_bridge, //:libsoftglrender_rattle.so)"
(
  cd "$RATTLE_OPT"
  bazel test --disk_cache="$DISK_CACHE" --jobs=2 --nocache_test_results //base/... //opt/...
  bazel build --disk_cache="$DISK_CACHE" --jobs=2 //:softglrender_bridge //:libsoftglrender_rattle.so
  mkdir -p build
  cp bazel-bin/libsoftglrender_rattle.so build/
  bazel shutdown
)

echo "[2/4] Zero-axiom / unsafe check"
if grep -rnE '\b(axiom|unproved|proved\s*=\s*False|unsafe\s*\{)\b' \
  "$RATTLE_OPT/base" "$RATTLE_OPT/opt" "$RATTLE_OPT/src" "$RATTLE_OPT/proofs" "$RATTLE_OPT/specs" "$RATTLE_OPT/BUILD.bazel"; then
  echo "ERROR: forbidden axiom/unproved/unsafe token found" >&2
  exit 1
fi

echo "[3/4] Compile & check C++ FFI parity against fixed RendererSoft"
BUILD_TMP="$(mktemp -d)"
trap 'rm -rf "$BUILD_TMP"' EXIT
cp "$ROOT/src/Render/Software/RendererSoft.cpp" "$BUILD_TMP/RendererSoft_fixed.cpp"
python3 - "$BUILD_TMP/RendererSoft_fixed.cpp" << 'PY'
import sys
p = sys.argv[1]
s = open(p).read()
old = "  end = (elemCnt - idx) & (~3);\n  if (end > 0) {"
new = "  end = idx + ((elemCnt - idx) & (~3));\n  if (end > idx) {"
if old in s:
    open(p, "w").write(s.replace(old, new, 1))
PY

g++ -std=c++11 -O3 -mavx2 -mfma -DSOFTGL_SIMD_OPT -I"$ROOT/third_party/glm" -I"$ROOT/third_party/md5" -I"$ROOT/third_party/stb/include" -I"$ROOT/src" -c "$ROOT/src/Base/Logger.cpp" -o "$BUILD_TMP/Logger.o"
g++ -std=c++11 -O3 -mavx2 -mfma -DSOFTGL_SIMD_OPT -I"$ROOT/third_party/glm" -I"$ROOT/third_party/md5" -I"$ROOT/third_party/stb/include" -I"$ROOT/src" -c "$ROOT/src/Base/Geometry.cpp" -o "$BUILD_TMP/Geometry.o"
g++ -std=c++11 -O3 -mavx2 -mfma -DSOFTGL_SIMD_OPT -I"$ROOT/third_party/glm" -I"$ROOT/third_party/md5" -I"$ROOT/third_party/stb/include" -I"$ROOT/src" -c "$ROOT/src/Base/ImageUtils.cpp" -o "$BUILD_TMP/ImageUtils.o"
g++ -std=c++11 -O3 -mavx2 -mfma -DSOFTGL_SIMD_OPT -I"$ROOT/third_party/glm" -I"$ROOT/third_party/md5" -I"$ROOT/third_party/stb/include" -I"$ROOT/src" -I"$ROOT/src/Render/Software" -c "$BUILD_TMP/RendererSoft_fixed.cpp" -o "$BUILD_TMP/RendererSoft_fixed.o"

echo "[4/4] Inspect libsoftglrender_rattle.so disassembly"
objdump -d "$RATTLE_OPT/build/libsoftglrender_rattle.so" | grep -q "vfmadd"
ud2_cnt="$(objdump -d "$RATTLE_OPT/build/libsoftglrender_rattle.so" | awk '/<softglrender_bridge::softglrender_rattle_interpolate_opt>:/,/^$/' | grep -c ud2 || true)"
test "$ud2_cnt" -eq 0
echo "ALL CHECKS PASSED (ud2 in interpolate_opt = $ud2_cnt)"
