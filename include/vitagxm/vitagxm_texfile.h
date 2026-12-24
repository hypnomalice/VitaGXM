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

static inline VgxmTexture *vgxm_texture_load_vgxt_mem(const void *data, size_t bytes,
                                                      VgxmMemDomain domain) {
    if (!data || bytes < sizeof(VgxtHeader)) return NULL;
    VgxtHeader hdr;
    memcpy(&hdr, data, sizeof(hdr));
    if (memcmp(hdr.magic, "VGXT", 4) != 0 || hdr.version != 1u || hdr.width == 0u || hdr.height == 0u) {
        return NULL;
    }

    const size_t pal_bytes = (size_t)hdr.palette_count * sizeof(uint32_t);
    const size_t pix_off = sizeof(VgxtHeader) + pal_bytes;
    if (pix_off + hdr.payload_bytes > bytes) return NULL;

    const uint8_t *base = (const uint8_t *)data;
    const uint32_t *pal = hdr.palette_count ? (const uint32_t *)(base + sizeof(VgxtHeader)) : NULL;
    const uint8_t *pix = base + pix_off;

    VgxmTextureDesc td;
    memset(&td, 0, sizeof(td));
    td.width        = hdr.width;
    td.height       = hdr.height;
    td.mip_levels   = hdr.mip_levels ? hdr.mip_levels : 1u;
    td.format       = (VgxmTextureFormat)hdr.format;
    td.domain       = domain;
    td.swizzled     = (hdr.flags & 1u) != 0u;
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
