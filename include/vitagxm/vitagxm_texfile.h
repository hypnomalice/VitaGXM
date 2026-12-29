/* SPDX-License-Identifier: MIT */
#ifndef VITAGXM_TEXFILE_H
#define VITAGXM_TEXFILE_H

/*
 * Header-only loader for VitaGXM pre-swizzled `.vgxt` binary textures produced by
 * `tools/vgxm_texconv.py`. Uploads directly into CDRAM/LPDDR with `pre_swizzled = true`
 * (zero runtime Morton swizzling, zero runtime mipmap generation, DMAC accelerated).
 */

#include "vitagxm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char     magic[4];      /* "VGXT" */
    uint16_t version;       /* 1 */
    uint16_t format;        /* VgxmTextureFormat */
    uint16_t width;
    uint16_t height;
    uint8_t  mip_levels;
    uint8_t  flags;         /* bit 0: swizzled, bit 1: srgb */
    uint16_t palette_count; /* 0, 16, or 256 */
    uint32_t payload_bytes;
    uint32_t reserved[3];
} VgxtHeader;

static inline uint32_t vgxt_next_pow2(uint32_t v) {
    if (v <= 1u) return 1u;
    v--;
    v |= v >> 1;
    v |= v >> 2;
    v |= v >> 4;
    v |= v >> 8;
    v |= v >> 16;
    return v + 1u;
}

static inline size_t vgxt_level_bytes(VgxmTextureFormat fmt, uint32_t w, uint32_t h,
                                      uint32_t stride, bool swizzled) {
    switch (fmt) {
    case VGXM_TEX_YUV420P2_BT601:
    case VGXM_TEX_YUV420P2_BT709:
    case VGXM_TEX_YVU420P2_BT601:
    case VGXM_TEX_YUV420P3_BT601:
    case VGXM_TEX_YUV420P3_BT709:
        return ((size_t)w * (size_t)h * 3u) / 2u;
    case VGXM_TEX_P4_RGBA:
        return swizzled ? (((size_t)vgxt_next_pow2(w) * (size_t)vgxt_next_pow2(h) + 1u) / 2u)
                        : (((size_t)stride * (size_t)h + 1u) / 2u);
    case VGXM_TEX_DXT1: {
        uint32_t pw = swizzled ? vgxt_next_pow2(w) : w;
        uint32_t ph = swizzled ? vgxt_next_pow2(h) : h;
        return ((size_t)(pw + 3u) / 4u) * ((size_t)(ph + 3u) / 4u) * 8u;
    }
    case VGXM_TEX_DXT3:
    case VGXM_TEX_DXT5: {
        uint32_t pw = swizzled ? vgxt_next_pow2(w) : w;
        uint32_t ph = swizzled ? vgxt_next_pow2(h) : h;
        return ((size_t)(pw + 3u) / 4u) * ((size_t)(ph + 3u) / 4u) * 16u;
    }
    case VGXM_TEX_PVRT2: {
        uint32_t pw = vgxt_next_pow2(w < 16u ? 16u : w);
        uint32_t ph = vgxt_next_pow2(h < 8u ? 8u : h);
        return ((size_t)pw * (size_t)ph) / 4u;
    }
    case VGXM_TEX_PVRT4: {
        uint32_t pw = vgxt_next_pow2(w < 8u ? 8u : w);
        uint32_t ph = vgxt_next_pow2(h < 8u ? 8u : h);
        return ((size_t)pw * (size_t)ph) / 2u;
    }
    case VGXM_TEX_RGBA16F:
        return (swizzled ? (size_t)vgxt_next_pow2(w) * (size_t)vgxt_next_pow2(h)
                         : (size_t)stride * (size_t)h) * 8u;
    case VGXM_TEX_RGBA8:
        return (swizzled ? (size_t)vgxt_next_pow2(w) * (size_t)vgxt_next_pow2(h)
                         : (size_t)stride * (size_t)h) * 4u;
    case VGXM_TEX_RGB565:
    case VGXM_TEX_RGBA4444:
    case VGXM_TEX_RGBA5551:
    case VGXM_TEX_L8A8:
    case VGXM_TEX_R16F:
        return (swizzled ? (size_t)vgxt_next_pow2(w) * (size_t)vgxt_next_pow2(h)
                         : (size_t)stride * (size_t)h) * 2u;
    case VGXM_TEX_U8:
    case VGXM_TEX_P8_RGBA:
        return swizzled ? (size_t)vgxt_next_pow2(w) * (size_t)vgxt_next_pow2(h)
                        : (size_t)stride * (size_t)h;
    default:
        return 0u;
    }
}

static inline size_t vgxt_expected_bytes(VgxmTextureFormat fmt, uint32_t w, uint32_t h,
                                         uint32_t mips, bool swizzled_req) {
    bool is_yuv = (fmt == VGXM_TEX_YUV420P2_BT601 || fmt == VGXM_TEX_YUV420P2_BT709 ||
                   fmt == VGXM_TEX_YVU420P2_BT601 || fmt == VGXM_TEX_YUV420P3_BT601 ||
                   fmt == VGXM_TEX_YUV420P3_BT709);
    bool is_bc  = (fmt == VGXM_TEX_DXT1 || fmt == VGXM_TEX_DXT3 || fmt == VGXM_TEX_DXT5 ||
                   fmt == VGXM_TEX_PVRT2 || fmt == VGXM_TEX_PVRT4);
    bool is_pal = (fmt == VGXM_TEX_P8_RGBA || fmt == VGXM_TEX_P4_RGBA);
    bool is_p4  = (fmt == VGXM_TEX_P4_RGBA);
    bool swizzled = is_yuv ? false : (swizzled_req || is_bc || is_pal);
    uint32_t eff_mips = (is_yuv || mips <= 1u) ? 1u : mips;
    uint32_t align_px = is_p4 ? 16u : 8u;
    uint32_t stride0 = is_yuv ? w
                     : (swizzled ? vgxt_next_pow2(w)
                                 : ((w + align_px - 1u) & ~(align_px - 1u)));
    size_t total = 0u;
    uint32_t lw = w, lh = h;
    for (uint32_t m = 0; m < eff_mips; ++m) {
        uint32_t ls = (m == 0u && !swizzled) ? stride0 : lw;
        size_t lv = vgxt_level_bytes(fmt, lw, lh, ls, swizzled);
        if (lv == 0u) return 0u;
        total += lv;
        lw = (lw > 1u) ? (lw >> 1) : 1u;
        lh = (lh > 1u) ? (lh >> 1) : 1u;
    }
    return (total + 15u) & ~(size_t)15u;
}

static inline VgxmTexture *vgxm_texture_load_vgxt_mem(const void *data, size_t bytes,
                                                      VgxmMemDomain domain) {
    if (!data || bytes < sizeof(VgxtHeader)) return NULL;
    VgxtHeader hdr;
    memcpy(&hdr, data, sizeof(hdr));
    if (memcmp(hdr.magic, "VGXT", 4) != 0 || hdr.version != 1u ||
        hdr.width == 0u || hdr.height == 0u || hdr.width > 4096u || hdr.height > 4096u) {
        return NULL;
    }

    const size_t pal_bytes = (size_t)hdr.palette_count * sizeof(uint32_t);
    const size_t pix_off = sizeof(VgxtHeader) + pal_bytes;
    /* Overflow-safe bounds check for 32-bit size_t */
    if (pix_off > bytes || (size_t)hdr.payload_bytes > bytes - pix_off) return NULL;

    VgxmTextureFormat fmt = (VgxmTextureFormat)hdr.format;
    if (fmt == VGXM_TEX_P8_RGBA && hdr.palette_count != 0u && hdr.palette_count < 256u) return NULL;
    if (fmt == VGXM_TEX_P4_RGBA && hdr.palette_count != 0u && hdr.palette_count < 16u) return NULL;

    uint32_t mips = hdr.mip_levels ? hdr.mip_levels : 1u;
    bool swizzled = (hdr.flags & 1u) != 0u;
    size_t tex_bytes = vgxt_expected_bytes(fmt, hdr.width, hdr.height, mips, swizzled);
    if (tex_bytes == 0u || (size_t)hdr.payload_bytes > tex_bytes) return NULL;

    const uint8_t *base = (const uint8_t *)data;
    const uint32_t *pal = hdr.palette_count ? (const uint32_t *)(base + sizeof(VgxtHeader)) : NULL;
    const uint8_t *pix = base + pix_off;

    VgxmTextureDesc td;
    memset(&td, 0, sizeof(td));
    td.width        = hdr.width;
    td.height       = hdr.height;
    td.mip_levels   = mips;
    td.format       = fmt;
    td.domain       = domain;
    td.swizzled     = swizzled;
    td.srgb         = (hdr.flags & 2u) != 0u;
    td.pre_swizzled = true;
    td.min_filter   = VGXM_FILTER_LINEAR;
    td.mag_filter   = VGXM_FILTER_LINEAR;
    td.wrap_u       = VGXM_WRAP_CLAMP;
    td.wrap_v       = VGXM_WRAP_CLAMP;
    td.palette_rgba = pal;

    VgxmTexture *tex = vgxm_texture_create(&td);
    if (!tex) return NULL;

    /* Copy the pre-packed, pre-swizzled mip chain straight into GPU memory */
    const SceGxmTexture *raw = vgxm_texture_raw(tex);
    void *gpu_dst = raw ? sceGxmTextureGetData(raw) : NULL;
    if (!gpu_dst) {
        vgxm_texture_destroy(tex);
        return NULL;
    }
    memcpy(gpu_dst, pix, hdr.payload_bytes);
    return tex;
}

static inline VgxmTexture *vgxm_texture_load_vgxt_file(const char *path, VgxmMemDomain domain) {
    if (!path) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= (long)sizeof(VgxtHeader) || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    void *buf = malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    VgxmTexture *tex = vgxm_texture_load_vgxt_mem(buf, got, domain);
    free(buf);
    return tex;
}

#ifdef __cplusplus
}
#endif

#endif /* VITAGXM_TEXFILE_H */
