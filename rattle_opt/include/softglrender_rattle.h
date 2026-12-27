/* SPDX-License-Identifier: MIT */
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Preconditions:
 *   - out_ptr, in0_ptr, in1_ptr, in2_ptr are non-NULL and non-aliasing.
 *   - out_len >= n, in0_len >= n, in1_len >= n, in2_len >= n.
 * Postconditions (proved for the x86-64 Linux Rattle kernels):
 *   - For all j < n: out[j] == fma(in2[j], bc2, fma(in1[j], bc1, in0[j] * bc0))
 *     (canonicalized IEEE-754 binary32, 0 ULP).
 *   - For all n <= j < out_len: out[j] is preserved unchanged.
 */
void softglrender_rattle_interpolate_base(
    float *out_ptr, size_t out_len,
    const float *in0_ptr, size_t in0_len,
    const float *in1_ptr, size_t in1_len,
    const float *in2_ptr, size_t in2_len,
    size_t n, float bc0, float bc1, float bc2);

void softglrender_rattle_interpolate_opt(
    float *out_ptr, size_t out_len,
    const float *in0_ptr, size_t in0_len,
    const float *in1_ptr, size_t in1_len,
    const float *in2_ptr, size_t in2_len,
    size_t n, float bc0, float bc1, float bc2);

/*
 * Precondition: idx <= n.
 * Postcondition: result == idx + ((n - idx) & ~3), idx <= result <= n,
 *   and (idx + 4 <= n) => (idx + 4 <= result).
 */
size_t softglrender_rattle_fixed_sse_tail_end(size_t n, size_t idx);

#ifdef __cplusplus
}
#endif
