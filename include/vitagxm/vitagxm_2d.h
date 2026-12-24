/* SPDX-License-Identifier: MIT */
#ifndef VITAGXM_2D_H
#define VITAGXM_2D_H

#include "vitagxm.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Pack R, G, B, A bytes (0..255) into VitaGXM's ABGR8 color format used by 2D helpers. */
static inline uint32_t vgxm_rgba8(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
}

/**
 * Initialize the built-in 2D sprite, shape, and 8x8 bitmap debug font batcher.
 * Uses embedded pure-MIT precompiled shaders (zero external dependencies).
 * Must be called after vgxm_init().
 */
VgxmResult vgxm_2d_init(void);

/** Release 2D batcher resources (safe to call before vgxm_shutdown()). */
void vgxm_2d_shutdown(void);

/** Begin a 2D overlay batch inside an active render pass (coordinates in top-left pixels). */
void vgxm_2d_begin(void);

/** Queue a solid RGBA rectangle in screen pixels. */
void vgxm_2d_rect(float x, float y, float w, float h, uint32_t abgr);

/** Queue a rectangle outline in screen pixels. */
void vgxm_2d_rect_outline(float x, float y, float w, float h, float thickness, uint32_t abgr);

/** Queue a solid screen-space line segment of width `thickness` pixels. */
void vgxm_2d_line(float x0, float y0, float x1, float y1, float thickness, uint32_t abgr);

/** Queue a solid screen-space triangle. */
void vgxm_2d_triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t abgr);

/** Queue a filled circle approximated with `segments` wedges (0 = auto 24). */
void vgxm_2d_circle(float cx, float cy, float radius, uint32_t segments, uint32_t abgr);

/** Queue a circle outline approximated with `segments` line segments (0 = auto 24). */
void vgxm_2d_circle_outline(float cx, float cy, float radius, float thickness, uint32_t segments, uint32_t abgr);

/** Queue a textured quad (pass NULL for solid white). */
void vgxm_2d_sprite(const VgxmTexture *tex,
                    float x, float y, float w, float h,
                    float u0, float v0, float u1, float v1,
                    uint32_t abgr);

/**
 * Queue a rotated/scaled textured quad around pivot `(origin_x, origin_y)` in pixels
 * relative to `(0, 0)` of the `(w, h)` sprite box. `(x, y)` is the pivot position on screen.
 */
void vgxm_2d_sprite_ex(const VgxmTexture *tex,
                       float x, float y, float w, float h,
                       float u0, float v0, float u1, float v1,
                       float origin_x, float origin_y, float angle_rad,
                       uint32_t abgr);

/**
 * Queue a 9-slice scalable UI panel using pixel borders (left, top, right, bottom)
 * measured in source texture pixels.
 */
void vgxm_2d_nineslice(const VgxmTexture *tex,
                       float x, float y, float w, float h,
                       float border_l, float border_t, float border_r, float border_b,
                       uint32_t abgr);

/** Draw crisp ASCII text using the built-in 8x8 monochrome bitmap font. */
void vgxm_2d_text(float x, float y, float scale, uint32_t abgr, const char *text);

/** Measure the bounding box (in pixels) of a string rendered with vgxm_2d_text(). */
void vgxm_2d_measure_text(float scale, const char *text, float *out_w, float *out_h);

/** Formatted printf-style helper for vgxm_2d_text(). */
void vgxm_2d_printf(float x, float y, float scale, uint32_t abgr, const char *fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 5, 6)))
#endif
;

/** Flush queued 2D primitives immediately via VitaGXM's transient ring. */
void vgxm_2d_flush(void);

/** Flush and finish the 2D overlay batch. */
void vgxm_2d_end(void);

/**
 * Access VitaGXM's embedded pure-MIT 2D batch shader bytecode (.gxp).
 * Useful for custom 2D/UI renderers (ImGui, Nuklear, SDL2 2D) without external shaders.
 */
void vgxm_builtin_2d_shaders(const void **out_vs_gxp, size_t *out_vs_size,
                             const void **out_fs_gxp, size_t *out_fs_size);

#ifdef __cplusplus
}
#endif

#endif /* VITAGXM_2D_H */
