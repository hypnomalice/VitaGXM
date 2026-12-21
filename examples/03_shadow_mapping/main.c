/* SPDX-License-Identifier: MIT */
/*
 * VitaGXM 1.0 Pure-MIT Two-Pass Shadow Mapping Demo
 * Pass 1: Renders orbiting cubes into a 512x512 depth-only DF32M shadow map.
 * Pass 2: Renders the lit scene sampling the shadow map + mipmapped swizzled texture + 2D HUD.
 */
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>
#include <vitagxm/vitagxm_math.h>

#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
} MeshVert;

static const MeshVert kCubeVerts[24] = {
    { -1, -1,  1,   0,  0,  1,  0, 1 }, {  1, -1,  1,   0,  0,  1,  1, 1 },
    {  1,  1,  1,   0,  0,  1,  1, 0 }, { -1,  1,  1,   0,  0,  1,  0, 0 },
    {  1, -1, -1,   0,  0, -1,  0, 1 }, { -1, -1, -1,   0,  0, -1,  1, 1 },
    { -1,  1, -1,   0,  0, -1,  1, 0 }, {  1,  1, -1,   0,  0, -1,  0, 0 },
    {  1, -1,  1,   1,  0,  0,  0, 1 }, {  1, -1, -1,   1,  0,  0,  1, 1 },
    {  1,  1, -1,   1,  0,  0,  1, 0 }, {  1,  1,  1,   1,  0,  0,  0, 0 },
    { -1, -1, -1,  -1,  0,  0,  0, 1 }, { -1, -1,  1,  -1,  0,  0,  1, 1 },
    { -1,  1,  1,  -1,  0,  0,  1, 0 }, { -1,  1, -1,  -1,  0,  0,  0, 0 },
    { -1,  1,  1,   0,  1,  0,  0, 1 }, {  1,  1,  1,   0,  1,  0,  1, 1 },
    {  1,  1, -1,   0,  1,  0,  1, 0 }, { -1,  1, -1,   0,  1,  0,  0, 0 },
    { -1, -1, -1,   0, -1,  0,  0, 1 }, {  1, -1, -1,   0, -1,  0,  1, 1 },
    {  1, -1,  1,   0, -1,  0,  1, 0 }, { -1, -1,  1,   0, -1,  0,  0, 0 },
};

static const uint16_t kCubeIndices[36] = {
     0,  1,  2,   0,  2,  3,   4,  5,  6,   4,  6,  7,
     8,  9, 10,   8, 10, 11,  12, 13, 14,  12, 14, 15,
    16, 17, 18,  16, 18, 19,  20, 21, 22,  20, 22, 23,
};

static VgxmTexture *create_mipmapped_tile_tex(void) {
    const uint32_t sz = 128u;
    uint32_t *pix = (uint32_t *)malloc((size_t)sz * sz * sizeof(uint32_t));
    if (!pix) return NULL;
    for (uint32_t y = 0; y < sz; ++y) {
        for (uint32_t x = 0; x < sz; ++x) {
            bool b = (((x >> 4) ^ (y >> 4)) & 1u) != 0u;
            pix[y * sz + x] = b ? vgxm_rgba8(210, 220, 235, 255) : vgxm_rgba8(90, 120, 165, 255);
        }
    }

    VgxmTextureDesc td;
    memset(&td, 0, sizeof(td));
    td.width = sz;
    td.height = sz;
    td.mip_levels = 5u;
    td.format = VGXM_TEX_RGBA8;
    td.domain = VGXM_MEM_CDRAM;
    td.swizzled = true;
    td.min_filter = VGXM_FILTER_LINEAR;
    td.mag_filter = VGXM_FILTER_LINEAR;
    td.wrap_u = VGXM_WRAP_REPEAT;
    td.wrap_v = VGXM_WRAP_REPEAT;
    VgxmTexture *tex = vgxm_texture_create(&td);
    if (tex) {
        vgxm_texture_generate_mipmaps(tex, pix);
    }
    free(pix);
    return tex;
}

int main(void) {
    sceIoMkdir("ux0:data/vitagxm_shadow", 0777);
    FILE *log = fopen("ux0:data/vitagxm_shadow/log.txt", "w");

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.cdram_pool_bytes = 32u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 16u * 1024u * 1024u;
    VgxmResult res = vgxm_init(&desc);
    if (log) { fprintf(log, "vgxm_init=%d (shadow-map pure-MIT)\n", (int)res); fflush(log); }
    if (res != VGXM_OK) { if (log) fclose(log); sceKernelExitProcess(1); }

    vgxm_2d_init();

    VgxmBank   *bank    = vgxm_bank_load_file("app0:shadow_shaders.gxb");
    VgxmShader *depth_v = vgxm_bank_get_shader(bank, "shadow_depth_v", VGXM_STAGE_VERTEX);
    VgxmShader *depth_f = vgxm_bank_get_shader(bank, "shadow_depth_f", VGXM_STAGE_FRAGMENT);
    VgxmShader *lit_v   = vgxm_bank_get_shader(bank, "shadow_lit_v",   VGXM_STAGE_VERTEX);
    VgxmShader *lit_f   = vgxm_bank_get_shader(bank, "shadow_lit_f",   VGXM_STAGE_FRAGMENT);
    vgxm_bank_destroy(bank);

    /* Shadow depth pass pipeline */
    VgxmPipelineDesc dp;
    vgxm_pipeline_desc_defaults(&dp);
    dp.vertex_shader = depth_v;
    dp.fragment_shader = depth_f;
    dp.attrib_count = 1u;
    dp.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    dp.stream_count = 1u;
    dp.streams[0] = (VgxmVertexStream){ sizeof(MeshVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    dp.color_mask = VGXM_COLOR_MASK_NONE;
    dp.cull = VGXM_CULL_CCW; /* Front-face cull reduces shadow acne */
    dp.depth_bias_factor = 2;
    dp.depth_bias_units = 4;
    VgxmPipeline *depth_pipe = vgxm_pipeline_create(&dp);

    /* Main lit + shadowed pipeline */
    VgxmPipelineDesc lp;
    vgxm_pipeline_desc_defaults(&lp);
    lp.vertex_shader = lit_v;
    lp.fragment_shader = lit_f;
    lp.attrib_count = 3u;
    lp.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,                 SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    lp.attribs[1] = (VgxmVertexAttrib){ "a_nrm", 0, 3u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    lp.attribs[2] = (VgxmVertexAttrib){ "a_uv",  0, 6u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    lp.stream_count = 1u;
    lp.streams[0] = (VgxmVertexStream){ sizeof(MeshVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    lp.cull = VGXM_CULL_CW;
    VgxmPipeline *lit_pipe = vgxm_pipeline_create(&lp);

    VgxmUniform u_light_mvp = vgxm_shader_uniform(depth_v, "u_light_mvp");
    VgxmUniform u_mvp       = vgxm_shader_uniform(lit_v,   "u_mvp");
    VgxmUniform u_model     = vgxm_shader_uniform(lit_v,   "u_model");
    VgxmUniform u_light_vp  = vgxm_shader_uniform(lit_v,   "u_light_vp");
    VgxmUniform u_tint      = vgxm_shader_uniform(lit_f,   "u_tint");
    VgxmUniform u_light_dir = vgxm_shader_uniform(lit_f,   "u_light_dir");

    VgxmTargetDesc sd;
    vgxm_target_desc_defaults(&sd, 512u, 512u);
    sd.depth_only = true;
    sd.depth_sampleable = true;
    VgxmTarget *shadow_map = vgxm_target_create(&sd);

    VgxmBufferDesc vd = { sizeof(kCubeVerts), 16u, VGXM_MEM_CDRAM, kCubeVerts };
    VgxmBufferDesc id = { sizeof(kCubeIndices), 16u, VGXM_MEM_CDRAM, kCubeIndices };
    VgxmBuffer *vbo = vgxm_buffer_create(&vd);
    VgxmBuffer *ibo = vgxm_buffer_create(&id);
    VgxmTexture *tex = create_mipmapped_tile_tex();

    if (log) {
        fprintf(log, "setup: depth_pipe=%p lit_pipe=%p shadow_map=%p depth_tex=%p tex=%p\n",
                (void *)depth_pipe, (void *)lit_pipe, (void *)shadow_map,
                (void *)vgxm_target_depth_texture(shadow_map), (void *)tex);
        fflush(log);
    }

    float t = 0.0f;
    for (uint32_t frame = 0; ; ++frame) {
        SceCtrlData ctrl;
        memset(&ctrl, 0, sizeof(ctrl));
        if (sceCtrlPeekBufferPositive(0, &ctrl, 1) > 0 && (ctrl.buttons & SCE_CTRL_START)) break;

        t += 0.02f;
        float lx = cosf(t * 0.5f) * 8.0f;
        float ly = 10.0f;
        float lz = sinf(t * 0.5f) * 8.0f;
        VgxmMat4 light_view = vgxm_mat4_lookat(lx, ly, lz,  0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f);
        VgxmMat4 light_proj = vgxm_mat4_ortho(-9.0f, 9.0f, -9.0f, 9.0f, 1.0f, 28.0f);
        VgxmMat4 light_vp   = vgxm_mat4_mul(light_proj, light_view);

        VgxmMat4 cam_view = vgxm_mat4_lookat(0.0f, 7.5f, 13.0f,  0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f);
        VgxmMat4 cam_proj = vgxm_mat4_perspective(0.95f, 960.0f / 544.0f, 0.2f, 60.0f);
        VgxmMat4 cam_vp   = vgxm_mat4_mul(cam_proj, cam_view);

        VgxmMat4 models[7];
        models[0] = vgxm_mat4_mul(vgxm_mat4_translate(0.0f, -1.6f, 0.0f), vgxm_mat4_scale(7.5f, 0.35f, 7.5f));
        for (int i = 0; i < 6; ++i) {
            float a = t + (float)i * 1.0472f;
            float rx = cosf(a) * 3.8f;
            float rz = sinf(a) * 3.8f;
            float ry = 0.8f + sinf(t * 2.0f + (float)i) * 0.45f;
            models[i + 1] = vgxm_mat4_mul(
                vgxm_mat4_translate(rx, ry, rz),
                vgxm_mat4_mul(vgxm_mat4_rotate_y(a * 1.5f), vgxm_mat4_scale(0.85f, 0.85f, 0.85f)));
        }

        vgxm_begin_frame();

        /* Pass 1: 512x512 Depth-Only Shadow Map */
        VgxmClear sclr = { false, 0, 0, 0, 1, true, 1.0f, false, 0 };
        vgxm_begin_pass(shadow_map, &sclr);
        vgxm_bind_pipeline(depth_pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        for (int i = 1; i < 7; ++i) {
            VgxmMat4 lmvp = vgxm_mat4_mul(light_vp, models[i]);
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_write_fast(vu, u_light_mvp, lmvp.m, 16u);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 36u);
        }
        vgxm_end_pass();

        /* Pass 2: Main 960x544 Lit Scene with Shadow Map */
        VgxmClear mclr = { true, 0.06f, 0.09f, 0.16f, 1.0f, true, 1.0f, false, 0 };
        vgxm_begin_pass(NULL, &mclr);
        vgxm_bind_pipeline(lit_pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        vgxm_bind_texture(0u, tex);
        vgxm_bind_texture(1u, vgxm_target_depth_texture(shadow_map));

        float ldir[4] = { lx, ly, lz, 0.0f };
        for (int i = 0; i < 7; ++i) {
            VgxmMat4 mvp = vgxm_mat4_mul(cam_vp, models[i]);
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_write_fast(vu, u_mvp, mvp.m, 16u);
            vgxm_uniform_write_fast(vu, u_model, models[i].m, 16u);
            vgxm_uniform_write_fast(vu, u_light_vp, light_vp.m, 16u);

            float tint[4];
            if (i == 0) {
                tint[0] = 0.85f; tint[1] = 0.88f; tint[2] = 0.92f; tint[3] = 1.0f;
            } else {
                tint[0] = 0.95f; tint[1] = 0.55f + 0.07f * (float)i; tint[2] = 0.40f + 0.09f * (float)i; tint[3] = 1.0f;
            }
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_write_fast(fu, u_tint, tint, 4u);
            vgxm_uniform_write_fast(fu, u_light_dir, ldir, 4u);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 36u);
        }

        VgxmStats st;
        vgxm_get_stats(&st);
        vgxm_2d_begin();
        vgxm_2d_rect(16.0f, 16.0f, 470.0f, 64.0f, vgxm_rgba8(8, 12, 22, 200));
        vgxm_2d_printf(28.0f, 24.0f, 2.0f, vgxm_rgba8(255, 220, 120, 255), "VITAGXM 1.1 SHADOW MAP");
        vgxm_2d_printf(28.0f, 52.0f, 1.5f, vgxm_rgba8(220, 235, 250, 255),
                       "DRAWS:%u  SKIPS:%u  CPU:%.2fMS  ERR:%u",
                       st.draws, st.redundant_skips, st.frame_cpu_ms, st.display_errors);
        vgxm_2d_end();

        vgxm_end_pass();
        vgxm_end_frame();

#ifdef VGXM_AUTO_SCREENSHOT
        if (frame == 90u) {
            sceIoMkdir("ux0:data/vitagxm_shots", 0777);
            vgxm_save_screenshot_bmp("ux0:data/vitagxm_shots/03_shadow_mapping.bmp");
            break;
        }
#endif
        if (ctrl.buttons & SCE_CTRL_SELECT) {
            sceIoMkdir("ux0:data/vitagxm_shots", 0777);
            vgxm_save_screenshot_bmp("ux0:data/vitagxm_shots/03_shadow_mapping.bmp");
        }

        if (log && frame > 0 && (frame % 60u) == 0u) {
            vgxm_get_stats(&st);
            fprintf(log, "frame=%llu cpu=%.2fms end=%.2fms disp=%.2fms draws=%u skips=%u cdram=%u/%u err=%u\n",
                    (unsigned long long)st.frame_index, st.frame_cpu_ms, st.end_scene_ms,
                    st.display_queue_ms, st.draws, st.redundant_skips,
                    st.cdram_used_bytes, st.cdram_total_bytes, st.display_errors);
            fflush(log);
        }
    }

    vgxm_wait_idle();
    vgxm_2d_shutdown();
    vgxm_target_destroy(shadow_map);
    vgxm_texture_destroy(tex);
    vgxm_buffer_destroy(ibo);
    vgxm_buffer_destroy(vbo);
    vgxm_pipeline_destroy(lit_pipe);
    vgxm_pipeline_destroy(depth_pipe);
    vgxm_shader_destroy(lit_f);
    vgxm_shader_destroy(lit_v);
    vgxm_shader_destroy(depth_f);
    vgxm_shader_destroy(depth_v);
    vgxm_shutdown();

    if (log) fclose(log);
    sceKernelExitProcess(0);
    return 0;
}
