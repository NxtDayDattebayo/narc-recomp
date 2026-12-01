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
