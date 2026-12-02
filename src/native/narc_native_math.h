/* narc_native_math.h -- the math of NARC's native replacements, as pure
 * functions on host pointers (no guest state). Portable C; each kernel is
 * written so a NEON version can sit beside it under NARC_NATIVE_NEON (four
 * float lanes = one matrix row).
 *
 * Precision follows what the lifted code computes, so the default build is
 * bit-exact against it:
 *   - the SSE function (sub_001C3A10) is float throughout;
 *   - the x87 functions (D3DX, the engine's quaternion code) multiply floats
 *     into double -- exact, 24+24 bits fit in 53 -- add in double and round to
 *     float on the store, in the original order. nmath_t is that type.
 * NARC_NATIVE_X87_FLOAT makes nmath_t float: faster on a host without fast
 * doubles, at a few ULP (the differential harness measures how many). */
#ifndef NARC_NATIVE_MATH_H
#define NARC_NATIVE_MATH_H

#include <stdint.h>
#include <string.h>

#if defined(_MSC_VER)
#  pragma fp_contract(off)          /* a fused multiply-add changes the result */
#  define NM_INLINE static __forceinline
#else
#  pragma STDC FP_CONTRACT OFF
#  define NM_INLINE static inline __attribute__((always_inline))
#endif

#ifdef NARC_NATIVE_X87_FLOAT
typedef float nmath_t;
#else
typedef double nmath_t;
#endif

/* sub_001C3A10: the engine's SSE row-vector multiply of a 3x4 by a 4x4:
 * out[r] = (a0*B0 + a1*B1) + (a2*B2 + a3*B3), float lanes, rows 0-2. */
NM_INLINE void nm_mat34x44_sse(float *out, const float *a, const float *b)
{
    int r, j;
    for (r = 0; r < 3; r++) {
        const float *ar = a + r * 4;
        float o[4];
        for (j = 0; j < 4; j++) {
            float p0 = ar[0] * b[j], p1 = ar[1] * b[4 + j];
            float p2 = ar[2] * b[8 + j], p3 = ar[3] * b[12 + j];
            float s01 = p0 + p1, s23 = p2 + p3;
            o[j] = s01 + s23;
        }
        memcpy(out + r * 4, o, sizeof o);
    }
}

/* D3DXMatrixMultiply (sub_0022C97E): out = A * B, x87 order
 * out[r][c] = (A[r][0]B[0][c] + A[r][2]B[2][c]) + (A[r][1]B[1][c] + A[r][3]B[3][c]).
 * Any of out, a, b may alias: the result is built apart and copied. */
NM_INLINE void nm_mat44_mul_x87(float *out, const float *a, const float *b)
{
    float t[16];
    int r, c;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++) {
            const float *ar = a + r * 4;
            nmath_t p0 = (nmath_t)ar[0] * b[c], p1 = (nmath_t)ar[1] * b[4 + c];
            nmath_t p2 = (nmath_t)ar[2] * b[8 + c], p3 = (nmath_t)ar[3] * b[12 + c];
            t[r * 4 + c] = (float)((p0 + p2) + (p1 + p3));
        }
    memcpy(out, t, sizeof t);
}

/* D3DXVec3TransformCoord's product (sub_0022C757): S[j] = ((x m[j] + y m[4+j])
 * + z m[8+j]) + m[12+j], each partial in nmath_t; out[0..2] and w rounded to
 * float. */
NM_INLINE float nm_vec3_transform_x87(float *out, const float *v, const float *m)
{
    nmath_t s[4];
    int j;
    for (j = 0; j < 4; j++) {
        nmath_t t = (nmath_t)v[0] * m[j] + (nmath_t)v[1] * m[4 + j];
        t = t + (nmath_t)v[2] * m[8 + j];
        s[j] = t + (nmath_t)m[12 + j];
    }
    out[0] = (float)s[0];
    out[1] = (float)s[1];
    out[2] = (float)s[2];
    return (float)s[3];
}

/* sub_0022C208: v[0..2] *= 1/w, the reciprocal kept in nmath_t. */
NM_INLINE void nm_vec3_scale_inv_x87(float *v, float w)
{
    nmath_t inv = (nmath_t)1.0 / (nmath_t)w;
    v[0] = (float)(inv * v[0]);
    v[1] = (float)(inv * v[1]);
    v[2] = (float)(inv * v[2]);
}

/* sub_0022AA60: lo <= a - b <= hi (the difference in nmath_t; NaN fails). */
NM_INLINE int nm_near_x87(float a, float b, float lo, float hi)
{
    nmath_t d = (nmath_t)a - (nmath_t)b;
    return (nmath_t)lo <= d && d <= (nmath_t)hi;
}

/* D3DXMatrixTranspose (sub_0022B322); out may alias m. Bit copies. */
NM_INLINE void nm_mat44_transpose(uint32_t *out, const uint32_t *m)
{
    uint32_t t[16];
    int r, c;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++)
            t[c * 4 + r] = m[r * 4 + c];
    memcpy(out, t, sizeof t);
}

/* sub_001B6AB0: unit quaternion (x, y, z, w) to a 4x4 rotation matrix, in the
 * engine's own order. Most products are rounded to float before they are
 * combined (the original stores them to locals); y2*w and z2*w stay in
 * nmath_t. Returns 2z as float, which the original leaves in its argument
 * slot. `one` is the engine's constant 1.0f. */
NM_INLINE float nm_quat_to_mat44_x87(float *m, const float *q, float one)
{
    nmath_t x2 = (nmath_t)q[0] + q[0], y2 = (nmath_t)q[1] + q[1];
    float z2f = (float)((nmath_t)q[2] + q[2]);
    float xx = (float)(x2 * q[0]), xy = (float)(y2 * q[0]), xz = (float)((nmath_t)z2f * q[0]);
    float yy = (float)(y2 * q[1]), yz = (float)((nmath_t)z2f * q[1]), zz = (float)((nmath_t)z2f * q[2]);
    float xw = (float)(x2 * q[3]);
    nmath_t yw = y2 * q[3], zw = (nmath_t)z2f * q[3];
    m[3] = m[7] = m[11] = 0.0f;
    m[12] = m[13] = m[14] = 0.0f;
    m[15] = 1.0f;
    m[0]  = (float)((nmath_t)one - ((nmath_t)zz + yy));
    m[4]  = (float)((nmath_t)xy - zw);
    m[8]  = (float)(yw + xz);
    m[1]  = (float)(zw + xy);
    m[5]  = (float)((nmath_t)one - ((nmath_t)zz + xx));
    m[9]  = (float)((nmath_t)yz - xw);
    m[2]  = (float)((nmath_t)xz - yw);
    m[6]  = (float)((nmath_t)xw + yz);
    m[10] = (float)((nmath_t)one - ((nmath_t)yy + xx));
    return z2f;
}

/* sub_001C36A0: engine 3x3 inverse by cofactors, x87. Writes nothing (and
 * returns 0) when |det| < eps; a NaN determinant still writes. */
NM_INLINE int nm_mat33_inverse_x87(float *out, const float *m, float eps, float one)
{
    nmath_t d = (((nmath_t)m[4] * m[8] - (nmath_t)m[7] * m[5]) * m[0]
               - ((nmath_t)m[3] * m[8] - (nmath_t)m[6] * m[5]) * m[1])
               + ((nmath_t)m[7] * m[3] - (nmath_t)m[6] * m[4]) * m[2];
    nmath_t a = d < 0 ? -d : d, inv;
    float o[9];
    if (a < (nmath_t)eps)
        return 0;
    inv = (nmath_t)one / d;
    o[0] = (float)(((nmath_t)m[4] * m[8] - (nmath_t)m[7] * m[5]) * inv);
    o[1] = (float)-(((nmath_t)m[1] * m[8] - (nmath_t)m[7] * m[2]) * inv);
    o[2] = (float)(((nmath_t)m[1] * m[5] - (nmath_t)m[2] * m[4]) * inv);
    o[3] = (float)-(((nmath_t)m[3] * m[8] - (nmath_t)m[6] * m[5]) * inv);
    o[4] = (float)(((nmath_t)m[0] * m[8] - (nmath_t)m[6] * m[2]) * inv);
    o[5] = (float)-(((nmath_t)m[0] * m[5] - (nmath_t)m[3] * m[2]) * inv);
    o[6] = (float)(((nmath_t)m[7] * m[3] - (nmath_t)m[6] * m[4]) * inv);
    o[7] = (float)-(((nmath_t)m[7] * m[0] - (nmath_t)m[6] * m[1]) * inv);
    o[8] = (float)(((nmath_t)m[4] * m[0] - (nmath_t)m[3] * m[1]) * inv);
    memcpy(out, o, sizeof o);
    return 1;
}

/* sub_001C35C0: engine 3x3 product out = A * B, x87, rows of A:
 * out[r][j] = (B[2][j]A[r][2] + B[1][j]A[r][1]) + B[0][j]A[r][0]. May alias. */
NM_INLINE void nm_mat33_mul_x87(float *out, const float *a, const float *b)
{
    float o[9];
    int r, j;
    for (r = 0; r < 3; r++)
        for (j = 0; j < 3; j++)
            o[r * 3 + j] = (float)(((nmath_t)b[6 + j] * a[r * 3 + 2] + (nmath_t)b[3 + j] * a[r * 3 + 1])
                                   + (nmath_t)b[j] * a[r * 3]);
    memcpy(out, o, sizeof o);
}

/* sub_001C3640: a 3x3 into the rotation part of an otherwise zero 4x4,
 * [15] = 1 (row 3's translation stays 0). */
NM_INLINE void nm_mat33_to_44(float *out, const float *m)
{
    memset(out, 0, 64);
    memcpy(out, m, 12);
    memcpy(out + 4, m + 3, 12);
    memcpy(out + 8, m + 6, 12);
    out[15] = 1.0f;
}

/* _ftol2 (sub_001CCE94): the CRT's float-to-int64 conversion, truncating
 * toward zero; out of range or NaN gives the integer indefinite. (The CRT
 * rounds with fistp under the current RC and corrects toward zero; for any
 * finite in-range value that is the truncation.) */
NM_INLINE int64_t nm_ftol(double x)
{
    if (!(x > -0x1p63 - 1.0 && x < 0x1p63))   /* also NaN */
        return INT64_MIN;
    return (int64_t)x;
}

#endif
