/* SPDX-License-Identifier: MIT */
#ifndef VITAGXM_TTF_H
#define VITAGXM_TTF_H

/*
 * Optional header-only TrueType font atlas helper for VitaGXM's 2D batcher.
 * Requires the user to include `stb_truetype.h` (public domain / MIT) before this header
 * and define `VITAGXM_TTF_IMPLEMENTATION` in exactly one C/C++ translation unit.
 *
 * Example:
 *   #define STB_TRUETYPE_IMPLEMENTATION
 *   #include "stb_truetype.h"
 *   #define VITAGXM_TTF_IMPLEMENTATION
 *   #include <vitagxm/vitagxm_ttf.h>
 */

#include "vitagxm_2d.h"
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    VgxmTexture    *atlas;
    uint32_t        atlas_w;
    uint32_t        atlas_h;
    float           pixel_height;
    int             first_char;
    int             num_chars;
    stbtt_bakedchar *chars;
} VgxmFont;

/** Bake ASCII range [32..126] from a TTF buffer into a CDRAM RGBA8 alpha atlas. */
VgxmFont *vgxm_ttf_create_from_memory(const void *ttf_bytes, float pixel_height,
                                      uint32_t atlas_w, uint32_t atlas_h);

/** Destroy a baked VgxmFont and its GPU atlas texture. */
void vgxm_ttf_destroy(VgxmFont *font);

/** Draw text inside an active vgxm_2d_begin() / vgxm_2d_end() batch. */
void vgxm_ttf_draw(const VgxmFont *font, float x, float y, uint32_t abgr, const char *text);

/** Measure pixel width of a single line of text. */
float vgxm_ttf_measure_width(const VgxmFont *font, const char *text);

#ifdef VITAGXM_TTF_IMPLEMENTATION

VgxmFont *vgxm_ttf_create_from_memory(const void *ttf_bytes, float pixel_height,
                                      uint32_t atlas_w, uint32_t atlas_h) {
    if (!ttf_bytes || pixel_height <= 0.0f) return NULL;
    if (atlas_w == 0u) atlas_w = 512u;
    if (atlas_h == 0u) atlas_h = 512u;

    const int first_char = 32;
    const int num_chars  = 96;

    uint8_t *alpha = (uint8_t *)calloc((size_t)atlas_w * atlas_h, 1u);
    stbtt_bakedchar *chars = (stbtt_bakedchar *)calloc((size_t)num_chars, sizeof(stbtt_bakedchar));
    if (!alpha || !chars) {
        free(alpha);
        free(chars);
        return NULL;
    }

    int rc = stbtt_BakeFontBitmap((const unsigned char *)ttf_bytes, 0, pixel_height,
                                  alpha, (int)atlas_w, (int)atlas_h, first_char, num_chars, chars);
    if (rc <= 0) {
        free(alpha);
        free(chars);
        return NULL;
    }

    uint32_t *rgba = (uint32_t *)malloc((size_t)atlas_w * atlas_h * sizeof(uint32_t));
    if (!rgba) {
        free(alpha);
        free(chars);
        return NULL;
    }
    for (size_t i = 0; i < (size_t)atlas_w * atlas_h; ++i) {
        rgba[i] = 0x00FFFFFFu | ((uint32_t)alpha[i] << 24);
    }
    free(alpha);

    VgxmTextureDesc td;
    memset(&td, 0, sizeof(td));
    td.width = atlas_w;
    td.height = atlas_h;
    td.format = VGXM_TEX_RGBA8;
    td.domain = VGXM_MEM_CDRAM;
    td.swizzled = true;
    td.min_filter = VGXM_FILTER_LINEAR;
    td.mag_filter = VGXM_FILTER_LINEAR;
    td.wrap_u = VGXM_WRAP_CLAMP;
    td.wrap_v = VGXM_WRAP_CLAMP;
    td.initial_data = rgba;

    VgxmTexture *tex = vgxm_texture_create(&td);
    free(rgba);
    if (!tex) {
        free(chars);
        return NULL;
    }

    VgxmFont *font = (VgxmFont *)calloc(1, sizeof(VgxmFont));
    if (!font) {
        vgxm_texture_destroy(tex);
        free(chars);
        return NULL;
    }
    font->atlas        = tex;
    font->atlas_w      = atlas_w;
    font->atlas_h      = atlas_h;
    font->pixel_height = pixel_height;
    font->first_char   = first_char;
    font->num_chars    = num_chars;
    font->chars        = chars;
    return font;
}

void vgxm_ttf_destroy(VgxmFont *font) {
    if (!font) return;
    if (font->atlas) vgxm_texture_destroy(font->atlas);
    free(font->chars);
    free(font);
}

void vgxm_ttf_draw(const VgxmFont *font, float x, float y, uint32_t abgr, const char *text) {
    if (!font || !text) return;
    float cx = x;
    float cy = y + font->pixel_height;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if (*p == '\n') {
            cx = x;
            cy += font->pixel_height * 1.2f;
            continue;
        }
        int c = (int)(*p);
        if (c < font->first_char || c >= font->first_char + font->num_chars) continue;
        stbtt_aligned_quad q;
        stbtt_GetBakedQuad(font->chars, (int)font->atlas_w, (int)font->atlas_h,
                           c - font->first_char, &cx, &cy, &q, 1);
        vgxm_2d_sprite(font->atlas, q.x0, q.y0, q.x1 - q.x0, q.y1 - q.y0,
                       q.s0, q.t0, q.s1, q.t1, abgr);
    }
}

float vgxm_ttf_measure_width(const VgxmFont *font, const char *text) {
    if (!font || !text) return 0.0f;
    float x = 0.0f, y = 0.0f;
    for (const unsigned char *p = (const unsigned char *)text; *p && *p != '\n'; ++p) {
        int c = (int)(*p);
        if (c < font->first_char || c >= font->first_char + font->num_chars) continue;
        stbtt_aligned_quad q;
        stbtt_GetBakedQuad(font->chars, (int)font->atlas_w, (int)font->atlas_h,
                           c - font->first_char, &x, &y, &q, 1);
    }
    return x;
}

#endif /* VITAGXM_TTF_IMPLEMENTATION */

#ifdef __cplusplus
}
#endif

#endif /* VITAGXM_TTF_H */
