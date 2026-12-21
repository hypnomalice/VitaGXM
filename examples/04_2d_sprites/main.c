/* SPDX-License-Identifier: MIT */
/*
 * VitaGXM 1.0 Pure-MIT 2D Tilemap + Sprite Batcher Demo (Zero external shaders!)
 * Uses vitagxm_2d.h directly to render a scrolling tilemap + 250 animated sprites + HUD at 60 FPS.
 */
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>

#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    float x, y, vx, vy, size;
    uint32_t col;
    uint8_t tile;
} Sprite;

static VgxmTexture *create_sprite_atlas(void) {
    /* 128x64 atlas containing 4x2 = 8 procedural 32x32 tiles/sprites */
    const uint32_t w = 128u, h = 64u;
    uint32_t *pix = (uint32_t *)calloc((size_t)w * h, sizeof(uint32_t));
    if (!pix) return NULL;

    for (uint32_t ty = 0; ty < 2u; ++ty) {
        for (uint32_t tx = 0; tx < 4u; ++tx) {
            uint32_t idx = ty * 4u + tx;
            for (uint32_t py = 0; py < 32u; ++py) {
                for (uint32_t px = 0; px < 32u; ++px) {
                    float dx = ((float)px - 15.5f) / 15.5f;
                    float dy = ((float)py - 15.5f) / 15.5f;
                    float r = sqrtf(dx * dx + dy * dy);
                    uint32_t col = 0u;
                    if (ty == 0u) {
                        /* Background tiles */
                        bool border = (px == 0 || py == 0 || px == 31 || py == 31);
                        uint8_t base = (uint8_t)(40u + idx * 14u);
                        col = border ? vgxm_rgba8(base + 30u, base + 40u, base + 60u, 255)
                                     : vgxm_rgba8(base, base + 12u, base + 34u, 255);
                    } else if (r <= 0.92f) {
                        /* Glowing orb sprites */
                        float glow = 1.0f - r * 0.65f;
                        uint8_t c = (uint8_t)(255.0f * glow);
                        col = vgxm_rgba8(c, c, c, 255);
                    }
                    pix[(ty * 32u + py) * w + (tx * 32u + px)] = col;
                }
            }
        }
    }

    VgxmTextureDesc td;
    memset(&td, 0, sizeof(td));
    td.width = w;
    td.height = h;
    td.format = VGXM_TEX_RGBA8;
    td.domain = VGXM_MEM_CDRAM;
    td.swizzled = true;
    td.min_filter = VGXM_FILTER_LINEAR;
    td.mag_filter = VGXM_FILTER_LINEAR;
    td.initial_data = pix;
    VgxmTexture *tex = vgxm_texture_create(&td);
    free(pix);
    return tex;
}

int main(void) {
    sceIoMkdir("ux0:data/vitagxm_2d", 0777);
    FILE *log = fopen("ux0:data/vitagxm_2d/log.txt", "w");

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.cdram_pool_bytes = 24u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 12u * 1024u * 1024u;
    VgxmResult res = vgxm_init(&desc);
    if (log) { fprintf(log, "vgxm_init=%d (2D sprites pure-MIT)\n", (int)res); fflush(log); }
    if (res != VGXM_OK) { if (log) fclose(log); sceKernelExitProcess(1); }

    vgxm_2d_init();
    VgxmTexture *atlas = create_sprite_atlas();

    Sprite sprites[250];
    for (int i = 0; i < 250; ++i) {
        sprites[i].x = (float)((i * 37) % 900) + 16.0f;
        sprites[i].y = (float)((i * 53) % 480) + 16.0f;
        sprites[i].vx = ((i & 1) ? 1.0f : -1.0f) * (1.2f + (float)(i % 5) * 0.45f);
        sprites[i].vy = ((i & 2) ? 1.0f : -1.0f) * (1.0f + (float)(i % 4) * 0.50f);
        sprites[i].size = 22.0f + (float)(i % 5) * 6.0f;
        sprites[i].col = vgxm_rgba8(
            (uint8_t)(100 + (i * 29) % 155),
            (uint8_t)(100 + (i * 47) % 155),
            (uint8_t)(130 + (i * 71) % 125),
            245);
        sprites[i].tile = (uint8_t)(4u + (i & 3));
    }

    float scroll = 0.0f;
    for (uint32_t frame = 0; ; ++frame) {
        SceCtrlData ctrl;
        memset(&ctrl, 0, sizeof(ctrl));
        if (sceCtrlPeekBufferPositive(0, &ctrl, 1) > 0 && (ctrl.buttons & SCE_CTRL_START)) break;

        scroll += 1.5f;
        vgxm_begin_frame();
        VgxmClear clr = { true, 0.04f, 0.06f, 0.11f, 1.0f, false, 1.0f, false, 0 };
        vgxm_begin_pass(NULL, &clr);

        vgxm_2d_begin();

        /* 32x18 scrolling background tilemap (576 tiles in 1 batch!) */
        float ox = fmodf(scroll, 32.0f);
        for (int ty = 0; ty < 18; ++ty) {
            for (int tx = 0; tx < 31; ++tx) {
                uint32_t t = (uint32_t)((tx + ty + (int)(scroll / 32.0f)) & 3);
                float u0 = (float)t * 0.25f;
                vgxm_2d_sprite(atlas, (float)tx * 32.0f - ox, (float)ty * 32.0f, 32.0f, 32.0f,
                               u0, 0.0f, u0 + 0.25f, 0.5f, 0xFFFFFFFFu);
            }
        }

        /* 250 bouncing sprites (same atlas -> single batched draw!) */
        for (int i = 0; i < 250; ++i) {
            sprites[i].x += sprites[i].vx;
            sprites[i].y += sprites[i].vy;
            if (sprites[i].x < 0.0f || sprites[i].x + sprites[i].size > 960.0f) sprites[i].vx = -sprites[i].vx;
            if (sprites[i].y < 0.0f || sprites[i].y + sprites[i].size > 544.0f) sprites[i].vy = -sprites[i].vy;
            float u0 = (float)(sprites[i].tile & 3u) * 0.25f + (1.0f / 128.0f);
            float u1 = (float)((sprites[i].tile & 3u) + 1u) * 0.25f - (1.0f / 128.0f);
            vgxm_2d_sprite(atlas, sprites[i].x, sprites[i].y, sprites[i].size, sprites[i].size,
                           u0, 0.5f + (1.0f / 64.0f), u1, 1.0f - (1.0f / 64.0f), sprites[i].col);
        }

        VgxmStats st;
        vgxm_get_stats(&st);
        vgxm_2d_rect(16.0f, 16.0f, 470.0f, 64.0f, vgxm_rgba8(6, 10, 18, 210));
        vgxm_2d_printf(28.0f, 24.0f, 2.0f, vgxm_rgba8(120, 245, 190, 255), "VITAGXM 1.1 2D BATCHER");
        vgxm_2d_printf(28.0f, 52.0f, 1.5f, vgxm_rgba8(230, 238, 248, 255),
                       "QUADS:808  DRAWS:%u  CPU:%.2fMS  ERR:%u",
                       st.draws, st.frame_cpu_ms, st.display_errors);
        vgxm_2d_end();

        vgxm_end_pass();
        vgxm_end_frame();

#ifdef VGXM_AUTO_SCREENSHOT
        if (frame == 90u) {
            sceIoMkdir("ux0:data/vitagxm_shots", 0777);
            vgxm_save_screenshot_bmp("ux0:data/vitagxm_shots/04_2d_sprites.bmp");
            break;
        }
#endif
        if (ctrl.buttons & SCE_CTRL_SELECT) {
            sceIoMkdir("ux0:data/vitagxm_shots", 0777);
            vgxm_save_screenshot_bmp("ux0:data/vitagxm_shots/04_2d_sprites.bmp");
        }

        if (log && frame > 0 && (frame % 60u) == 0u) {
            vgxm_get_stats(&st);
            fprintf(log, "frame=%llu cpu=%.2fms end=%.2fms disp=%.2fms draws=%u verts=%u skips=%u err=%u\n",
                    (unsigned long long)st.frame_index, st.frame_cpu_ms, st.end_scene_ms,
                    st.display_queue_ms, st.draws, st.vertices, st.redundant_skips, st.display_errors);
            fflush(log);
        }
    }

    vgxm_wait_idle();
    vgxm_2d_shutdown();
    vgxm_texture_destroy(atlas);
    vgxm_shutdown();

    if (log) fclose(log);
    sceKernelExitProcess(0);
    return 0;
}
