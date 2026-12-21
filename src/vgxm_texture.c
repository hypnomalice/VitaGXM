#include "vgxm_internal.h"

SceGxmTextureAddrMode vgxm_to_gxm_wrap(VgxmWrap w) {
    switch (w) {
    case VGXM_WRAP_REPEAT: return SCE_GXM_TEXTURE_ADDR_REPEAT;
    case VGXM_WRAP_MIRROR: return SCE_GXM_TEXTURE_ADDR_MIRROR;
    case VGXM_WRAP_CLAMP:
    default:               return SCE_GXM_TEXTURE_ADDR_CLAMP;
    }
}

SceGxmTextureFilter vgxm_to_gxm_filter(VgxmFilter f) {
    return (f == VGXM_FILTER_NEAREST) ? SCE_GXM_TEXTURE_FILTER_POINT
                                      : SCE_GXM_TEXTURE_FILTER_LINEAR;
}

static SceGxmTextureFormat to_gxm_tex_fmt(VgxmTextureFormat fmt) {
    switch (fmt) {
    case VGXM_TEX_RGBA8:    return SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
    case VGXM_TEX_RGB565:   return SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB;
    case VGXM_TEX_RGBA4444: return SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ABGR;
    case VGXM_TEX_RGBA5551: return SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR;
    case VGXM_TEX_U8:       return SCE_GXM_TEXTURE_FORMAT_U8_R;
    case VGXM_TEX_L8A8:     return SCE_GXM_TEXTURE_FORMAT_L8A8;
    case VGXM_TEX_DXT1:     return SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR;
    case VGXM_TEX_DXT5:     return SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR;
    case VGXM_TEX_P8_RGBA:  return SCE_GXM_TEXTURE_FORMAT_P8_ABGR;
    default:                return SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
    }
}

static uint32_t tex_bpp(VgxmTextureFormat fmt) {
    switch (fmt) {
    case VGXM_TEX_RGBA8:    return 4u;
    case VGXM_TEX_RGB565:
    case VGXM_TEX_RGBA4444:
    case VGXM_TEX_RGBA5551:
    case VGXM_TEX_L8A8:     return 2u;
    case VGXM_TEX_U8:
    case VGXM_TEX_P8_RGBA:  return 1u;
    default:                return 0u; /* block compressed */
    }
}

static size_t tex_level_bytes(VgxmTextureFormat fmt, uint32_t w, uint32_t h, uint32_t stride) {
    if (fmt == VGXM_TEX_DXT1) {
        size_t bw = (w + 3u) / 4u;
        size_t bh = (h + 3u) / 4u;
        return bw * bh * 8u;
    }
    if (fmt == VGXM_TEX_DXT5) {
        size_t bw = (w + 3u) / 4u;
        size_t bh = (h + 3u) / 4u;
        return bw * bh * 16u;
    }
    return (size_t)stride * h * tex_bpp(fmt);
}

static size_t tex_total_bytes(VgxmTextureFormat fmt, uint32_t w, uint32_t h,
                              uint32_t stride0, uint32_t mips, bool swizzled) {
    size_t total = 0u;
    uint32_t lw = w, lh = h;
    for (uint32_t m = 0; m < mips; ++m) {
        uint32_t ls = (m == 0u && !swizzled) ? stride0 : lw;
        total += vgxm_align_up(tex_level_bytes(fmt, lw, lh, ls), 16u);
        lw = (lw > 1u) ? (lw >> 1) : 1u;
        lh = (lh > 1u) ? (lh >> 1) : 1u;
    }
    return total;
}

VgxmTexture *vgxm_texture_create(const VgxmTextureDesc *desc) {
    if (!g_vgxm.initialized || !desc || desc->width == 0u || desc->height == 0u) return NULL;
    if (desc->width > 4096u || desc->height > 4096u) return NULL;

    VgxmTexture *tex = (VgxmTexture *)calloc(1, sizeof(VgxmTexture));
    if (!tex) return NULL;

    const bool is_bc = (desc->format == VGXM_TEX_DXT1 || desc->format == VGXM_TEX_DXT5);
    const bool swizzled = desc->swizzled || is_bc;
    const uint32_t mips = (desc->mip_levels > 1u) ? desc->mip_levels : 1u;
    const uint32_t stride = swizzled ? desc->width : (uint32_t)vgxm_align_up(desc->width, 8u);

    tex->width = desc->width;
    tex->height = desc->height;
    tex->stride = stride;
    tex->mip_levels = mips;
    tex->format = desc->format;
    tex->swizzled = swizzled;
    tex->min_filter = desc->min_filter;
    tex->mag_filter = desc->mag_filter;
    tex->wrap_u = desc->wrap_u;
    tex->wrap_v = desc->wrap_v;

    size_t bytes = tex_total_bytes(desc->format, desc->width, desc->height, stride, mips, swizzled);
    if (desc->initial_bytes > bytes) bytes = desc->initial_bytes;

    if (vgxm_pool_alloc(desc->domain, bytes, 64u, &tex->alloc) != VGXM_OK) {
        free(tex);
        return NULL;
    }
    memset(tex->alloc.ptr, 0, bytes);

    if (desc->format == VGXM_TEX_P8_RGBA) {
        if (vgxm_pool_alloc(desc->domain, 256u * sizeof(uint32_t), 64u, &tex->palette_alloc) != VGXM_OK) {
            vgxm_pool_free(&tex->alloc);
            free(tex);
            return NULL;
        }
        if (desc->palette_rgba) {
            memcpy(tex->palette_alloc.ptr, desc->palette_rgba, 256u * sizeof(uint32_t));
        } else {
            memset(tex->palette_alloc.ptr, 0xFF, 256u * sizeof(uint32_t));
        }
    }

    SceGxmTextureFormat gxm_fmt = to_gxm_tex_fmt(desc->format);
    uint32_t gxm_mips = (mips > 1u) ? mips : 0u;
    int rc;
    if (swizzled) {
        rc = sceGxmTextureInitSwizzledArbitrary(&tex->gxm_tex, tex->alloc.ptr, gxm_fmt,
                                                desc->width, desc->height, gxm_mips);
        if (rc < 0) {
            rc = sceGxmTextureInitSwizzled(&tex->gxm_tex, tex->alloc.ptr, gxm_fmt,
                                           desc->width, desc->height, gxm_mips);
        }
    } else if (stride != desc->width && gxm_mips == 0u) {
        rc = sceGxmTextureInitLinearStrided(&tex->gxm_tex, tex->alloc.ptr, gxm_fmt,
                                            desc->width, desc->height, stride * tex_bpp(desc->format));
    } else {
        rc = sceGxmTextureInitLinear(&tex->gxm_tex, tex->alloc.ptr, gxm_fmt,
                                     desc->width, desc->height, gxm_mips);
    }

    if (rc < 0) {
        vgxm_pool_free(&tex->palette_alloc);
        vgxm_pool_free(&tex->alloc);
        free(tex);
        return NULL;
    }

    if (desc->format == VGXM_TEX_P8_RGBA) {
        sceGxmTextureSetPalette(&tex->gxm_tex, tex->palette_alloc.ptr);
    }

    vgxm_texture_set_sampler(tex, desc->min_filter, desc->mag_filter, desc->wrap_u, desc->wrap_v);
    if (mips > 1u) {
        sceGxmTextureSetMipFilter(&tex->gxm_tex, SCE_GXM_TEXTURE_MIP_FILTER_ENABLED);
    }

    if (desc->initial_data) {
        vgxm_texture_update(tex, 0u, desc->initial_data, desc->initial_bytes);
    }
    return tex;
}

VgxmResult vgxm_texture_update(VgxmTexture *tex, uint32_t mip, const void *pixels, size_t bytes) {
    if (!tex || !pixels || tex->borrowed || mip >= tex->mip_levels) return VGXM_ERR_INVALID_ARG;

    size_t offset = 0u;
    uint32_t lw = tex->width, lh = tex->height;
    for (uint32_t m = 0; m < mip; ++m) {
        uint32_t ls = (m == 0u && !tex->swizzled) ? tex->stride : lw;
        offset += vgxm_align_up(tex_level_bytes(tex->format, lw, lh, ls), 16u);
        lw = (lw > 1u) ? (lw >> 1) : 1u;
        lh = (lh > 1u) ? (lh >> 1) : 1u;
    }

    uint32_t bpp = tex_bpp(tex->format);
    if (!tex->swizzled && mip == 0u && tex->stride != lw && bpp > 0u) {
        size_t row_src = (size_t)lw * bpp;
        size_t row_dst = (size_t)tex->stride * bpp;
        const uint8_t *src = (const uint8_t *)pixels;
        uint8_t *dst = (uint8_t *)tex->alloc.ptr + offset;
        for (uint32_t y = 0; y < lh; ++y) {
            memcpy(dst + y * row_dst, src + y * row_src, row_src);
        }
        return VGXM_OK;
    }

    size_t level_sz = tex_level_bytes(tex->format, lw, lh, lw);
    size_t copy_sz = (bytes > 0u && bytes < level_sz) ? bytes : level_sz;
    if (offset + copy_sz > tex->alloc.size) return VGXM_ERR_INVALID_ARG;
    memcpy((uint8_t *)tex->alloc.ptr + offset, pixels, copy_sz);
    return VGXM_OK;
}

void vgxm_texture_set_sampler(VgxmTexture *tex, VgxmFilter min_f, VgxmFilter mag_f,
                              VgxmWrap wrap_u, VgxmWrap wrap_v) {
    if (!tex) return;
    tex->min_filter = min_f;
    tex->mag_filter = mag_f;
    tex->wrap_u = wrap_u;
    tex->wrap_v = wrap_v;
    sceGxmTextureSetMinFilter(&tex->gxm_tex, vgxm_to_gxm_filter(min_f));
    sceGxmTextureSetMagFilter(&tex->gxm_tex, vgxm_to_gxm_filter(mag_f));
    sceGxmTextureSetUAddrMode(&tex->gxm_tex, vgxm_to_gxm_wrap(wrap_u));
    sceGxmTextureSetVAddrMode(&tex->gxm_tex, vgxm_to_gxm_wrap(wrap_v));
}

static void texture_free_now(void *obj) {
    VgxmTexture *tex = (VgxmTexture *)obj;
    if (!tex) return;
    vgxm_pool_free(&tex->palette_alloc);
    vgxm_pool_free(&tex->alloc);
    free(tex);
}

void vgxm_texture_destroy(VgxmTexture *tex) {
    if (!tex || tex->borrowed) return;
    vgxm_defer(texture_free_now, tex);
}

const SceGxmTexture *vgxm_texture_raw(const VgxmTexture *tex) {
    return tex ? &tex->gxm_tex : NULL;
}
