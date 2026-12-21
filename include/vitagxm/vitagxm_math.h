/* SPDX-License-Identifier: MIT */
#ifndef VITAGXM_MATH_H
#define VITAGXM_MATH_H

#include <math.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Column-major 4x4 matrix helpers with SceGxm clip-space Z in [0, 1]. */
typedef struct {
    float m[16];
} VgxmMat4;

static inline VgxmMat4 vgxm_mat4_identity(void) {
    VgxmMat4 r;
    memset(r.m, 0, sizeof(r.m));
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}

static inline VgxmMat4 vgxm_mat4_mul(VgxmMat4 a, VgxmMat4 b) {
    VgxmMat4 r;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            r.m[col * 4 + row] =
                a.m[0 * 4 + row] * b.m[col * 4 + 0] +
                a.m[1 * 4 + row] * b.m[col * 4 + 1] +
                a.m[2 * 4 + row] * b.m[col * 4 + 2] +
                a.m[3 * 4 + row] * b.m[col * 4 + 3];
        }
    }
    return r;
}

static inline VgxmMat4 vgxm_mat4_translate(float x, float y, float z) {
    VgxmMat4 r = vgxm_mat4_identity();
    r.m[12] = x;
    r.m[13] = y;
    r.m[14] = z;
    return r;
}

static inline VgxmMat4 vgxm_mat4_scale(float x, float y, float z) {
    VgxmMat4 r = vgxm_mat4_identity();
    r.m[0] = x;
    r.m[5] = y;
    r.m[10] = z;
    return r;
}

static inline VgxmMat4 vgxm_mat4_rotate_x(float rad) {
    VgxmMat4 r = vgxm_mat4_identity();
    float c = cosf(rad), s = sinf(rad);
    r.m[5] = c;  r.m[9]  = -s;
    r.m[6] = s;  r.m[10] =  c;
    return r;
}

static inline VgxmMat4 vgxm_mat4_rotate_y(float rad) {
    VgxmMat4 r = vgxm_mat4_identity();
    float c = cosf(rad), s = sinf(rad);
    r.m[0] =  c; r.m[8]  = s;
    r.m[2] = -s; r.m[10] = c;
    return r;
}

static inline VgxmMat4 vgxm_mat4_rotate_z(float rad) {
    VgxmMat4 r = vgxm_mat4_identity();
    float c = cosf(rad), s = sinf(rad);
    r.m[0] = c; r.m[4] = -s;
    r.m[1] = s; r.m[5] =  c;
    return r;
}

/* Right-handed perspective mapping Z in [-near, -far] -> [0, 1] for SceGxm. */
static inline VgxmMat4 vgxm_mat4_perspective(float fov_y_rad, float aspect, float znear, float zfar) {
    VgxmMat4 r;
    memset(r.m, 0, sizeof(r.m));
    float f = 1.0f / tanf(fov_y_rad * 0.5f);
    r.m[0]  = f / aspect;
    r.m[5]  = f;
    r.m[10] = zfar / (znear - zfar);
    r.m[11] = -1.0f;
    r.m[14] = (znear * zfar) / (znear - zfar);
    return r;
}

/* Orthographic projection mapping Z in [znear, zfar] -> [0, 1] for SceGxm. */
static inline VgxmMat4 vgxm_mat4_ortho(float left, float right, float bottom, float top,
                                       float znear, float zfar) {
    VgxmMat4 r;
    memset(r.m, 0, sizeof(r.m));
    r.m[0]  = 2.0f / (right - left);
    r.m[5]  = 2.0f / (top - bottom);
    r.m[10] = 1.0f / (znear - zfar);
    r.m[12] = -(right + left) / (right - left);
    r.m[13] = -(top + bottom) / (top - bottom);
    r.m[14] = znear / (znear - zfar);
    r.m[15] = 1.0f;
    return r;
}

static inline VgxmMat4 vgxm_mat4_lookat(float ex, float ey, float ez,
                                        float cx, float cy, float cz,
                                        float ux, float uy, float uz) {
    float fx = cx - ex, fy = cy - ey, fz = cz - ez;
    float fl = sqrtf(fx * fx + fy * fy + fz * fz);
    if (fl > 0.0f) { fx /= fl; fy /= fl; fz /= fl; }

    float sx = fy * uz - fz * uy;
    float sy = fz * ux - fx * uz;
    float sz = fx * uy - fy * ux;
    float sl = sqrtf(sx * sx + sy * sy + sz * sz);
    if (sl > 0.0f) { sx /= sl; sy /= sl; sz /= sl; }

    float rx = sy * fz - sz * fy;
    float ry = sz * fx - sx * fz;
    float rz = sx * fy - sy * fx;

    VgxmMat4 r = vgxm_mat4_identity();
    r.m[0] = sx;  r.m[4] = sy;  r.m[8]  = sz;  r.m[12] = -(sx * ex + sy * ey + sz * ez);
    r.m[1] = rx;  r.m[5] = ry;  r.m[9]  = rz;  r.m[13] = -(rx * ex + ry * ey + rz * ez);
    r.m[2] = -fx; r.m[6] = -fy; r.m[10] = -fz; r.m[14] =  (fx * ex + fy * ey + fz * ez);
    return r;
}

#ifdef __cplusplus
}
#endif

#endif /* VITAGXM_MATH_H */
