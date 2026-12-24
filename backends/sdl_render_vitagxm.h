/* SPDX-License-Identifier: MIT */
#ifndef SDL_RENDER_VITAGXM_H
#define SDL_RENDER_VITAGXM_H

/*
 * Pure-MIT SDL2-Style Batched 2D Hardware Renderer Backend on VitaGXM.
 *
 * Provides SDL_Renderer-equivalent batched 2D rendering directly on SceGxm (zero vitaGL,
 * zero external shaders, zero libshacccg):
 *   - Hardware-batched textured quads with rotation, pivot, horizontal/vertical flip
 *   - Blend modes (NONE, ALPHA, ADD, MOD)
 *   - Offscreen render-to-texture targets (`vgxm_r2d_set_target`)
 *   - Clip rectangles, filled/outlined rects, lines, points
 *   - Optional `VGXM_WITH_SDL2` convenience helpers for `SDL_Surface` / `SDL_Rect`
 */

#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef VGXM_WITH_SDL2
#include <SDL2/SDL.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct VgxmR2D        VgxmR2D;
typedef struct VgxmR2DTexture VgxmR2DTexture;

typedef enum {
    VGXM_R2D_BLEND_NONE  = 0,
    VGXM_R2D_BLEND_ALPHA = 1,
    VGXM_R2D_BLEND_ADD   = 2,
    VGXM_R2D_BLEND_MOD   = 3
} VgxmR2DBlendMode;

typedef enum {
    VGXM_R2D_FLIP_NONE       = 0x0,
    VGXM_R2D_FLIP_HORIZONTAL = 0x1,
    VGXM_R2D_FLIP_VERTICAL   = 0x2
} VgxmR2DFlip;

typedef struct {
    float x, y, w, h;
} VgxmR2DRect;

typedef struct {
    float x, y;
} VgxmR2DPoint;

/** Create a batched 2D hardware renderer (call after vgxm_init()). */
VgxmR2D *vgxm_r2d_create(void);
void     vgxm_r2d_destroy(VgxmR2D *r);

/** Create a streaming or static 2D texture (set as_target=true for render-to-texture). */
VgxmR2DTexture *vgxm_r2d_create_texture(VgxmR2D *r, uint32_t w, uint32_t h,
                                        VgxmTextureFormat fmt, bool as_target);
void            vgxm_r2d_destroy_texture(VgxmR2DTexture *tex);
VgxmResult      vgxm_r2d_update_texture(VgxmR2DTexture *tex, const void *pixels, uint32_t pitch_bytes);
void            vgxm_r2d_set_texture_blend(VgxmR2DTexture *tex, VgxmR2DBlendMode mode);
void            vgxm_r2d_set_texture_color_mod(VgxmR2DTexture *tex, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void            vgxm_r2d_set_texture_filter(VgxmR2DTexture *tex, VgxmFilter filter);
const VgxmTexture *vgxm_r2d_texture_raw(const VgxmR2DTexture *tex);

/** Render state & pass management (mirrors SDL_RenderClear / SDL_RenderPresent). */
void       vgxm_r2d_set_draw_color(VgxmR2D *r, uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca);
void       vgxm_r2d_set_draw_blend_mode(VgxmR2D *r, VgxmR2DBlendMode mode);
VgxmResult vgxm_r2d_set_target(VgxmR2D *r, VgxmR2DTexture *target); /* NULL = main screen */
void       vgxm_r2d_set_clip_rect(VgxmR2D *r, const VgxmR2DRect *clip); /* NULL = disable */

/** Begin/clear active target (starts frame/pass automatically if needed). */
VgxmResult vgxm_r2d_clear(VgxmR2D *r);
void       vgxm_r2d_fill_rect(VgxmR2D *r, const VgxmR2DRect *rect);
void       vgxm_r2d_draw_rect(VgxmR2D *r, const VgxmR2DRect *rect);
void       vgxm_r2d_draw_line(VgxmR2D *r, float x0, float y0, float x1, float y1);
void       vgxm_r2d_copy(VgxmR2D *r, const VgxmR2DTexture *tex,
                         const VgxmR2DRect *src, const VgxmR2DRect *dst);
void       vgxm_r2d_copy_ex(VgxmR2D *r, const VgxmR2DTexture *tex,
                            const VgxmR2DRect *src, const VgxmR2DRect *dst,
                            float angle_deg, const VgxmR2DPoint *center, uint32_t flip);

/** Flush all queued 2D commands for the current pass. */
void       vgxm_r2d_flush(VgxmR2D *r);

/** Flush, close active pass, and present the frame. */
VgxmResult vgxm_r2d_present(VgxmR2D *r);

#ifdef VGXM_WITH_SDL2
/** Upload an SDL_Surface directly into a VitaGXM CDRAM texture (auto-converts to ABGR8888). */
static inline VgxmR2DTexture *vgxm_r2d_create_texture_from_sdl_surface(VgxmR2D *r, SDL_Surface *surf) {
    if (!r || !surf) return NULL;
    SDL_Surface *conv = SDL_ConvertSurfaceFormat(surf, SDL_PIXELFORMAT_ABGR8888, 0);
    if (!conv) return NULL;
    VgxmR2DTexture *tex = vgxm_r2d_create_texture(r, (uint32_t)conv->w, (uint32_t)conv->h,
                                                  VGXM_TEX_RGBA8, false);
    if (tex) {
        vgxm_r2d_update_texture(tex, conv->pixels, (uint32_t)conv->pitch);
    }
    SDL_FreeSurface(conv);
    return tex;
}
#endif

#ifdef __cplusplus
}
#endif

#endif /* SDL_RENDER_VITAGXM_H */
