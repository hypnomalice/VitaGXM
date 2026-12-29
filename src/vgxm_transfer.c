/* SPDX-License-Identifier: MIT */
#include "vgxm_internal.h"

static bool to_transfer_fmt(VgxmTextureFormat fmt, SceGxmTransferFormat *out_fmt, uint32_t *out_bpp) {
    switch (fmt) {
    case VGXM_TEX_RGBA8:
        *out_fmt = SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR;
        *out_bpp = 4u;
        return true;
    case VGXM_TEX_RGB565:
        /* SceGxmTransfer only exposes U5U6U5_BGR (no U5U6U5_RGB enum exists in SGX543/VitaSDK).
         * Same-format RGB565<->RGB565 copy/downscale/fill preserves the 5-6-5 channel positions;
         * cross-format conversions involving VGXM_TEX_RGB565 are rejected below to avoid R/B swap. */
        *out_fmt = SCE_GXM_TRANSFER_FORMAT_U5U6U5_BGR;
        *out_bpp = 2u;
        return true;
    case VGXM_TEX_RGBA4444:
        *out_fmt = SCE_GXM_TRANSFER_FORMAT_U4U4U4U4_ABGR;
        *out_bpp = 2u;
        return true;
    case VGXM_TEX_RGBA5551:
        *out_fmt = SCE_GXM_TRANSFER_FORMAT_U1U5U5U5_ABGR;
        *out_bpp = 2u;
        return true;
    case VGXM_TEX_U8:
        *out_fmt = SCE_GXM_TRANSFER_FORMAT_U8_R;
        *out_bpp = 1u;
        return true;
    case VGXM_TEX_L8A8:
        *out_fmt = SCE_GXM_TRANSFER_FORMAT_U8U8_GR;
        *out_bpp = 2u;
        return true;
    default:
        return false;
    }
}

static SceGxmTransferColorKeyMode to_transfer_ck(VgxmColorKeyMode m) {
    switch (m) {
    case VGXM_COLORKEY_PASS:   return SCE_GXM_TRANSFER_COLORKEY_PASS;
    case VGXM_COLORKEY_REJECT: return SCE_GXM_TRANSFER_COLORKEY_REJECT;
    case VGXM_COLORKEY_NONE:
    default:                   return SCE_GXM_TRANSFER_COLORKEY_NONE;
    }
}

VgxmResult vgxm_transfer_fill(VgxmTexture *dst, uint32_t x, uint32_t y,
                              uint32_t w, uint32_t h, uint32_t abgr, bool wait) {
    if (!g_vgxm.initialized) return VGXM_ERR_NOT_INIT;
    if (!dst || w == 0u || h == 0u ||
        w > dst->width || h > dst->height ||
        x > dst->width - w || y > dst->height - h) {
        vgxm_report_error(VGXM_ERR_INVALID_ARG, "vgxm_transfer_fill", "invalid destination or rect out of bounds");
        return VGXM_ERR_INVALID_ARG;
    }
    if (dst->swizzled) {
        vgxm_report_error(VGXM_ERR_UNSUPPORTED, "vgxm_transfer_fill", "sceGxmTransferFill requires a linear texture");
        return VGXM_ERR_UNSUPPORTED;
    }

    SceGxmTransferFormat fmt;
    uint32_t bpp = 0u;
    if (!to_transfer_fmt(dst->format, &fmt, &bpp)) {
        vgxm_report_error(VGXM_ERR_UNSUPPORTED, "vgxm_transfer_fill", "unsupported transfer format");
        return VGXM_ERR_UNSUPPORTED;
    }

    void *dst_ptr = sceGxmTextureGetData(&dst->gxm_tex);
    if (!dst_ptr) return VGXM_ERR_INVALID_ARG;

    int32_t stride_bytes = (int32_t)(dst->stride * bpp);
    int rc = sceGxmTransferFill(abgr, fmt, dst_ptr, x, y, w, h, stride_bytes, NULL, 0u, NULL);
    if (rc < 0) {
        vgxm_report_error(VGXM_ERR_GXM, "vgxm_transfer_fill", "sceGxmTransferFill failed");
        return VGXM_ERR_GXM;
    }
    if (wait) {
        if (sceGxmTransferFinish() < 0) return VGXM_ERR_GXM;
    }
    return VGXM_OK;
}

VgxmResult vgxm_transfer_copy_colorkey(const VgxmTexture *src, uint32_t sx, uint32_t sy,
                                       VgxmTexture *dst, uint32_t dx, uint32_t dy,
                                       uint32_t w, uint32_t h,
                                       uint32_t key_color, uint32_t key_mask,
                                       VgxmColorKeyMode key_mode, bool wait) {
    if (!g_vgxm.initialized) return VGXM_ERR_NOT_INIT;
    if (!src || !dst || w == 0u || h == 0u ||
        w > src->width || h > src->height ||
        sx > src->width - w || sy > src->height - h ||
        w > dst->width || h > dst->height ||
        dx > dst->width - w || dy > dst->height - h) {
        vgxm_report_error(VGXM_ERR_INVALID_ARG, "vgxm_transfer_copy", "invalid texture or rect out of bounds");
        return VGXM_ERR_INVALID_ARG;
    }

    if (src->format != dst->format &&
        (src->format == VGXM_TEX_RGB565 || dst->format == VGXM_TEX_RGB565)) {
        vgxm_report_error(VGXM_ERR_UNSUPPORTED, "vgxm_transfer_copy",
                          "SceGxmTransfer lacks U5U6U5_RGB; cross-format RGB565 conversion is unsupported");
        return VGXM_ERR_UNSUPPORTED;
    }

    SceGxmTransferFormat src_fmt, dst_fmt;
    uint32_t src_bpp = 0u, dst_bpp = 0u;
    if (!to_transfer_fmt(src->format, &src_fmt, &src_bpp) ||
        !to_transfer_fmt(dst->format, &dst_fmt, &dst_bpp)) {
        vgxm_report_error(VGXM_ERR_UNSUPPORTED, "vgxm_transfer_copy", "unsupported transfer format");
        return VGXM_ERR_UNSUPPORTED;
    }

    if ((src->swizzled && (!vgxm_is_pow2(src->width) || !vgxm_is_pow2(src->height) || sx != 0u || sy != 0u || w != src->width || h != src->height)) ||
        (dst->swizzled && (!vgxm_is_pow2(dst->width) || !vgxm_is_pow2(dst->height) || dx != 0u || dy != 0u || w != dst->width || h != dst->height))) {
        vgxm_report_error(VGXM_ERR_UNSUPPORTED, "vgxm_transfer_copy",
                          "swizzled SceGxmTransfer requires full power-of-two texture copy at (0,0)");
        return VGXM_ERR_UNSUPPORTED;
    }

    const void *src_ptr = sceGxmTextureGetData(&src->gxm_tex);
    void       *dst_ptr = sceGxmTextureGetData(&dst->gxm_tex);
    if (!src_ptr || !dst_ptr) return VGXM_ERR_INVALID_ARG;

    SceGxmTransferType src_type = src->swizzled ? SCE_GXM_TRANSFER_SWIZZLED : SCE_GXM_TRANSFER_LINEAR;
    SceGxmTransferType dst_type = dst->swizzled ? SCE_GXM_TRANSFER_SWIZZLED : SCE_GXM_TRANSFER_LINEAR;
    int32_t src_stride = src->swizzled ? 0 : (int32_t)(src->stride * src_bpp);
    int32_t dst_stride = dst->swizzled ? 0 : (int32_t)(dst->stride * dst_bpp);

    int rc = sceGxmTransferCopy(w, h,
                                key_color, key_mask, to_transfer_ck(key_mode),
                                src_fmt, src_type, src_ptr, sx, sy, src_stride,
                                dst_fmt, dst_type, dst_ptr, dx, dy, dst_stride,
                                NULL, 0u, NULL);
    if (rc < 0) {
        vgxm_report_error(VGXM_ERR_GXM, "vgxm_transfer_copy", "sceGxmTransferCopy failed");
        return VGXM_ERR_GXM;
    }
    if (wait) {
        if (sceGxmTransferFinish() < 0) return VGXM_ERR_GXM;
    }
    return VGXM_OK;
}

VgxmResult vgxm_transfer_copy(const VgxmTexture *src, uint32_t sx, uint32_t sy,
                              VgxmTexture *dst, uint32_t dx, uint32_t dy,
                              uint32_t w, uint32_t h, bool wait) {
    return vgxm_transfer_copy_colorkey(src, sx, sy, dst, dx, dy, w, h,
                                       0u, 0u, VGXM_COLORKEY_NONE, wait);
}

VgxmResult vgxm_transfer_downscale(const VgxmTexture *src, uint32_t sx, uint32_t sy,
                                   uint32_t sw, uint32_t sh,
                                   VgxmTexture *dst, uint32_t dx, uint32_t dy, bool wait) {
    if (!g_vgxm.initialized) return VGXM_ERR_NOT_INIT;
    if (!src || !dst || sw < 2u || sh < 2u || (sw & 1u) != 0u || (sh & 1u) != 0u ||
        sw > src->width || sh > src->height ||
        sx > src->width - sw || sy > src->height - sh ||
        (sw >> 1) > dst->width || (sh >> 1) > dst->height ||
        dx > dst->width - (sw >> 1) || dy > dst->height - (sh >> 1)) {
        vgxm_report_error(VGXM_ERR_INVALID_ARG, "vgxm_transfer_downscale",
                          "requires even source size >= 2 and valid destination bounds");
        return VGXM_ERR_INVALID_ARG;
    }
    if (src->format != dst->format &&
        (src->format == VGXM_TEX_RGB565 || dst->format == VGXM_TEX_RGB565)) {
        vgxm_report_error(VGXM_ERR_UNSUPPORTED, "vgxm_transfer_downscale",
                          "SceGxmTransfer lacks U5U6U5_RGB; cross-format RGB565 downscale is unsupported");
        return VGXM_ERR_UNSUPPORTED;
    }
    if (src->swizzled || dst->swizzled) {
        vgxm_report_error(VGXM_ERR_UNSUPPORTED, "vgxm_transfer_downscale",
                          "sceGxmTransferDownscale requires linear textures");
        return VGXM_ERR_UNSUPPORTED;
    }

    SceGxmTransferFormat src_fmt, dst_fmt;
    uint32_t src_bpp = 0u, dst_bpp = 0u;
    if (!to_transfer_fmt(src->format, &src_fmt, &src_bpp) ||
        !to_transfer_fmt(dst->format, &dst_fmt, &dst_bpp)) {
        vgxm_report_error(VGXM_ERR_UNSUPPORTED, "vgxm_transfer_downscale", "unsupported transfer format");
        return VGXM_ERR_UNSUPPORTED;
    }

    const void *src_ptr = sceGxmTextureGetData(&src->gxm_tex);
    void       *dst_ptr = sceGxmTextureGetData(&dst->gxm_tex);
    if (!src_ptr || !dst_ptr) return VGXM_ERR_INVALID_ARG;

    int rc = sceGxmTransferDownscale(src_fmt, src_ptr, sx, sy, sw, sh, (int)(src->stride * src_bpp),
                                     dst_fmt, dst_ptr, dx, dy, (int)(dst->stride * dst_bpp),
                                     NULL, 0u, NULL);
    if (rc < 0) {
        vgxm_report_error(VGXM_ERR_GXM, "vgxm_transfer_downscale", "sceGxmTransferDownscale failed");
        return VGXM_ERR_GXM;
    }
    if (wait) {
        if (sceGxmTransferFinish() < 0) return VGXM_ERR_GXM;
    }
    return VGXM_OK;
}

VgxmResult vgxm_transfer_generate_mipmaps(VgxmTexture *tex) {
    if (!g_vgxm.initialized) return VGXM_ERR_NOT_INIT;
    if (!tex || tex->borrowed || tex->mip_levels <= 1u) return VGXM_ERR_INVALID_ARG;
    if (tex->swizzled) {
        vgxm_report_error(VGXM_ERR_UNSUPPORTED, "vgxm_transfer_generate_mipmaps",
                          "hardware downscale mipgen requires a linear uncompressed texture");
        return VGXM_ERR_UNSUPPORTED;
    }

    SceGxmTransferFormat fmt;
    uint32_t bpp = 0u;
    if (!to_transfer_fmt(tex->format, &fmt, &bpp)) return VGXM_ERR_UNSUPPORTED;

    uint8_t *base = (uint8_t *)sceGxmTextureGetData(&tex->gxm_tex);
    if (!base) return VGXM_ERR_INVALID_ARG;

    for (uint32_t m = 1u; m < tex->mip_levels; ++m) {
        uint32_t sw = 0u, sh = 0u, sstride = 0u;
        uint32_t dw = 0u, dh = 0u, dstride = 0u;
        size_t soff = vgxm_tex_mip_offset(tex, m - 1u, &sw, &sh, &sstride);
        size_t doff = vgxm_tex_mip_offset(tex, m, &dw, &dh, &dstride);

        if (sw >= 2u && sh >= 2u && (sw & 1u) == 0u && (sh & 1u) == 0u) {
            int rc = sceGxmTransferDownscale(fmt, base + soff, 0u, 0u, sw, sh, (int)(sstride * bpp),
                                             fmt, base + doff, 0u, 0u, (int)(dstride * bpp),
                                             NULL, 0u, NULL);
            if (rc < 0) {
                sceGxmTransferFinish();
                vgxm_report_error(VGXM_ERR_GXM, "vgxm_transfer_generate_mipmaps",
                                  "sceGxmTransferDownscale failed");
                return VGXM_ERR_GXM;
            }
            /* Wait between dependent mip levels so level m-1 completes before sampling */
            if (sceGxmTransferFinish() < 0) return VGXM_ERR_GXM;
        } else {
            /* Edge case: 1xN or Nx1 tail mip copy */
            memcpy(base + doff, base + soff, (size_t)dw * (size_t)dh * bpp);
        }
    }
    return VGXM_OK;
}

VgxmResult vgxm_transfer_finish(void) {
    if (!g_vgxm.initialized) return VGXM_ERR_NOT_INIT;
    return (sceGxmTransferFinish() < 0) ? VGXM_ERR_GXM : VGXM_OK;
}
