/* narc_native.c -- NARC's native replacements (tools.recomp --native).
 *
 * Each native_sub_XXXXXXXX stands in for the translated function of that
 * address: it reads its arguments where the guest code does (the guest stack,
 * the x87 stack), does the work with the kernels in narc_native_math.h, and
 * leaves what a caller can see as the original does -- the return registers,
 * esp (the callee pops its return address and, for stdcall, its arguments),
 * the x87 TOP and anything it writes to guest memory. Scratch registers
 * (ecx/edx where they are not results), SSE registers and dead stack below
 * esp are not reproduced; the differential harness (RECOMP_NATIVE_DIFF=1)
 * compares exactly the rest.
 *
 * Toggles: RECOMP_NATIVE=none, RECOMP_NATIVE_OFF=sub_A,sub_B (recomp_native.c). */
#include "recomp_types.h"   /* the generated register model (src/recomp/gen) */
#include "narc_native_math.h"

#define GP(va)  ((uint8_t *)XBOX_PTR(va))
#define GF(va)  ((float *)GP(va))
#define GU(va)  ((uint32_t *)GP(va))
#define G32(va) (*(uint32_t *)GP(va))
/* argument i of a function entered with the return address at [esp] */
#define ARG(i)  G32(g_esp + 4u + 4u * (i))

/* Constants the engine reads from .rdata, fetched on first use. */
static float rdata_f32(uint32_t va) { return *GF(va); }

/* ---- sub_001C3A10: engine 3x4 * 4x4 (SSE), cdecl (out, A, B) ------------ */
void native_sub_001C3A10(void)
{
    uint32_t out = ARG(0), a = ARG(1), b = ARG(2);
    nm_mat34x44_sse(GF(out), GF(a), GF(b));
    g_eax = out;
    g_ecx = b;
    g_edx = a;
    g_esp += 4;
}

/* ---- sub_001CCE94: _ftol2, st(0) -> edx:eax, pops ----------------------- */
void native_sub_001CCE94(void)
{
    int64_t r = nm_ftol(g_fp_stack[g_fp_top & 7]);
    g_fp_top = (g_fp_top + 1) & 7;
    g_eax = (uint32_t)r;
    g_edx = (uint32_t)((uint64_t)r >> 32);
    g_esp += 4;
}

/* ---- sub_0022AA60: |a - b| within the D3DX epsilon, cdecl (a, b) -> eax -- */
#define D3DX_EPS_LO 0x002C63A4u
#define D3DX_EPS_HI 0x002BE364u
void native_sub_0022AA60(void)
{
    float a, b;
    memcpy(&a, GP(g_esp + 4), 4);
    memcpy(&b, GP(g_esp + 8), 4);
    g_eax = (uint32_t)nm_near_x87(a, b, rdata_f32(D3DX_EPS_LO), rdata_f32(D3DX_EPS_HI));
    g_esp += 4;
}

/* ---- sub_0022C757: D3DXVec3TransformCoord, stdcall (out, v, M) -> out ---- */
void native_sub_0022C757(void)
{
    uint32_t out = ARG(0), v = ARG(1), m = ARG(2);
    float w = nm_vec3_transform_x87(GF(out), GF(v), GF(m));
    if (!nm_near_x87(w, 1.0f, rdata_f32(D3DX_EPS_LO), rdata_f32(D3DX_EPS_HI)))
        nm_vec3_scale_inv_x87(GF(out), w);
    g_eax = out;
    g_ecx = out;
    g_edx = m;
    g_esp += 16;
}

/* ---- sub_0022C97E: D3DXMatrixMultiply, stdcall (out, A, B) -> out -------- */
void native_sub_0022C97E(void)
{
    uint32_t out = ARG(0), a = ARG(1), b = ARG(2);
    nm_mat44_mul_x87(GF(out), GF(a), GF(b));
    g_eax = out;
    g_esp += 16;
}

/* ---- sub_0022B322: D3DXMatrixTranspose, stdcall (out, M) -> out ---------- */
void native_sub_0022B322(void)
{
    uint32_t out = ARG(0), m = ARG(1);
    nm_mat44_transpose(GU(out), GU(m));
    g_eax = out;
    g_esp += 12;
}

/* ---- sub_001B6AB0: engine quaternion -> matrix, cdecl (out, q) ----------- */
#define ENGINE_ONE 0x002B04B4u
void native_sub_001B6AB0(void)
{
    uint32_t out = ARG(0), q = ARG(1);
    float z2 = nm_quat_to_mat44_x87(GF(out), GF(q), rdata_f32(ENGINE_ONE));
    memcpy(GP(g_esp + 8), &z2, 4);          /* the original reuses the q slot */
    g_eax = out;
    g_ecx = 0;
    g_esp += 4;
}

/* ---- sub_001B66B0: engine pose blend, cdecl (out, src) -------------------
 * src: +0 keys A, +4 keys B, +8 translation A, +0x14 translation B, +0x20 t,
 * +0x24 bone count. A bone is 7 int16: a quaternion (scaled by K) and three
 * more. The quaternion is lerped toward B, or toward -B (and the result
 * negated) when their dot product is negative; the other three are lerped
 * unless the top two bits of the first differ, when A's are copied. Every
 * component goes through _ftol2. t is clamped to [0, 1] in src, and a t
 * below the engine's epsilon (or no B) copies pose A. The original reuses
 * its second argument slot as the loop counter, so that is reproduced. */
#define ENGINE_ZERO 0x002B02A8u
#define ENGINE_EPS  0x002BA684u
#define KEY_SCALE   0x00300A98u
NM_INLINE int16_t blend_add(int a, int b, float t) { return (int16_t)nm_ftol((double)(a + b) * t - a); }
NM_INLINE int16_t blend_sub(int a, int b, float t) { return (int16_t)nm_ftol((double)(b - a) * t + a); }

void native_sub_001B66B0(void)
{
    uint32_t e = g_esp, out = G32(e + 4), src = G32(e + 8);
    float zero = rdata_f32(ENGINE_ZERO), one = rdata_f32(ENGINE_ONE);
    float *tp = GF(src + 0x20);
    uint16_t count;
    if (*tp < zero) {
        G32(src + 0x20) = 0;
        G32(src + 4) = 0;
    } else if (*tp > one) {
        G32(src + 0x20) = 0x3F800000u;
    }
    count = *(uint16_t *)GP(src + 0x24);
    if (G32(src + 4) == 0 || *tp < rdata_f32(ENGINE_EPS)) {
        /* pose A as it is */
        uint32_t okeys = G32(out), akeys = G32(src);
        G32(out + 4) = 0;
        G32(out + 0x20) = 0;
        *(uint16_t *)GP(out + 0x24) = count;
        if (akeys != okeys)
            memmove(GP(okeys), GP(akeys), (size_t)count * 14u);
        g_eax = out;
        if (src != out) {
            G32(out + 8) = G32(src + 8);
            G32(out + 12) = G32(src + 12);
            G32(out + 16) = G32(src + 16);
            g_eax = out + 8;                /* the original returns its copy cursor */
        }
        g_esp += 4;
        return;
    }
    G32(e + 8) = 0;                              /* the counter lives here */
    if (count) {
        double k = rdata_f32(KEY_SCALE);
        uint32_t i = 0;
        do {
            const int16_t *a = (const int16_t *)GP(G32(src) + (i & 0xFFFFu) * 14u);
            const int16_t *b = (const int16_t *)GP(G32(src + 4) + (i & 0xFFFFu) * 14u);
            int16_t *o = (int16_t *)GP(G32(out) + (i & 0xFFFFu) * 14u);
            float t = *tp;
            double p1 = ((double)a[1] * k) * ((double)b[1] * k);
            double p0 = ((double)b[0] * k) * ((double)a[0] * k);
            double dot = p1 + p0;
            dot = dot + ((double)b[3] * k) * ((double)a[3] * k);
            dot = dot + ((double)b[2] * k) * ((double)a[2] * k);
            if (dot < (double)zero) {
                int j;
                for (j = 0; j < 4; j++) { int aj = a[j], bj = b[j]; o[j] = blend_add(aj, bj, t); }
            } else {
                int j;
                for (j = 0; j < 4; j++) { int aj = a[j], bj = b[j]; o[j] = blend_sub(aj, bj, t); }
            }
            if (((uint16_t)a[4] ^ (uint16_t)b[4]) & 0xC000u) {
                o[4] = a[4]; o[5] = a[5]; o[6] = a[6];
            } else {
                int j;
                for (j = 4; j < 7; j++) { int aj = a[j], bj = b[j]; o[j] = blend_sub(aj, bj, t); }
            }
            i++;
            G32(e + 8) = i;
        } while ((uint16_t)i < count);
    }
    {
        float t = *tp;
        int j;
        float tr[3];
        for (j = 0; j < 3; j++) {
            float ta = *GF(src + 8 + 4 * j), tb = *GF(src + 0x14 + 4 * j);
            tr[j] = (float)((((double)tb - ta) * t) + ta);
        }
        memcpy(GP(out + 8), tr, sizeof tr);
        G32(out + 4) = 0;
        G32(out + 0x20) = 0;
        *(uint16_t *)GP(out + 0x24) = count;
    }
    g_eax = out;
    g_ecx = 0;
    g_esp += 4;
}

/* ---- sub_0022B38F: D3DXMatrixInverse, stdcall (out, pDet, M) -> out|0 ---- */
#include "narc_native_inverse.h"
void native_sub_0022B38F(void)
{
    uint32_t out = ARG(0), pdet = ARG(1), m = ARG(2);
    float mm[16];
    memcpy(mm, GF(m), sizeof mm);
    g_eax = nm_mat44_inverse_x87(GF(out), mm, pdet ? GF(pdet) : NULL) ? out : 0;
    g_esp += 16;
}

/* ---- sub_001B72B0: engine skeleton pose -> bone matrices ------------------
 * cdecl (out, model, src, anim, first, end). src is a pose (keys, keys B,
 * translation...); with a second key set it is blended first (sub_001B66B0,
 * called through the guest into a key buffer on the guest frame, as the
 * original does). Per bone: the parent-depth stack is pushed or popped (the
 * globals below), the bone's offset and rotation (quantized keys) multiply
 * the current matrix M and its unrotated twin P, an optional scale goes
 * through the bone's 3x3 (sub_001C36A0/35C0/3640), the bone's pivot is
 * taken back out and M's first 12 floats are written to out[i].
 *
 * The matrices live in locals and are written back at the end. Two pieces
 * of the original's stack frame show in what it leaves: the engine's 3x4
 * multiply (sub_001C3A10) writes rows 0-2 of a temporary whose row 3 is
 * never written, so every product copied into M/P carries that row from the
 * frame; and the 3x3 scale temporary keeps its old contents when the
 * inverse is singular. Both are read from the frame at the same address. */
#define B72_DONE   0x020A3590u
#define B72_ID     0x020A3550u
#define B72_STK_M  0x020A3050u   /* M stack: entry d at +d*64 */
#define B72_STK_P  0x020A2B50u   /* P stack */
#define B72_M      0x020A2AD0u
#define B72_P      0x020A2B10u
#define B72_DEPTH  0x020A2AC8u   /* uint16 */
#define B72_K_OFS  0x002C2228u
#define B72_K_SCL  0x002BFB80u
#define B72_DETEPS 0x002B5908u
extern void sub_001B66B0(void);

static const float s_ident[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };

/* dst = a * b (rows 0-2), row 3 from the frame's stale row */
NM_INLINE void b72_mul(float *dst, const float *a, const float *b, const float *row3)
{
    float t[16];
    nm_mat34x44_sse(t, a, b);
    memcpy(t + 12, row3, 16);
    memcpy(dst, t, 64);
}

void native_sub_001B72B0(void)
{
    uint32_t e = g_esp, out = ARG(0), model = ARG(1), src = ARG(2);
    uint32_t anim = ARG(3) & 0xFFFFu, first32 = ARG(4), end = ARG(5) & 0xFFFFu;
    uint32_t first = first32 & 0xFFFFu;
    uint32_t sb = g_ebx, ss = g_esi, sd = g_edi, sp = g_ebp;
    uint32_t F = ((e - 4u) & ~15u) - 0x834u - 12u;   /* the original's esp after its pushes */
    uint32_t keys, trans, bones, base, eax_ret;
    float one = rdata_f32(ENGINE_ONE), M[16], P[16], row3[4], L[9];
    uint16_t depth;

    G32(B72_DONE) |= 0x1Fu;
    if (out == 0) {
        out = model + 0x3C;
        G32(e + 4) = out;
    }
    if (G32(src + 4) != 0) {
        /* blend into the key buffer on the frame: the pose struct at F+0xF8 */
        G32(F + 0xF8) = F + 0x1E8;
        G32(F - 4) = src;
        G32(F - 8) = F + 0xF8;
        G32(F - 12) = 0x001B7336u;
        g_esp = F - 12;
        sub_001B66B0();
        keys = G32(F + 0xF8);
        trans = F + 0x100;
    } else {
        keys = G32(src);
        trans = src + 8;
    }
    memcpy(GP(B72_ID), s_ident, 64);
    memcpy(M, GF(B72_M), 64);
    memcpy(P, GF(B72_P), 64);
    memcpy(row3, GF(F + 0xB0 + 0x30), 16);
    memcpy(L, GF(F + 0x30), 36);

    bones = G32(model + 0x30);
    base = (uint32_t)*(uint16_t *)GP(model + 0x2C) * anim;
    eax_ret = base * 0x38u + bones + 4u;
    if (first == 0 && *GP(model + 0xB1C) != 2) {
        const float *tr = GF(trans), *b0 = GF(eax_ret);
        float s0[16];
        memcpy(s0, s_ident, 64);
        s0[3] = (float)((nmath_t)tr[0] - b0[0]);
        s0[7] = (float)((nmath_t)tr[1] - b0[1]);
        s0[11] = (float)((nmath_t)tr[2] - b0[2]);
        memcpy(GP(B72_STK_M), s0, 64);
        memcpy(GP(B72_STK_P), s0, 64);
        memcpy(M, s0, 64);
        memcpy(P, s0, 64);
        depth = 0;
    } else {
        depth = *(uint16_t *)GP(B72_DEPTH);
    }

    if (first < end) {
        uint32_t n = (end - first) & 0xFFFFu, oidx = first32;
        uint32_t kp = keys + first * 14u + 10u;
        uint32_t rb = (base + first) * 0x38u;
        double kofs = rdata_f32(B72_K_OFS), kscl = rdata_f32(B72_K_SCL), kq = rdata_f32(KEY_SCALE);
        float eps = rdata_f32(B72_DETEPS);
        float off[3] = { 0, 0, 0 }, sc[3] = { 0, 0, 0 };
        do {
            const int16_t *k = (const int16_t *)GP(kp - 10u);
            uint32_t b = bones + rb;
            uint16_t k4 = (uint16_t)k[4], par;
            int flag, scaled = 0;
            float T[16], R[16], S[16], q[4];
            if (k4 & 0x8000u) {
                uint32_t c = k4;
                if (!(k4 & 0x4000u)) c &= 0x7FFFu;
                off[0] = (float)((double)(int16_t)c * kofs);
                off[1] = (float)((double)k[5] * kofs);
                off[2] = (float)((double)k[6] * kofs);
                flag = 1;
            } else {
                sc[0] = (float)((double)(int16_t)k4 * kscl);
                sc[1] = (float)((double)k[5] * kscl);
                sc[2] = (float)((double)k[6] * kscl);
                flag = 0;
            }
            par = *(uint16_t *)GP(b);
            if (par > depth) {
                memcpy(GP(B72_STK_M + 64u * (depth + 1u)), M, 64);
                depth++;
                memcpy(GP(B72_STK_P + 64u * depth), P, 64);
            } else {
                depth = par;
                memcpy(M, GF(B72_STK_M + 64u * par), 64);
                memcpy(P, GF(B72_STK_P + 64u * par), 64);
            }
            memcpy(T, s_ident, 64);
            memcpy(&T[3], GP(b + 4), 4);
            memcpy(&T[7], GP(b + 8), 4);
            memcpy(&T[11], GP(b + 12), 4);
            if (flag) {
                T[3] = (float)((nmath_t)T[3] + off[0]);
                T[7] = (float)((nmath_t)T[7] + off[1]);
                T[11] = (float)((nmath_t)T[11] + off[2]);
            }
            b72_mul(M, M, T, row3);
            b72_mul(P, P, T, row3);
            M[3] = P[3]; M[7] = P[7]; M[11] = P[11];
            q[0] = (float)((double)k[0] * kq);
            q[1] = (float)((double)k[1] * kq);
            q[2] = (float)((double)k[2] * kq);
            q[3] = (float)((double)k[3] * kq);
            nm_quat_to_mat44_x87(R, q, one);
            memcpy(S, M, 64);
            b72_mul(M, M, R, row3);
            if (!flag && (sc[0] != one || sc[1] != one || sc[2] != one)) {
                const float *bm = GF(b + 0x10);
                float X[16];
                nm_mat33_inverse_x87(L, bm, eps, one);
                L[0] = (float)((nmath_t)L[0] * sc[0]);
                L[3] = (float)((nmath_t)L[3] * sc[0]);
                L[6] = (float)((nmath_t)L[6] * sc[0]);
                L[1] = (float)((nmath_t)L[1] * sc[2]);
                L[4] = (float)((nmath_t)L[4] * sc[2]);
                L[7] = (float)((nmath_t)L[7] * sc[2]);
                L[2] = (float)((nmath_t)L[2] * sc[1]);
                L[5] = (float)((nmath_t)L[5] * sc[1]);
                L[8] = (float)((nmath_t)L[8] * sc[1]);
                nm_mat33_mul_x87(L, L, bm);
                nm_mat33_to_44(X, L);
                b72_mul(M, M, X, row3);
                scaled = 1;
            }
            memcpy(T, s_ident, 64);
            T[3] = -*GF(b + 4);
            T[7] = -*GF(b + 8);
            T[11] = -*GF(b + 12);
            b72_mul(M, M, T, row3);
            memcpy(GP(out + (oidx & 0xFFFFu) * 0x30u), M, 48);
            memcpy(P, M, 64);
            if (scaled) {
                b72_mul(M, S, R, row3);
                b72_mul(M, M, T, row3);
            }
            {
                uint8_t c2 = *GP(b + 2), c3 = *GP(b + 3);
                unsigned cnt = anim & 31u;
                uint8_t sh = cnt >= 8 ? 0 : (uint8_t)(c3 >> cnt);
                if (c2 != 0x63 || (sh & 1))
                    oidx++;
            }
            kp += 14u;
            rb += 0x38u;
        } while (--n);
        eax_ret = 0;
    }
    memcpy(GP(B72_M), M, 64);
    memcpy(GP(B72_P), P, 64);
    *(uint16_t *)GP(B72_DEPTH) = depth;
    g_ebx = sb; g_esi = ss; g_edi = sd; g_ebp = sp;
    g_eax = eax_ret;
    g_esp = e + 4;
}

/* ---- sub_001BFC40: particle emitters -> depth-sorted billboard quads ------
 * void (). Pass 1: for each live emitter (dead ones are removed by the
 * lifted sub_001BFBC0, which moves the last emitter into the slot), a sort
 * record {emitter, distance^2 to the camera of the mean live-particle
 * position, key 0x80}; NaN distances become 0. The records are sorted by
 * sub_001BFC00/sub_001C5EC0 (a quicksort, reproduced step for step: the
 * order of equal records decides draw order). Pass 2: per record a texture
 * batch entry, then four 8-float vertices per live particle until the
 * vertex budget is spent. Returns the new vertex total in eax. */
#define BFC_CAM      0x020A6370u
#define BFC_ENABLE   0x00301124u
#define BFC_VCOUNT   0x020A5DF8u
#define BFC_VB       0x020A5E3Cu
#define BFC_RECS     0x020A5E00u
#define BFC_BATCHN   0x020A5E04u
#define BFC_EMIT     0x020A5E08u
#define BFC_NEMIT    0x020A5E0Cu
#define BFC_PTS      0x020A5E10u
#define BFC_FLAGS    0x020A5E14u
#define BFC_BATCH    0x020A6564u
#define BFC_RECBUF   0x020A6678u
#define BFC_MAXEMIT  0x00309674u
#define BFC_VMUL_A   0x00309678u
#define BFC_BMUL     0x0030968Cu
#define BFC_VMUL_B   0x00309690u
#define BFC_TWO32    0x002B05A4u
#define BFC_SIZE_K   0x002C72E4u
extern void sub_001BFBC0(void);

static void bfc_swap(uint32_t a, uint32_t b)
{
    uint32_t t[3];
    memcpy(t, GP(a), 12);
    memmove(GP(a), GP(b), 12);
    memcpy(GP(b), t, 12);
}

/* sub_001C5EC0: partition recs[lo..hi] around recs[lo] (read in place) */
static int32_t bfc_partition(int32_t lo, int32_t hi, uint32_t arr)
{
    uint32_t pv = arr + (uint32_t)lo * 12u;
    int32_t i = lo, j = hi;
    if (lo < hi) {
        for (;;) {
            if (i <= hi) {
                uint8_t pk = *GP(pv + 8);
                for (;;) {
                    uint32_t r = arr + (uint32_t)i * 12u;
                    uint8_t k = *GP(r + 8);
                    if (k <= pk) {
                        if (k != pk) break;
                        if (!(*GF(r + 4) >= *GF(pv + 4))) break;   /* less or unordered */
                    }
                    if (++i > hi) break;
                }
            }
            if (j > lo) {
                uint8_t pk = *GP(pv + 8);
                for (;;) {
                    uint32_t r = arr + (uint32_t)j * 12u;
                    uint8_t k = *GP(r + 8);
                    if (k >= pk) {
                        if (k != pk) break;
                        if (!(*GF(r + 4) < *GF(pv + 4))) break;    /* not strictly less */
                    }
                    if (--j <= lo) break;
                }
            }
            if (i >= j) break;
            bfc_swap(arr + (uint32_t)i * 12u, arr + (uint32_t)j * 12u);
        }
    }
    bfc_swap(pv, arr + (uint32_t)j * 12u);
    return j;
}

/* sub_001BFC00: the recursion around the partition */
static void bfc_sort(int32_t lo, int32_t hi)
{
    while (lo < hi) {
        int32_t p = bfc_partition(lo, hi, G32(BFC_RECS));
        bfc_sort(lo, p - 1);
        lo = p + 1;
    }
}

void native_sub_001BFC40(void)
{
    uint32_t e = g_esp, sb = g_ebx, ss = g_esi, sd = g_edi, sp = g_ebp;
    uint32_t F = ((e - 4u) & ~7u) - 0x48u - 16u;
    float cx = *GF(BFC_CAM), cy = *GF(BFC_CAM + 4), cz = *GF(BFC_CAM + 8);
    uint32_t vb, lim, lima, nrec = 0, emitted = 0;

    if (G32(BFC_ENABLE) == 0 || G32(BFC_VCOUNT) != 0 || (vb = G32(BFC_VB)) == 0) {
        g_eax = G32(BFC_CAM);
        goto out;
    }
    lima = G32(BFC_VMUL_A) << 2;
    lim = (G32(BFC_VMUL_B) * G32(BFC_VMUL_A)) << 2;
    if (lim > lima) lim = lima;
    if (lim < 4) {
        g_eax = lima;
        goto out;
    }
    lim -= 4;
    G32(BFC_RECS) = G32(BFC_RECBUF) + G32(BFC_BATCHN) * 12u;
    if (G32(BFC_NEMIT) != 0) {
        uint32_t i = 0, eo = 0, ro = 0;
        double one = rdata_f32(ENGINE_ONE);
        do {
            uint32_t em;
            if (i >= G32(BFC_MAXEMIT)) break;
            em = G32(BFC_EMIT) + eo;
            if (*GP(em + 5) == 0) {
                G32(F - 4) = i;
                G32(F - 8) = 0x001BFD25u;
                g_esp = F - 8;
                sub_001BFBC0();
                i--;
                eo -= 0x20u;
            } else {
                uint32_t ft = G32(BFC_FLAGS), n = *GP(em + 4), base = *(uint16_t *)GP(em + 2), j, cnt = 0;
                double A = 0.0, B = 0.0, C = 0.0, dx, dy, sum;
                float dz;
                G32(G32(BFC_RECS) + ro) = em;
                for (j = 0; j < n; j++) {
                    uint32_t idx = (base + j) & 0xFFFFu;
                    uint16_t f = *(uint16_t *)GP(ft + idx * 4u);
                    if ((f & 1u) && !(f & 4u)) {
                        const float *p = GF(G32(BFC_PTS) + idx * 0x1Cu);
                        A += p[0]; B += p[1]; C += p[2];
                        cnt++;
                    }
                }
                if (cnt > 1) {
                    double fv = (double)(int32_t)cnt, inv;
                    if ((int32_t)cnt < 0) fv += rdata_f32(BFC_TWO32);
                    inv = one / fv;
                    A = A * inv; B = B * inv; C = C * inv;
                }
                dz = (float)(C - cz);
                dy = B - cy;
                dx = A - cx;
                sum = (dx * dx + dy * dy) + (double)dz * dz;
                {
                    uint32_t r = G32(BFC_RECS) + ro;
                    float d = (float)sum;
                    memcpy(GP(r + 4), &d, 4);
                    if (sum != sum) G32(G32(BFC_RECS) + ro + 4) = 0;
                    *GP(G32(BFC_RECS) + ro + 8) = 0x80;
                }
                nrec++;
                ro += 12u;
            }
            i++;
            eo += 0x20u;
        } while (i < G32(BFC_NEMIT));
        if (nrec > 1)
            bfc_sort(0, (int32_t)nrec - 1);
    }
    if (nrec != 0) {
        uint32_t rp = G32(BFC_RECS), k = 0, done = 0;
        double ksz = rdata_f32(BFC_SIZE_K);
        do {
            uint32_t em = G32(rp), tex, bn, bat, n, j;
            G32(rp) = 0xFFFFFFFFu;
            if (G32(BFC_BATCHN) >= G32(BFC_BMUL) * G32(BFC_VMUL_B)) break;
            tex = (G32(em + 0xC) << 4) + G32(G32(em + 8) + 0x20);
            bn = G32(BFC_BATCHN);
            G32(G32(BFC_BATCH) + bn * 8u) = tex;
            G32(G32(BFC_BATCH) + G32(BFC_BATCHN) * 8u + 4u) = 0;
            bn = G32(BFC_BATCHN) + 1u;
            done++;
            G32(BFC_BATCHN) = bn;
            if (done >= G32(BFC_BMUL)) {
                uint32_t t2 = (G32(em + 0xC) << 4) + G32(G32(em + 8) + 0x20);
                if (t2 != G32(G32(BFC_BATCH) + bn * 8u - 8u)) break;
            }
            n = *GP(em + 4);
            for (j = 0; j < n; j = j + 1, n = *GP(em + 4)) {
                uint32_t idx = (*(uint16_t *)GP(em + 2) + j) & 0xFFFFu;
                const uint8_t *p;
                uint32_t pos[3], col, vf32;
                double U, S, U6;
                float vf, f;
                uint8_t *v;
                if (emitted >= lim) break;
                if (!(*GP(G32(BFC_FLAGS) + idx * 4u) & 1u)) continue;
                bat = G32(BFC_BATCH);
                bn = G32(BFC_BATCHN);
                G32(bat + bn * 8u - 4u) += 1u;
                p = GP(G32(BFC_PTS) + idx * 0x1Cu);
                memcpy(pos, p, 12);
                memcpy(&col, p + 0x18, 4);
                U = (double)*(const float *)(p + 0x10) / *GF(em + 0x10);
                vf = (float)((double)*(const float *)(p + 0x14) / *GF(em + 0x14));
                memcpy(&vf32, &vf, 4);
                S = (double)*(const float *)(p + 0xC) * ksz;
                U6 = U + *GF(em + 0x18);
                v = GP(vb);
                /* v0: u, v + h, -S, S */
                memcpy(v, pos, 12); memcpy(v + 12, &col, 4);
                f = (float)U; memcpy(v + 16, &f, 4);
                f = (float)((double)vf + *GF(em + 0x1C)); memcpy(v + 20, &f, 4);
                f = (float)-S; memcpy(v + 24, &f, 4);
                f = (float)S; memcpy(v + 28, &f, 4);
                /* v1: u, v, -S, -S */
                v += 32;
                memcpy(v, pos, 12); memcpy(v + 12, &col, 4);
                f = (float)U; memcpy(v + 16, &f, 4);
                memcpy(v + 20, &vf32, 4);
                f = (float)-S; memcpy(v + 24, &f, 4); memcpy(v + 28, &f, 4);
                /* v2: u + w, v, S, -S */
                v += 32;
                memcpy(v, pos, 12); memcpy(v + 12, &col, 4);
                f = (float)U6; memcpy(v + 16, &f, 4);
                memcpy(v + 20, &vf32, 4);
                f = (float)S; memcpy(v + 24, &f, 4);
                f = (float)-S; memcpy(v + 28, &f, 4);
                /* v3: u + w, v + h, S, S */
                v += 32;
                memcpy(v, pos, 12); memcpy(v + 12, &col, 4);
                f = (float)(U + *GF(em + 0x18)); memcpy(v + 16, &f, 4);
                f = (float)((double)vf + *GF(em + 0x1C)); memcpy(v + 20, &f, 4);
                f = (float)S; memcpy(v + 24, &f, 4); memcpy(v + 28, &f, 4);
                vb += 0x80u;
                emitted += 4;
            }
            k++;
            rp += 12u;
        } while (k < nrec);
    }
    G32(BFC_VCOUNT) += emitted;
    g_eax = G32(BFC_VCOUNT);
out:
    g_ebx = sb; g_esi = ss; g_edi = sd; g_ebp = sp;
    g_esp = e + 4;
}

/* ---- sub_001C63E0: "is this the default setup?", cdecl (p) -> 0 or 1 ------
 * 0 when the 64 bytes at p equal the block at 0x020A5070 and the twelve
 * option bytes at 0x020A4EBB-0x020A4EC6 are all 1. */
void native_sub_001C63E0(void)
{
    uint32_t p = ARG(0), r = 1;
    if (memcmp(GP(0x020A5070u), GP(p), 64) == 0) {
        int i;
        r = 0;
        for (i = 0; i < 12; i++)
            if (*GP(0x020A4EBBu + (uint32_t)i) != 1) { r = 1; break; }
    }
    g_eax = r;
    g_esp += 4;
}

/* ---- the grid-square shell iterator (ENV_Grid.cpp) ------------------------
 * it[0] square, [1] current object, [2]/[3] x range, [4] x, [5]/[6] y range,
 * [7] y, [8] "walking the shell". Objects hang off grid cells
 * (*(grid+0) + ((x << grid[3]) + y) * 0x2C + 0x14) by +0x10; the walk stops
 * at the first object of type 5 (+0x18). */
#define GRID_PTR 0x01F42848u
NM_INLINE uint32_t grid_head(uint32_t x, uint32_t y)
{
    uint32_t g = G32(GRID_PTR);
    return G32(G32(g) + ((x << (G32(g + 0xC) & 31u)) + y) * 0x2Cu + 0x14u);
}
#define IT(i) G32(it + 4u * (i))

/* the cell scan both functions share: from (it[4], it[7] = it[5]) on, rows
 * of y for each x. Returns 1 when it stopped on a type-5 object. */
static int grid_scan(uint32_t it)
{
    do {
        uint32_t y0 = IT(5);
        IT(7) = y0;
        if (y0 != IT(6)) {
            uint32_t x = IT(4);
            do {
                uint32_t o = grid_head(x, IT(7));
                IT(1) = o;
                while (o != 0) {
                    if (G32(o + 0x18) == 5) return 1;
                    o = G32(o + 0x10);
                    IT(1) = o;
                }
                IT(7) = IT(7) + 1;
            } while (IT(7) != IT(6));
        }
        IT(4) = IT(4) + 1;
    } while (IT(4) != IT(3));
    return 0;
}

/* sub_000E51E0: CGridSquareShellIterator(square), thiscall, ret 4 -> this */
extern void sub_000E51E0_lifted(void);
void native_sub_000E51E0(void)
{
    uint32_t it = g_ecx, sq = ARG(0), g, t;
    int i;
    if (sq == 0) {                    /* the assert path: the original as it is */
        sub_000E51E0_lifted();
        return;
    }
    IT(0) = sq;
    for (i = 2; i <= 7; i++) IT(i) = 0xFFFFFFFFu;
    IT(8) = 0;
    IT(1) = 0;
    IT(3) = IT(2) = *GP(sq + 0x22);
    IT(6) = IT(5) = *GP(sq + 0x23);
    g = G32(GRID_PTR);
    t = IT(2) - 1u;
    IT(2) = (int32_t)t > 0 ? t : 0;
    IT(3) = ((int32_t)(IT(3) + 2u) < (int32_t)G32(g + 4)) ? IT(3) + 2u : G32(g + 4);
    t = IT(5) - 1u;
    IT(5) = (int32_t)t > 0 ? t : 0;
    IT(6) = ((int32_t)(IT(6) + 2u) < (int32_t)G32(g + 8)) ? IT(6) + 2u : G32(g + 8);
    if (*(uint16_t *)GP(sq + 0x1E) != 0) {
        IT(8) = 0;
        *(uint16_t *)GP(it + 4) = 0;
    } else {
        IT(8) = 1;
        IT(4) = IT(2);
        if (IT(4) != IT(3))
            grid_scan(it);
    }
    g_eax = it;
    g_esp += 8;
}

/* sub_000E5390: the iterator's step, thiscall, no arguments */
void native_sub_000E5390(void)
{
    uint32_t it = g_ecx;
    if (IT(8) == 0) {
        uint16_t n = (uint16_t)(*(uint16_t *)GP(it + 4) + 1u);
        *(uint16_t *)GP(it + 4) = n;
        if (n == *(uint16_t *)GP(IT(0) + 0x1E)) {
            IT(8) = 1;
            IT(4) = IT(2);
            if (IT(4) != IT(3))
                grid_scan(it);
        }
    } else if (IT(1) != 0) {
        IT(1) = G32(IT(1) + 0x10);
        if (IT(7) != IT(6)) {
            do {
                if (IT(4) != IT(3)) {
                    do {
                        uint32_t o = IT(1);
                        while (o != 0) {
                            if (G32(o + 0x18) == 5) goto done;
                            o = G32(o + 0x10);
                            IT(1) = o;
                        }
                        IT(4) = IT(4) + 1;
                        IT(1) = grid_head(IT(4), IT(7));
                    } while (IT(4) != IT(3));
                }
                IT(7) = IT(7) + 1;
                IT(4) = IT(2);
                IT(1) = grid_head(IT(2), IT(7));
            } while (IT(7) != IT(6));
        }
        IT(1) = 0;
    }
done:
    g_eax = it;
    g_esp += 4;
}
