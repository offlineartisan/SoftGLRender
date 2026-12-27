# Target Sheet — `keith2018/SoftGLRender`

## 1. Integration & policy rules
- **Upstream repo:** `https://github.com/keith2018/SoftGLRender`
- **Base branch:** `main` (HEAD `7efae8d`)
- **Open PRs:** 0 open PRs (checked via `gh pr list --repo keith2018/SoftGLRender --state all --limit 10`)
- **Root license:** `MIT` ([LICENSE](../LICENSE), Copyright (c) 2022 keith2018)
- **Target file header:** `src/Render/Software/RendererSoft.cpp` (MIT repo; header comment lists author only, no alternate license)
- **Copyleft check:** No copyleft license in root or target files; safe to publish `rattle-opt` on fork (`--push-rattle-opt`). Note: `third_party/md5/` carries RSA's notice and is untouched by our patch.
- **CLA / DCO / AI policy:** No `CONTRIBUTING*`, `AGENTS.md`, `CLAUDE.md`, or `.github/PULL_REQUEST_TEMPLATE*` in repo. README `Contributing` invites pull requests.
- **CI workflows:** `.github/workflows/cmake_{linux,macos,windows}.yml` exist (Release CMake build); left untouched.
- **Compiler & flags:** `CMAKE_CXX_STANDARD 11`, `-DSOFTGL_SIMD_OPT -mavx2 -mfma -O3` on non-MSVC (`CMakeLists.txt:11,140`).
- **Existing test suite:** None in repo (standalone regression test + benchmark harness required).
- **Formatting:** 2-space indent, K&R braces, matches `src/Render/Software/RendererSoft.cpp`.

## 2. Target & shipped impact map
- **Primary target (correctness + SIMD-tail bug):** `RendererSoft::interpolateBarycentricSIMD` (`src/Render/Software/RendererSoft.cpp:1116-1163`)
  - Line 1142 computes `end = (elemCnt - idx) & (~3);` (a remaining count, NOT an absolute stop index).
  - After the AVX2 8-wide loop (`elemCnt >= 8`), `idx >= 8`, while `(elemCnt - idx) & (~3)` is either `0` or `4`. So `idx < end` is **always false** whenever `elemCnt >= 12` (GCC compiles the SSE branch after AVX2 into dead code / immediate `jae` skip to scalar!).
  - Fix: `end = idx + ((elemCnt - idx) & (~3));` with `if (end > idx)`.
- **Shipped callers reaching the bug:**
  - `ViewerSoftware::loadShaders` -> `ShaderPbrIBL` (`src/Viewer/Shader/Software/PbrSoft.h:63-72`):
    `ShaderVaryings` = `vec2 + 6 * vec3` = **20 floats**.
    `varyingsAlignedSize_` rounds up to 32-byte multiple = 96 bytes (`24` floats), so all vertex and pixel varying pointers are 32-byte aligned (`simd_enabled = true`).
  - `RendererSoft::rasterizationPixelQuad` (`src/Render/Software/RendererSoft.cpp:816-819`) -> `RendererSoft::interpolateBarycentric` -> `RendererSoft::interpolateBarycentricSIMD(varsOut, varsIn, 20, bc)` runs for **every pixel in every covered 2x2 quad** of PBR meshes!
  - `ShaderBlinnPhong::ShaderVaryings` = 24 floats (exact multiple of 8, unaffected).
  - `ShaderFXAA` (2 floats), `ShaderSkybox`/`ShaderIBL*` (3 floats), `ShaderBasic` (0 floats) never enter the AVX2 loop.
- **Secondary target (out of scope for bug-fix PR):** `RendererSoft::barycentric` (`src/Render/Software/RendererSoft.cpp:1021-1055`).

## 3. Numerical contract
- **Regime B (IEEE-754 binary32, 0 ULP)** on x86-64 Linux with `-mavx2 -mfma` (exact operation order `fma(v2, bc2, fma(v1, bc1, v0 * bc0))` matching `dsp_core::dot3_fma32` / `dot3_fma_f32x8` / `dot3_fma_f32x4`).
- Note on upstream scalar tail vs SSE FMA tail: upstream scalar loop initializes `varsOut[idx] = 0; varsOut[idx] += inVar0[idx] * bc[0]; ...`, which produces 4 stores per element (no `__restrict__`) and computes `fma(v0, bc0, +0.0)` instead of `v0 * bc0`, changing signed zero (`-0.0 * +0.0 -> +0.0` vs `-0.0`).

## 4. Verification coverage & known build constraint
- Full CMake build on modern Linux (GCC 15+) fails inside vendored `third_party/glslang/SPIRV/SpvBuilder.h` due to missing `#include <cstdint>` (unrelated to software renderer).
- `src/Render/Software/RendererSoft.cpp` compiles cleanly on x86-64 Linux with the exact project flags (`-std=c++11 -O3 -mavx2 -mfma -DSOFTGL_SIMD_OPT`).
- Verification matrix:
  1. Proved Rattle crates `//base:softglrender_base`, `//opt:softglrender_opt`, `//:softglrender_bridge`, `//:libsoftglrender_rattle.so` (`#![total]`, `proved = True`, 0 axioms, 0 `unsafe`, 0 `dsp_core` duplicates).
  2. Standalone regression test & pinned CPU-0 benchmark (unmodified upstream vs fixed native backport vs `libsoftglrender_rattle.so` FFI).
  3. ASan + UBSan on native regression test.
  4. `-fstack-usage` diff on `RendererSoft.cpp`.
  5. Planted-bug checks on both Rattle proof and native test.
