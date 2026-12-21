/* SPDX-License-Identifier: MIT */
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

static uint32_t next_pow2(uint32_t v) {
    if (v <= 1u) return 1u;
    v--;
    v |= v >> 1;
    v |= v >> 2;
    v |= v >> 4;
    v |= v >> 8;
    v |= v >> 16;
    return v + 1u;
}

static bool is_pow2(uint32_t v) {
    return v != 0u && (v & (v - 1u)) == 0u;
}

/* Spread lower 16 bits into even bit positions (0, 2, 4, ...) */
static inline uint32_t morton_spread(uint32_t v) {
    v &= 0x0000FFFFu;
    v = (v | (v << 8)) & 0x00FF00FFu;
    v = (v | (v << 4)) & 0x0F0F0F0Fu;
    v = (v | (v << 2)) & 0x33333333u;
    v = (v | (v << 1)) & 0x55555555u;
    return v;
}

/*
 * PowerVR SGX543 twiddled/Morton texture layout:
 * Y occupies even bits, X occupies odd bits up to min(pw, ph);
 * higher bits of the larger dimension concatenate linearly above.
 */
static void swizzle_level_to_sgx(uint8_t *dst, const uint8_t *src,
                                 uint32_t w, uint32_t h, uint32_t pw, uint32_t ph, uint32_t bpp) {
    uint32_t min_dim = (pw < ph) ? pw : ph;
    uint32_t min_bits = 0u;
    for (uint32_t t = min_dim; t > 1u; t >>= 1) min_bits++;
    const uint32_t low_mask = min_dim - 1u;
    const uint32_t high_shift = min_bits * 2u;

    for (uint32_t y = 0; y < h; ++y) {
        const uint32_t sy_low = morton_spread(y & low_mask);
        const uint32_t sy_hi  = (pw < ph) ? ((y >> min_bits) << high_shift) : 0u;
        const uint8_t *src_row = src + (size_t)y * w * bpp;

        if (bpp == 4u) {
            const uint32_t *s32 = (const uint32_t *)src_row;
            uint32_t *d32 = (uint32_t *)dst;
            for (uint32_t x = 0; x < w; ++x) {
                uint32_t idx = sy_low | (morton_spread(x & low_mask) << 1) | sy_hi
                             | ((pw > ph) ? ((x >> min_bits) << high_shift) : 0u);
                d32[idx] = s32[x];
            }
        } else if (bpp == 2u) {
            const uint16_t *s16 = (const uint16_t *)src_row;
            uint16_t *d16 = (uint16_t *)dst;
            for (uint32_t x = 0; x < w; ++x) {
                uint32_t idx = sy_low | (morton_spread(x & low_mask) << 1) | sy_hi
                             | ((pw > ph) ? ((x >> min_bits) << high_shift) : 0u);
                d16[idx] = s16[x];
            }
        } else {
            for (uint32_t x = 0; x < w; ++x) {
                uint32_t idx = sy_low | (morton_spread(x & low_mask) << 1) | sy_hi
                             | ((pw > ph) ? ((x >> min_bits) << high_shift) : 0u);
                dst[idx] = src_row[x];
            }
        }
    }
}

static size_t tex_level_bytes(VgxmTextureFormat fmt, uint32_t w, uint32_t h, uint32_t stride, bool swizzled) {
    if (fmt == VGXM_TEX_DXT1) {
        uint32_t pw = swizzled ? next_pow2(w) : w;
        uint32_t ph = swizzled ? next_pow2(h) : h;
        size_t bw = (pw + 3u) / 4u;
        size_t bh = (ph + 3u) / 4u;
        return bw * bh * 8u;
    }
    if (fmt == VGXM_TEX_DXT5) {
        uint32_t pw = swizzled ? next_pow2(w) : w;
        uint32_t ph = swizzled ? next_pow2(h) : h;
        size_t bw = (pw + 3u) / 4u;
        size_t bh = (ph + 3u) / 4u;
        return bw * bh * 16u;
    }
    if (swizzled) {
        return (size_t)next_pow2(w) * next_pow2(h) * tex_bpp(fmt);
    }
    return (size_t)stride * h * tex_bpp(fmt);
}

static size_t tex_total_bytes(VgxmTextureFormat fmt, uint32_t w, uint32_t h,
                              uint32_t stride0, uint32_t mips, bool swizzled) {
    size_t total = 0u;
    uint32_t lw = w, lh = h;
    for (uint32_t m = 0; m < mips; ++m) {
        uint32_t ls = (m == 0u && !swizzled) ? stride0 : lw;
        total += vgxm_align_up(tex_level_bytes(fmt, lw, lh, ls, swizzled), 16u);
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
    const uint32_t stride = swizzled ? next_pow2(desc->width) : (uint32_t)vgxm_align_up(desc->width, 8u);

    tex->width = desc->width;
    tex->height = desc->height;
    tex->stride = stride;
    tex->mip_levels = mips;
    tex->format = desc->format;
    tex->swizzled = swizzled;
    tex->pre_swizzled = desc->pre_swizzled || is_bc;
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
        if (is_pow2(desc->width) && is_pow2(desc->height)) {
            rc = sceGxmTextureInitSwizzled(&tex->gxm_tex, tex->alloc.ptr, gxm_fmt,
                                           desc->width, desc->height, gxm_mips);
        } else {
            rc = sceGxmTextureInitSwizzledArbitrary(&tex->gxm_tex, tex->alloc.ptr, gxm_fmt,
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
        offset += vgxm_align_up(tex_level_bytes(tex->format, lw, lh, ls, tex->swizzled), 16u);
        lw = (lw > 1u) ? (lw >> 1) : 1u;
        lh = (lh > 1u) ? (lh >> 1) : 1u;
    }

    uint32_t bpp = tex_bpp(tex->format);
    if (tex->swizzled && !tex->pre_swizzled && bpp > 0u) {
        uint32_t pw = next_pow2(lw);
        uint32_t ph = next_pow2(lh);
        size_t dst_sz = (size_t)pw * ph * bpp;
        if (offset + dst_sz > tex->alloc.size) return VGXM_ERR_INVALID_ARG;
        swizzle_level_to_sgx((uint8_t *)tex->alloc.ptr + offset, (const uint8_t *)pixels,
                             lw, lh, pw, ph, bpp);
        return VGXM_OK;
    }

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

    size_t level_sz = tex_level_bytes(tex->format, lw, lh, lw, tex->swizzled);
    size_t copy_sz = (bytes > 0u && bytes < level_sz) ? bytes : level_sz;
    if (offset + copy_sz > tex->alloc.size) return VGXM_ERR_INVALID_ARG;
    memcpy((uint8_t *)tex->alloc.ptr + offset, pixels, copy_sz);
    return VGXM_OK;
}

VgxmResult vgxm_texture_update_rect(VgxmTexture *tex, uint32_t x, uint32_t y,
                                    uint32_t w, uint32_t h,
                                    const void *pixels, uint32_t src_row_pitch_bytes) {
    if (!tex || !pixels || tex->borrowed || w == 0u || h == 0u) return VGXM_ERR_INVALID_ARG;
    if (x + w > tex->width || y + h > tex->height) return VGXM_ERR_INVALID_ARG;

    uint32_t bpp = tex_bpp(tex->format);
    if (bpp == 0u) return VGXM_ERR_UNSUPPORTED;

    uint32_t src_pitch = src_row_pitch_bytes ? src_row_pitch_bytes : (w * bpp);
    const uint8_t *src = (const uint8_t *)pixels;

    if (tex->swizzled) {
        uint32_t pw = next_pow2(tex->width);
        uint32_t ph = next_pow2(tex->height);
        uint32_t min_dim = (pw < ph) ? pw : ph;
        uint32_t min_bits = 0u;
        for (uint32_t t = min_dim; t > 1u; t >>= 1) min_bits++;
        const uint32_t low_mask = min_dim - 1u;
        const uint32_t high_shift = min_bits * 2u;
        uint8_t *dst = (uint8_t *)tex->alloc.ptr;

        for (uint32_t row = 0; row < h; ++row) {
            uint32_t dy = y + row;
            uint32_t sy_low = morton_spread(dy & low_mask);
            uint32_t sy_hi  = (pw < ph) ? ((dy >> min_bits) << high_shift) : 0u;
            const uint8_t *srow = src + (size_t)row * src_pitch;
            for (uint32_t col = 0; col < w; ++col) {
                uint32_t dx = x + col;
                uint32_t idx = sy_low | (morton_spread(dx & low_mask) << 1) | sy_hi
                             | ((pw > ph) ? ((dx >> min_bits) << high_shift) : 0u);
                memcpy(dst + (size_t)idx * bpp, srow + (size_t)col * bpp, bpp);
            }
        }
        return VGXM_OK;
    }

    size_t dst_pitch = (size_t)tex->stride * bpp;
    size_t copy_row  = (size_t)w * bpp;
    uint8_t *dst = (uint8_t *)tex->alloc.ptr + (size_t)y * dst_pitch + (size_t)x * bpp;
    for (uint32_t row = 0; row < h; ++row) {
        memcpy(dst + (size_t)row * dst_pitch, src + (size_t)row * src_pitch, copy_row);
    }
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

void vgxm_texture_size(const VgxmTexture *tex, uint32_t *out_w, uint32_t *out_h) {
    if (!tex) {
        if (out_w) *out_w = 0u;
        if (out_h) *out_h = 0u;
        return;
    }
    if (out_w) *out_w = tex->width;
    if (out_h) *out_h = tex->height;
}
