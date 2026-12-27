// SPDX-License-Identifier: MIT
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "Render/Software/RendererSoft.h"
#include "softglrender_rattle.h"

static uint32_t f2u(float x) {
  uint32_t u;
  std::memcpy(&u, &x, sizeof(u));
  return u;
}

static double median(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  size_t m = v.size() / 2;
  return (v.size() % 2 == 0) ? 0.5 * (v[m - 1] + v[m]) : v[m];
}

// Provided by unmodified vs fixed RendererSoft.cpp linked under distinct symbol names via objcopy,
// or by passing --mode orig|fixed on separate binaries using identical interleaved FFI comparison.
int main() {
  SoftGL::RendererSoft renderer;
  const size_t maxN = 64;
  alignas(32) float in0[maxN], in1[maxN], in2[maxN];
  alignas(32) float out_cpp[maxN], out_rbase[maxN], out_ropt[maxN];
  const float *varsIn[3] = {in0, in1, in2};

  // 1) Exhaustive parity check against libsoftglrender_rattle.so across n = 0..64.
  int parity_mismatches = 0;
  int signed_zero_mismatches = 0;

  for (size_t n = 0; n <= maxN; n++) {
    for (size_t i = 0; i < maxN; i++) {
      in0[i] = float(i + 1) * 0.33333334f - 4.0f;
      in1[i] = float(maxN - i) * 0.2173913f - 3.0f;
      in2[i] = float(int(i) - 32) * 0.14285715f;
      out_cpp[i] = 999.0f;
      out_rbase[i] = 999.0f;
      out_ropt[i] = 999.0f;
    }
    glm::aligned_vec4 bc(0.25f, 0.5f, 0.25f, 0.0f);
    renderer.interpolateBarycentricSIMD(out_cpp, varsIn, n, bc);
    softglrender_rattle_interpolate_base(out_rbase, maxN, in0, maxN, in1, maxN, in2, maxN, n, bc[0], bc[1], bc[2]);
    softglrender_rattle_interpolate_opt(out_ropt, maxN, in0, maxN, in1, maxN, in2, maxN, n, bc[0], bc[1], bc[2]);
    for (size_t i = 0; i < maxN; i++) {
      if (f2u(out_rbase[i]) != f2u(out_ropt[i]) || f2u(out_cpp[i]) != f2u(out_ropt[i])) {
        parity_mismatches++;
        if (parity_mismatches <= 10) {
          printf("PARITY DIFF n=%zu i=%zu cpp=0x%08x rbase=0x%08x ropt=0x%08x\n",
                 n, i, f2u(out_cpp[i]), f2u(out_rbase[i]), f2u(out_ropt[i]));
        }
      }
    }

    // Signed-zero check (-0.0 * 1.0 + -0.0 * 1.0 + -0.0 * 1.0 == -0.0).
    for (size_t i = 0; i < maxN; i++) {
      in0[i] = -0.0f; in1[i] = -0.0f; in2[i] = -0.0f;
      out_cpp[i] = 1.0f; out_rbase[i] = 1.0f; out_ropt[i] = 1.0f;
    }
    bc = glm::aligned_vec4(1.0f, 1.0f, 1.0f, 0.0f);
    renderer.interpolateBarycentricSIMD(out_cpp, varsIn, n, bc);
    softglrender_rattle_interpolate_base(out_rbase, maxN, in0, maxN, in1, maxN, in2, maxN, n, bc[0], bc[1], bc[2]);
    softglrender_rattle_interpolate_opt(out_ropt, maxN, in0, maxN, in1, maxN, in2, maxN, n, bc[0], bc[1], bc[2]);
    for (size_t i = 0; i < n; i++) {
      if (f2u(out_cpp[i]) != f2u(out_ropt[i]) || f2u(out_rbase[i]) != f2u(out_ropt[i])) {
        signed_zero_mismatches++;
        if (signed_zero_mismatches <= 10) {
          printf("SZERO DIFF n=%zu i=%zu cpp=0x%08x rbase=0x%08x ropt=0x%08x\n",
                 n, i, f2u(out_cpp[i]), f2u(out_rbase[i]), f2u(out_ropt[i]));
        }
      }
    }
  }

  // Also check exact SSE tail index helper.
  int tail_end_ok = 1;
  for (size_t n = 0; n <= 64; n++) {
    size_t idx = n & ~7ul;
    size_t expected = idx + ((n - idx) & ~3ul);
    size_t got = softglrender_rattle_fixed_sse_tail_end(n, idx);
    if (got != expected) {
      printf("TAIL END DIFF n=%zu idx=%zu got=%zu expected=%zu\n", n, idx, got, expected);
      tail_end_ok = 0;
    }
  }
  printf("PARITY: general_mismatches=%d signed_zero_mismatches=%d tail_end_ok=%d\n",
         parity_mismatches, signed_zero_mismatches, tail_end_ok);

  // 2) Pinned CPU-0 interleaved benchmark (25 rounds after warmup).
  for (size_t i = 0; i < maxN; i++) {
    in0[i] = float(i + 1) * 0.25f;
    in1[i] = float(maxN - i) * 0.125f;
    in2[i] = float(int(i) - 16) * 0.5f;
  }
  glm::aligned_vec4 bc(0.25f, 0.5f, 0.25f, 0.0f);
  volatile float sink = 0.0f;

  const size_t sizes[] = {12, 13, 15, 20, 22, 23, 24, 32};
  const int iters = 1000000;
  const int rounds = 25;

  for (size_t n : sizes) {
    // Warmup
    for (int k = 0; k < 50000; k++) {
      renderer.interpolateBarycentricSIMD(out_cpp, varsIn, n, bc);
      softglrender_rattle_interpolate_base(out_rbase, maxN, in0, maxN, in1, maxN, in2, maxN, n, bc[0], bc[1], bc[2]);
      softglrender_rattle_interpolate_opt(out_ropt, maxN, in0, maxN, in1, maxN, in2, maxN, n, bc[0], bc[1], bc[2]);
    }
    std::vector<double> t_cpp, t_rbase, t_ropt;
    t_cpp.reserve(rounds);
    t_rbase.reserve(rounds);
    t_ropt.reserve(rounds);
    for (int r = 0; r < rounds; r++) {
      auto run_cpp = [&]() {
        auto a = std::chrono::steady_clock::now();
        for (int k = 0; k < iters; k++) {
          bc[0] = float((k & 7) + 1) * 0.1f;
          renderer.interpolateBarycentricSIMD(out_cpp, varsIn, n, bc);
          sink = out_cpp[n - 1];
        }
        auto b = std::chrono::steady_clock::now();
        t_cpp.push_back(std::chrono::duration<double, std::nano>(b - a).count() / iters);
      };
      auto run_rbase = [&]() {
        auto a = std::chrono::steady_clock::now();
        for (int k = 0; k < iters; k++) {
          float bc0 = float((k & 7) + 1) * 0.1f;
          softglrender_rattle_interpolate_base(out_rbase, maxN, in0, maxN, in1, maxN, in2, maxN, n, bc0, bc[1], bc[2]);
          sink = out_rbase[n - 1];
        }
        auto b = std::chrono::steady_clock::now();
        t_rbase.push_back(std::chrono::duration<double, std::nano>(b - a).count() / iters);
      };
      auto run_ropt = [&]() {
        auto a = std::chrono::steady_clock::now();
        for (int k = 0; k < iters; k++) {
          float bc0 = float((k & 7) + 1) * 0.1f;
          softglrender_rattle_interpolate_opt(out_ropt, maxN, in0, maxN, in1, maxN, in2, maxN, n, bc0, bc[1], bc[2]);
          sink = out_ropt[n - 1];
        }
        auto b = std::chrono::steady_clock::now();
        t_ropt.push_back(std::chrono::duration<double, std::nano>(b - a).count() / iters);
      };
      if (r % 3 == 0) { run_cpp(); run_rbase(); run_ropt(); }
      else if (r % 3 == 1) { run_rbase(); run_ropt(); run_cpp(); }
      else { run_ropt(); run_cpp(); run_rbase(); }
    }
    printf("BENCH n=%2zu cpp=%.2f ns  rbase=%.2f ns  ropt=%.2f ns (sink=%.2f)\n",
           n, median(t_cpp), median(t_rbase), median(t_ropt), sink);
  }
  return (parity_mismatches == 0 && signed_zero_mismatches == 0 && tail_end_ok) ? 0 : 1;
}
