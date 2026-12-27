# Flow Ledger — `keith2018/SoftGLRender`

## Step 1: Repo, License, Target & Baseline
- Upstream: `keith2018/SoftGLRender`, branch `main`, HEAD `7efae8d`.
- License: `MIT` (root `LICENSE`, permissive; no copyleft in target files).
- Open PRs: 0. No `CONTRIBUTING*`, `AGENTS.md`, `CLAUDE.md`, or AI ban.
- Target: `RendererSoft::interpolateBarycentricSIMD` (`src/Render/Software/RendererSoft.cpp:1116-1163`).
- Root cause: Line 1142 computes `end = (elemCnt - idx) & (~3);` (a remaining count, NOT an absolute end index). After the AVX2 loop (`elemCnt >= 8`), `idx >= 8` while `(elemCnt - idx) & (~3)` is `0` or `4`, so `idx < end` is always false for `elemCnt >= 12`. GCC proves the SSE branch dead after AVX2 (`cmp %ebx, %edx; jae 2f90`).
- Shipped impact: `ShaderPbrIBL::ShaderVaryings` (`src/Viewer/Shader/Software/PbrSoft.h:63-72`) has `vec2 + 6 * vec3 = 20` floats (aligned to 96 bytes = 24 floats, so all pointers are 32-byte aligned and `simd_enabled = true`). Every covered quad pixel calls `interpolateBarycentric(..., 20, ...)`.
- Full CMake build note: vendored `third_party/glslang/SPIRV/SpvBuilder.h` fails under GCC 15+ due to missing `#include <cstdint>`. `src/Render/Software/RendererSoft.cpp` compiles cleanly with `-std=c++11 -O3 -mavx2 -mfma -DSOFTGL_SIMD_OPT`.

## Step 2 & 3: Proved Rattle Kernels (`rattle-opt`)
- Crates: `//base:softglrender_base`, `//opt:softglrender_opt`, `//:softglrender_bridge`, `//:libsoftglrender_rattle.so` (`128K`).
- Properties: `#![targets("x86_64-linux")]`, `#![total]`, `proved = True`, **0 axioms**, **0 `unsafe`**, **0 `unproved`**, **0 `dsp_core` duplicates** (`dup_scan.py --min 2`).
- Reused from `@rattle_dsp_proofs//dsp_core`: `dot3_fma32`, `dot3_fma_f32x8`, `load_f32x8`, `store_f32x8`, `load_f32x4`, `clane_f32`, `lane_f32`, `zero32`, `canon`, `splat_lane_eq`, `dot3_fma_f32x8_lane`, `dot3_fma_f32_lane`.
- Proved functions:
  - `softglrender_base::interpolate_barycentric_base` (scalar `dot3_fma32` reference loop).
  - `softglrender_opt::fixed_sse_tail_end` (`idx + ((n - idx) - ((n - idx) % 4))`, proves `idx <= result <= n`, `idx + 4 <= n -> idx + 4 <= result`, `(result - idx) % 4 == 0`).
  - `softglrender_opt::interpolate_barycentric_opt` (AVX2 `f32x8` + fixed SSE `f32x4` tail + scalar `dot3_fma32`, proved 0-ULP equivalent to `base` and preserves elements `>= n`).
- `bazel test //base/... //opt/...`: 2/2 PASSED (`0.0s` each).
- Codegen check (`libsoftglrender_rattle.so`): 185 SIMD/FMA instructions (`ymm`/`xmm`/`vfmadd`) and **0** `ud2` traps inside `softglrender_bridge::softglrender_rattle_interpolate_opt`.
- Rattle planted-bug check: dropped `idx +` in `fixed_sse_tail_end` (matching the exact upstream bug) -> `bazel build //opt:softglrender_opt` failed on all 3 goals (`returns-clause-lo`, `returns-clause-runs`, `returns-clause-mult4`). Restored -> PASS.

## Step 4: Native Backport, Red/Green Regression, Parity & Benchmarks
- Environment: AMD Ryzen 9 7900X3D, x86-64 Linux, GCC, `-std=c++11 -O3 -mavx2 -mfma -DSOFTGL_SIMD_OPT`, pinned to CPU 0 (`taskset -c 0`), 25 interleaved rounds after 50,000 warmup iterations, 1,000,000 calls/round.
- Exact upstream bug fix (`fix/interpolate-barycentric-simd-tail`):
  - `end = idx + ((elemCnt - idx) & (~3));`
  - `if (end > idx) {`
- Red run on unmodified `upstream/main`:
  - Signed-zero test (`-0.0 * 1.0 + -0.0 * 1.0 + -0.0 * 1.0`): AVX2 lanes yield `0x80000000` (`-0.0`), skipped SSE tail falls into scalar loop initialized to `+0.0` and yields `0x00000000` (`+0.0`).
  - **32/32 SSE-tail mismatches** across `n = 12..15, 20..23` (`EXIT=1`).
- Green run with fix:
  - **0/32 SSE-tail mismatches** (`EXIT=0`).
- FFI parity across `n = 0..64` vs `libsoftglrender_rattle.so` (`base` and `opt`):
  - `general_mismatches = 0` (both orig and fixed).
  - `signed_zero_mismatches`: orig `208` -> fixed `96` (all `112 = 28 * 4` skipped SSE-tail lanes fixed; remaining 96 are the untouched 0..3 scalar remainder lanes).
  - `tail_end_ok = 1`.
- Pinned CPU-0 25-round medians (ns/call):
  - `n=12`: `6.35 -> 4.63` (**1.37x**) | `rbase=14.92/18.43`, `ropt=14.34/16.55`
  - `n=13`: `7.36 -> 5.26` (**1.40x**)
  - `n=15`: `9.24 -> 7.31` (**1.26x**)
  - `n=20` (`ShaderPbrIBL`): `7.25 -> 4.97` (**1.46x**) | `rbase=16.16/16.39`, `ropt=16.03/16.04`
  - `n=22`: `9.46 -> 7.18` (**1.32x**)
  - `n=23`: `10.16 -> 8.01` (**1.27x**)
  - `n=24`: `4.27 -> 4.39` (unchanged, exact multiple of 8)
  - `n=32`: `5.08 -> 5.01` (unchanged, exact multiple of 8)
- Code size (`size`): `RendererSoft.o` `.text` `103874 -> 103802` (**-72 bytes**).
- Static stack (`-fstack-usage`): `interpolateBarycentricSIMD` `48 -> 56` (+8 bytes).
- Warnings (`-Wall -Wextra`): 0 new warnings in modified lines.
