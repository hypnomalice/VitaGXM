/* SPDX-License-Identifier: MIT */
#include "vgxm_internal.h"

void vgxm_target_desc_defaults(VgxmTargetDesc *desc, uint32_t width, uint32_t height) {
    if (!desc) return;
    memset(desc, 0, sizeof(*desc));
    desc->width = width;
    desc->height = height;
    desc->with_depth = true;
    desc->swizzled = false;
    desc->domain = VGXM_MEM_CDRAM;
    desc->msaa = SCE_GXM_MULTISAMPLE_NONE;
    desc->depth_only = false;
    desc->depth_sampleable = false;
    desc->preserve_depth = false;
    desc->scenes_per_frame = 4u;
}

VgxmTarget *vgxm_target_create(const VgxmTargetDesc *desc) {
    if (!g_vgxm.initialized || !desc || desc->width == 0u || desc->height == 0u) return NULL;
    if (desc->depth_only && !desc->with_depth) return NULL;

    VgxmTarget *t = (VgxmTarget *)calloc(1, sizeof(VgxmTarget));
    if (!t) return NULL;

    t->width = desc->width;
    t->height = desc->height;
    t->stride = (uint32_t)vgxm_align_up(desc->width, 64u);
    t->has_color = !desc->depth_only;
    t->with_depth = desc->with_depth || desc->depth_only || desc->depth_sampleable;
    t->depth_sampleable = desc->depth_sampleable;
    t->preserve_depth = desc->preserve_depth;
    t->msaa = desc->msaa;

    SceGxmRenderTargetParams rt_params;
    memset(&rt_params, 0, sizeof(rt_params));
    rt_params.flags = 0;
    rt_params.width = t->width;
    rt_params.height = t->height;
    rt_params.scenesPerFrame = desc->scenes_per_frame ? desc->scenes_per_frame : 4u;
    rt_params.multisampleMode = t->msaa;
    rt_params.multisampleLocations = 0;
    rt_params.driverMemBlock = -1;

    if (sceGxmCreateRenderTarget(&rt_params, &t->rt) < 0) {
        free(t);
        return NULL;
    }

    if (t->has_color) {
        const size_t color_bytes = (size_t)t->stride * t->height * 4u;
        if (vgxm_pool_alloc(desc->domain, color_bytes, 64u, &t->color_alloc) != VGXM_OK) {
            sceGxmDestroyRenderTarget(t->rt);
            free(t);
            return NULL;
        }
        memset(t->color_alloc.ptr, 0, color_bytes);

        SceGxmColorSurfaceType surf_type = desc->swizzled ? SCE_GXM_COLOR_SURFACE_SWIZZLED
                                                          : SCE_GXM_COLOR_SURFACE_LINEAR;
        if (sceGxmColorSurfaceInit(&t->color_surface,
                                   SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                   surf_type,
                                   (t->msaa == SCE_GXM_MULTISAMPLE_NONE) ? SCE_GXM_COLOR_SURFACE_SCALE_NONE
                                                                         : SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE,
                                   SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                   t->width,
                                   t->height,
                                   t->stride,
                                   t->color_alloc.ptr) < 0) {
            vgxm_pool_free(&t->color_alloc);
            sceGxmDestroyRenderTarget(t->rt);
            free(t);
            return NULL;
        }

        /* Sampleable texture view of color surface */
        t->color_tex.width = t->width;
        t->color_tex.height = t->height;
        t->color_tex.stride = t->stride;
        t->color_tex.mip_levels = 1;
        t->color_tex.format = VGXM_TEX_RGBA8;
        t->color_tex.swizzled = desc->swizzled;
        t->color_tex.borrowed = true;
        t->color_tex.min_filter = VGXM_FILTER_LINEAR;
        t->color_tex.mag_filter = VGXM_FILTER_LINEAR;
        t->color_tex.wrap_u = VGXM_WRAP_CLAMP;
        t->color_tex.wrap_v = VGXM_WRAP_CLAMP;

        if (desc->swizzled) {
            sceGxmTextureInitSwizzled(&t->color_tex.gxm_tex, t->color_alloc.ptr,
                                      SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, t->width, t->height, 0);
        } else {
            sceGxmTextureInitLinearStrided(&t->color_tex.gxm_tex, t->color_alloc.ptr,
                                           SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,
                                           t->width, t->height, t->stride * 4u);
        }
        sceGxmTextureSetMinFilter(&t->color_tex.gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetMagFilter(&t->color_tex.gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetUAddrMode(&t->color_tex.gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
        sceGxmTextureSetVAddrMode(&t->color_tex.gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
    }

    if (t->with_depth) {
        const uint32_t dw = (uint32_t)vgxm_align_up(t->width, SCE_GXM_TILE_SIZEX);
        const uint32_t dh = (uint32_t)vgxm_align_up(t->height, SCE_GXM_TILE_SIZEY);
        uint32_t samples = dw * dh;
        if (t->msaa == SCE_GXM_MULTISAMPLE_4X) samples *= 4u;
        else if (t->msaa == SCE_GXM_MULTISAMPLE_2X) samples *= 2u;

        if (vgxm_pool_alloc(desc->domain, (size_t)samples * 4u, 64u, &t->depth_alloc) != VGXM_OK) {
            vgxm_pool_free(&t->color_alloc);
            sceGxmDestroyRenderTarget(t->rt);
            free(t);
            return NULL;
        }

        SceGxmDepthStencilFormat ds_fmt = t->depth_sampleable ? SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M
                                                              : SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24;
        SceGxmDepthStencilSurfaceType ds_type = t->depth_sampleable ? SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR
                                                                    : SCE_GXM_DEPTH_STENCIL_SURFACE_TILED;
        uint32_t ds_stride = (t->msaa == SCE_GXM_MULTISAMPLE_4X) ? (dw * 2u) : dw;

        if (sceGxmDepthStencilSurfaceInit(&t->depth_surface,
                                          ds_fmt,
                                          ds_type,
                                          ds_stride,
                                          t->depth_alloc.ptr,
                                          NULL) < 0) {
            vgxm_pool_free(&t->depth_alloc);
            vgxm_pool_free(&t->color_alloc);
            sceGxmDestroyRenderTarget(t->rt);
            free(t);
            return NULL;
        }

        if (t->depth_sampleable || t->preserve_depth) {
            sceGxmDepthStencilSurfaceSetForceStoreMode(&t->depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
        }
        if (t->preserve_depth) {
            sceGxmDepthStencilSurfaceSetForceLoadMode(&t->depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
        }

        if (t->depth_sampleable) {
            t->depth_tex.width = t->width;
            t->depth_tex.height = t->height;
            t->depth_tex.stride = ds_stride;
            t->depth_tex.mip_levels = 1;
            t->depth_tex.borrowed = true;
            t->depth_tex.min_filter = VGXM_FILTER_NEAREST;
            t->depth_tex.mag_filter = VGXM_FILTER_NEAREST;
            t->depth_tex.wrap_u = VGXM_WRAP_CLAMP;
            t->depth_tex.wrap_v = VGXM_WRAP_CLAMP;

            sceGxmTextureInitLinearStrided(&t->depth_tex.gxm_tex, t->depth_alloc.ptr,
                                           SCE_GXM_TEXTURE_FORMAT_DF32M,
                                           t->width, t->height, ds_stride * 4u);
            sceGxmTextureSetMinFilter(&t->depth_tex.gxm_tex, SCE_GXM_TEXTURE_FILTER_POINT);
            sceGxmTextureSetMagFilter(&t->depth_tex.gxm_tex, SCE_GXM_TEXTURE_FILTER_POINT);
            sceGxmTextureSetUAddrMode(&t->depth_tex.gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(&t->depth_tex.gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
        }
    }

    return t;
}

static void target_free_now(void *obj) {
    VgxmTarget *t = (VgxmTarget *)obj;
    if (!t) return;
    if (t->rt) sceGxmDestroyRenderTarget(t->rt);
    vgxm_pool_free(&t->depth_alloc);
    vgxm_pool_free(&t->color_alloc);
    free(t);
}

void vgxm_target_destroy(VgxmTarget *target) {
    if (!target) return;
    vgxm_defer(target_free_now, target);
}

const VgxmTexture *vgxm_target_texture(const VgxmTarget *target) {
    return (target && target->has_color) ? &target->color_tex : NULL;
}

const VgxmTexture *vgxm_target_depth_texture(const VgxmTarget *target) {
    return (target && target->depth_sampleable) ? &target->depth_tex : NULL;
}

void vgxm_target_size(const VgxmTarget *target, uint32_t *out_w, uint32_t *out_h) {
    uint32_t w = target ? target->width : VGXM_DISPLAY_WIDTH;
    uint32_t h = target ? target->height : VGXM_DISPLAY_HEIGHT;
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
}

VgxmResult vgxm_begin_pass(VgxmTarget *target, const VgxmClear *clear) {
    if (!g_vgxm.initialized || !g_vgxm.in_frame) return VGXM_ERR_NOT_INIT;
    if (g_vgxm.in_pass) return VGXM_ERR_INVALID_ARG;

    SceGxmRenderTarget *rt = target ? target->rt : g_vgxm.display_rt;
    SceGxmColorSurface *cs = target ? (target->has_color ? &target->color_surface : NULL)
                                    : &g_vgxm.fb_surf[g_vgxm.fb_back];
    SceGxmDepthStencilSurface *ds = target ? (target->with_depth ? &target->depth_surface : NULL)
                                           : &g_vgxm.display_depth_surf;
    SceGxmSyncObject *frag_sync = target ? NULL : g_vgxm.fb_sync[g_vgxm.fb_back];

    /* Use zero-cost SGX543 tile background clear for depth/stencil before BeginScene */
    bool hw_cleared_depth = false;
    bool hw_cleared_stencil = false;
    if (ds) {
        if (clear && (clear->clear_depth || clear->clear_stencil)) {
            if (clear->clear_depth) {
                sceGxmDepthStencilSurfaceSetBackgroundDepth(ds, clear->depth);
                hw_cleared_depth = true;
            }
            if (clear->clear_stencil) {
                sceGxmDepthStencilSurfaceSetBackgroundStencil(ds, clear->stencil);
                hw_cleared_stencil = true;
            }
            /* Only disable force-load when clearing depth (or not preserving) */
            if (!target || !target->preserve_depth || clear->clear_depth) {
                sceGxmDepthStencilSurfaceSetForceLoadMode(ds, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
            }
        } else if (target && target->preserve_depth) {
            sceGxmDepthStencilSurfaceSetForceLoadMode(ds, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
        }
    }

    if (sceGxmBeginScene(g_vgxm.ctx, 0, rt, NULL, NULL, frag_sync, cs, ds) < 0) {
        return VGXM_ERR_GXM;
    }

    g_vgxm.in_pass = true;
    g_vgxm.active_target = target;
    g_vgxm.pass_w = target ? target->width : VGXM_DISPLAY_WIDTH;
    g_vgxm.pass_h = target ? target->height : VGXM_DISPLAY_HEIGHT;
    g_vgxm.bound_pipe = NULL;
    if (!target) {
        g_vgxm.display_pass_rendered = true;
    }

    vgxm_set_viewport(0.0f, 0.0f, (float)g_vgxm.pass_w, (float)g_vgxm.pass_h, 0.0f, 1.0f);
    vgxm_set_scissor(0u, 0u, g_vgxm.pass_w, g_vgxm.pass_h);

    if (clear) {
        VgxmClear rem = *clear;
        if (!cs) rem.clear_color = false;
        if (hw_cleared_depth) rem.clear_depth = false;
        if (hw_cleared_stencil) rem.clear_stencil = false;
        if (rem.clear_color || rem.clear_depth || rem.clear_stencil) {
            vgxm_clear_draw(&rem);
        }
    }
    return VGXM_OK;
}

void vgxm_clear(const VgxmClear *clear) {
    if (!g_vgxm.initialized || !g_vgxm.in_pass || !clear) return;
    vgxm_clear_draw(clear);
}

VgxmResult vgxm_end_pass(void) {
    if (!g_vgxm.initialized || !g_vgxm.in_pass) return VGXM_ERR_NOT_INIT;

    uint64_t t0 = sceKernelGetProcessTimeWide();
    int rc = sceGxmEndScene(g_vgxm.ctx, NULL, NULL);
    uint64_t t1 = sceKernelGetProcessTimeWide();
    g_vgxm.stats.end_scene_ms += (float)(t1 - t0) * 0.001f;

    g_vgxm.in_pass = false;
    g_vgxm.active_target = NULL;
    g_vgxm.bound_pipe = NULL;
    return (rc < 0) ? VGXM_ERR_GXM : VGXM_OK;
}
