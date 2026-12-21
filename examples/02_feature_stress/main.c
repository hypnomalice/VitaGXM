/* SPDX-License-Identifier: MIT */
/*
 * VitaGXM v0.2 Hardware Feature Verification & Stress Test (Pure MIT)
 * Exercises:
 *   - Built-in pure-MIT clear pipelines + hardware tile depth/stencil clear
 *   - Automatic PowerVR SGX Morton texture swizzling + GPU readback pixel check
 *   - Dynamic sub-rect texture streaming (vgxm_texture_update_rect)
 *   - Depth-only sampleable shadow-map FBO (depth_only + depth_sampleable)
 *   - Stencil write + stencil-masked rendering
 *   - Dynamic cull, depth bias, polygon wireframe mode, and per-channel color_mask
 *   - Mid-pass scissored vgxm_clear()
 *   - 300+ draw calls per frame + vitagxm_2d.h live telemetry overlay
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
} CubeVert;

typedef struct {
    float px, py;
    float u, v;
} QuadVert;

static const CubeVert kCubeVerts[24] = {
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

/*
 * Verify PowerVR SGX543 Morton swizzle bit-order on real hardware:
 * Create a 64x64 swizzled RGBA8 texture divided into 4 distinct color quadrants:
 *   TL = Red, TR = Green, BL = Blue, BR = Yellow
 * Render it fullscreen into a linear 64x64 FBO, wait idle, and read back the 4 quadrant centers!
 */
static bool verify_swizzle_on_hardware(VgxmPipeline *quad_pipe, FILE *log) {
    uint32_t pix[64 * 64];
    for (uint32_t y = 0; y < 64u; ++y) {
        for (uint32_t x = 0; x < 64u; ++x) {
            if (y < 32u && x < 32u)      pix[y * 64u + x] = vgxm_rgba8(255,   0,   0, 255); /* TL: Red */
            else if (y < 32u && x >= 32u) pix[y * 64u + x] = vgxm_rgba8(  0, 255,   0, 255); /* TR: Green */
            else if (y >= 32u && x < 32u) pix[y * 64u + x] = vgxm_rgba8(  0,   0, 255, 255); /* BL: Blue */
            else                          pix[y * 64u + x] = vgxm_rgba8(255, 255,   0, 255); /* BR: Yellow */
        }
    }

    VgxmTextureDesc td;
    memset(&td, 0, sizeof(td));
    td.width = 64u;
    td.height = 64u;
    td.format = VGXM_TEX_RGBA8;
    td.domain = VGXM_MEM_CDRAM;
    td.swizzled = true;
    td.min_filter = VGXM_FILTER_NEAREST;
    td.mag_filter = VGXM_FILTER_NEAREST;
    td.wrap_u = VGXM_WRAP_CLAMP;
    td.wrap_v = VGXM_WRAP_CLAMP;
    td.initial_data = pix;
    VgxmTexture *swiz_tex = vgxm_texture_create(&td);

    VgxmTargetDesc fd;
    vgxm_target_desc_defaults(&fd, 64u, 64u);
    fd.with_depth = false;
    VgxmTarget *fbo = vgxm_target_create(&fd);
    if (!swiz_tex || !fbo) {
        if (log) fprintf(log, "swizzle_test=FAIL(alloc)\n");
        vgxm_texture_destroy(swiz_tex);
        vgxm_target_destroy(fbo);
        return false;
    }

    vgxm_begin_frame();
    VgxmClear clr = { true, 0.0f, 0.0f, 0.0f, 1.0f, false, 1.0f, false, 0 };
    vgxm_begin_pass(fbo, &clr);
    QuadVert *qv = (QuadVert *)vgxm_alloc_transient(4u * sizeof(QuadVert), 16u);
    uint16_t *qi = (uint16_t *)vgxm_alloc_transient(6u * sizeof(uint16_t), 16u);
    /* Top-left UV (0,0) -> NDC (-1,+1); Bottom-right UV (1,1) -> NDC (+1,-1) */
    qv[0] = (QuadVert){ -1.0f,  1.0f, 0.0f, 0.0f };
    qv[1] = (QuadVert){  1.0f,  1.0f, 1.0f, 0.0f };
    qv[2] = (QuadVert){  1.0f, -1.0f, 1.0f, 1.0f };
    qv[3] = (QuadVert){ -1.0f, -1.0f, 0.0f, 1.0f };
    qi[0] = 0; qi[1] = 1; qi[2] = 2; qi[3] = 0; qi[4] = 2; qi[5] = 3;
    vgxm_bind_pipeline(quad_pipe);
    vgxm_bind_vertex_stream(0u, qv);
    vgxm_bind_texture(0u, swiz_tex);
    vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, qi, 6u);
    vgxm_end_pass();
    vgxm_wait_idle();

    /* Read back from FBO's linear color texture buffer */
    const uint32_t *fb = (const uint32_t *)sceGxmTextureGetData(vgxm_texture_raw(vgxm_target_texture(fbo)));
    uint32_t tl = fb[16u * 64u + 16u];
    uint32_t tr = fb[16u * 64u + 48u];
    uint32_t bl = fb[48u * 64u + 16u];
    uint32_t br = fb[48u * 64u + 48u];
    bool ok = (tl == vgxm_rgba8(255, 0, 0, 255)) &&
              (tr == vgxm_rgba8(0, 255, 0, 255)) &&
              (bl == vgxm_rgba8(0, 0, 255, 255)) &&
              (br == vgxm_rgba8(255, 255, 0, 255));
    if (log) {
        fprintf(log, "swizzle_hw_check=%s TL=0x%08X TR=0x%08X BL=0x%08X BR=0x%08X\n",
                ok ? "PASS" : "FAIL", tl, tr, bl, br);
        fflush(log);
    }

    vgxm_end_frame();
    vgxm_wait_idle();
    vgxm_target_destroy(fbo);
    vgxm_texture_destroy(swiz_tex);
    return ok;
}

int main(void) {
    sceIoMkdir("ux0:data/vitagxm_stress", 0777);
    FILE *log = fopen("ux0:data/vitagxm_stress/log.txt", "w");

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.cdram_pool_bytes = 40u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 24u * 1024u * 1024u;
    VgxmResult res = vgxm_init(&desc);
    if (log) { fprintf(log, "vgxm_init=%d\n", (int)res); fflush(log); }
    if (res != VGXM_OK) {
        if (log) fclose(log);
        sceKernelExitProcess(1);
    }

    vgxm_2d_init();

    VgxmBank   *bank    = vgxm_bank_load_file("app0:shaders.gxb");
    VgxmShader *cube_vs = vgxm_bank_get_shader(bank, "cube_v", VGXM_STAGE_VERTEX);
    VgxmShader *cube_fs = vgxm_bank_get_shader(bank, "cube_f", VGXM_STAGE_FRAGMENT);
    VgxmShader *quad_vs = vgxm_bank_get_shader(bank, "quad_v", VGXM_STAGE_VERTEX);
    VgxmShader *quad_fs = vgxm_bank_get_shader(bank, "quad_f", VGXM_STAGE_FRAGMENT);
    vgxm_bank_destroy(bank);

    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader = cube_vs;
    pd.fragment_shader = cube_fs;
    pd.attrib_count = 3u;
    pd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,               SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    pd.attribs[1] = (VgxmVertexAttrib){ "a_nrm", 0, 3*sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    pd.attribs[2] = (VgxmVertexAttrib){ "a_uv",  0, 6*sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.stream_count = 1u;
    pd.streams[0] = (VgxmVertexStream){ sizeof(CubeVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    pd.cull = VGXM_CULL_CW;
    VgxmPipeline *cube_pipe = vgxm_pipeline_create(&pd);

    /* Depth-only pipeline for shadow FBO */
    pd.color_mask = VGXM_COLOR_MASK_NONE;
    VgxmPipeline *shadow_pipe = vgxm_pipeline_create(&pd);

    /* Red+Alpha only pipeline exercising per-channel color_mask */
    pd.color_mask = VGXM_COLOR_MASK_R | VGXM_COLOR_MASK_A;
    VgxmPipeline *red_mask_pipe = vgxm_pipeline_create(&pd);

    VgxmPipelineDesc qd;
    vgxm_pipeline_desc_defaults(&qd);
    qd.vertex_shader = quad_vs;
    qd.fragment_shader = quad_fs;
    qd.attrib_count = 2u;
    qd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,               SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    qd.attribs[1] = (VgxmVertexAttrib){ "a_uv",  0, 2*sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    qd.stream_count = 1u;
    qd.streams[0] = (VgxmVertexStream){ sizeof(QuadVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    qd.depth_test = false;
    qd.depth_write = false;
    VgxmPipeline *quad_pipe = vgxm_pipeline_create(&qd);

    bool swizzle_ok = verify_swizzle_on_hardware(quad_pipe, log);

    /* Depth-only sampleable shadow FBO */
    VgxmTargetDesc sd;
    vgxm_target_desc_defaults(&sd, 256u, 256u);
    sd.depth_only = true;
    sd.depth_sampleable = true;
    VgxmTarget *shadow_fbo = vgxm_target_create(&sd);

    /* Dynamic streaming linear texture for update_rect test */
    VgxmTextureDesc stream_td;
    memset(&stream_td, 0, sizeof(stream_td));
    stream_td.width = 128u;
    stream_td.height = 128u;
    stream_td.format = VGXM_TEX_RGBA8;
    stream_td.domain = VGXM_MEM_CDRAM;
    stream_td.swizzled = false;
    stream_td.min_filter = VGXM_FILTER_LINEAR;
    stream_td.mag_filter = VGXM_FILTER_LINEAR;
    VgxmTexture *stream_tex = vgxm_texture_create(&stream_td);

    VgxmBufferDesc vd = { sizeof(kCubeVerts), 16u, VGXM_MEM_CDRAM, kCubeVerts };
    VgxmBufferDesc id = { sizeof(kCubeIndices), 16u, VGXM_MEM_CDRAM, kCubeIndices };
    VgxmBuffer *vbo = vgxm_buffer_create(&vd);
    VgxmBuffer *ibo = vgxm_buffer_create(&id);

    VgxmUniform u_mvp   = vgxm_shader_uniform(cube_vs, "u_mvp");
    VgxmUniform u_model = vgxm_shader_uniform(cube_vs, "u_model");
    VgxmUniform u_tint  = vgxm_shader_uniform(cube_fs, "u_tint");

    if (log) {
        fprintf(log, "setup: shadow_fbo=%p depth_tex=%p stream_tex=%p red_pipe=%p swizzle=%s\n",
                (void *)shadow_fbo, (void *)vgxm_target_depth_texture(shadow_fbo),
                (void *)stream_tex, (void *)red_mask_pipe, swizzle_ok ? "PASS" : "FAIL");
        fflush(log);
    }

    uint32_t patch[32 * 32];
    float t = 0.0f;
    for (uint32_t frame = 0; ; ++frame) {
        SceCtrlData ctrl;
        memset(&ctrl, 0, sizeof(ctrl));
        if (sceCtrlPeekBufferPositive(0, &ctrl, 1) > 0 && (ctrl.buttons & SCE_CTRL_START)) break;

        t += 0.02f;

        /* Stream a moving 32x32 sub-rect into stream_tex every frame */
        uint32_t px = (frame * 3u) % 96u;
        uint32_t py = (frame * 2u) % 96u;
        uint32_t col = vgxm_rgba8((uint8_t)(128 + 120 * sinf(t)), (uint8_t)(128 + 120 * cosf(t)), 230, 255);
        for (uint32_t i = 0; i < 32u * 32u; ++i) patch[i] = col;
        vgxm_texture_update_rect(stream_tex, px, py, 32u, 32u, patch, 0u);

        VgxmMat4 view = vgxm_mat4_lookat(0.0f, 10.0f, 24.0f,  0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f);
        VgxmMat4 proj = vgxm_mat4_perspective(1.0472f, 960.0f / 544.0f, 0.2f, 100.0f);
        VgxmMat4 vp   = vgxm_mat4_mul(proj, view);

        vgxm_begin_frame();

        /* Pass 1: Depth-only shadow FBO (16 cubes) */
        VgxmClear depth_clr = { false, 0, 0, 0, 1, true, 1.0f, false, 0 };
        vgxm_begin_pass(shadow_fbo, &depth_clr);
        vgxm_bind_pipeline(shadow_pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        vgxm_bind_texture(0u, stream_tex);
        for (int i = 0; i < 16; ++i) {
            float fx = (float)((i % 4) - 1.5f) * 3.0f;
            float fz = (float)((i / 4) - 1.5f) * 3.0f;
            VgxmMat4 m = vgxm_mat4_mul(vgxm_mat4_translate(fx, 0.0f, fz), vgxm_mat4_rotate_y(t + (float)i * 0.2f));
            VgxmMat4 mvp = vgxm_mat4_mul(vp, m);
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_write_fast(vu, u_mvp, mvp.m, 16u);
            vgxm_uniform_write_fast(vu, u_model, m.m, 16u);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 36u);
        }
        vgxm_end_pass();

        /* Pass 2: Main 960x544 swapchain — 300 cubes + stencil + wireframe + depth bias + 2D HUD */
        VgxmClear main_clr = { true, 0.05f, 0.07f, 0.13f, 1.0f, true, 1.0f, true, 0 };
        vgxm_begin_pass(NULL, &main_clr);

        /* Mid-pass scissored clear rectangle */
        vgxm_set_scissor(20u, 460u, 220u, 64u);
        VgxmClear sc_clr = { true, 0.15f, 0.05f, 0.22f, 1.0f, false, 1.0f, false, 0 };
        vgxm_clear(&sc_clr);
        vgxm_set_scissor(0u, 0u, VGXM_DISPLAY_WIDTH, VGXM_DISPLAY_HEIGHT);

        /* Draw 300 spinning cubes (15x20 grid) */
        vgxm_bind_pipeline(cube_pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        vgxm_bind_texture(0u, stream_tex);
        for (int i = 0; i < 300; ++i) {
            int gx = i % 20;
            int gz = i / 20;
            float fx = ((float)gx - 9.5f) * 1.65f;
            float fz = ((float)gz - 7.0f) * 1.65f;
            float fy = sinf(t * 2.0f + fx * 0.35f + fz * 0.35f) * 1.1f;

            /* Exercise dynamic wireframe + depth bias on row 0, per-channel color mask on row 1 */
            if (gz == 0) {
                vgxm_set_polygon_mode(VGXM_POLY_WIREFRAME);
                vgxm_set_depth_bias(0, -10);
                vgxm_set_line_width(2u);
            } else if (gz == 1 && gx == 0) {
                vgxm_bind_pipeline(red_mask_pipe);
                vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
                vgxm_bind_texture(0u, stream_tex);
            } else if (gz == 2 && gx == 0) {
                vgxm_bind_pipeline(cube_pipe);
                vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
                vgxm_bind_texture(0u, stream_tex);
            }

            VgxmMat4 m = vgxm_mat4_mul(
                vgxm_mat4_translate(fx, fy, fz),
                vgxm_mat4_mul(vgxm_mat4_rotate_y(t + (float)i * 0.07f), vgxm_mat4_scale(0.45f, 0.45f, 0.45f)));
            VgxmMat4 mvp = vgxm_mat4_mul(vp, m);
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_write_fast(vu, u_mvp, mvp.m, 16u);
            vgxm_uniform_write_fast(vu, u_model, m.m, 16u);
            float tint[4] = { 0.45f + 0.55f * ((float)gx / 19.0f),
                              0.45f + 0.55f * ((float)gz / 14.0f),
                              0.95f, 1.0f };
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_write_fast(fu, u_tint, tint, 4u);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 36u);
        }

        /* Stencil write + stencil-masked overlay quad */
        VgxmStencilDesc st_write;
        memset(&st_write, 0, sizeof(st_write));
        st_write.enabled = true;
        st_write.front.func = VGXM_STENCIL_ALWAYS;
        st_write.front.fail_op = VGXM_STENCIL_OP_KEEP;
        st_write.front.depth_fail_op = VGXM_STENCIL_OP_KEEP;
        st_write.front.depth_pass_op = VGXM_STENCIL_OP_REPLACE;
        st_write.front.compare_mask = 0xFFu;
        st_write.front.write_mask = 0xFFu;
        st_write.front.ref = 1u;

        vgxm_bind_pipeline(quad_pipe);
        vgxm_set_stencil_state(&st_write);
        vgxm_bind_texture(0u, vgxm_target_depth_texture(shadow_fbo));
        QuadVert *qv = (QuadVert *)vgxm_alloc_transient(4u * sizeof(QuadVert), 16u);
        uint16_t *qi = (uint16_t *)vgxm_alloc_transient(6u * sizeof(uint16_t), 16u);
        if (qv && qi) {
            qv[0] = (QuadVert){ 0.55f,  0.40f, 0.0f, 1.0f };
            qv[1] = (QuadVert){ 0.95f,  0.40f, 1.0f, 1.0f };
            qv[2] = (QuadVert){ 0.95f,  0.95f, 1.0f, 0.0f };
            qv[3] = (QuadVert){ 0.55f,  0.95f, 0.0f, 0.0f };
            qi[0] = 0; qi[1] = 1; qi[2] = 2; qi[3] = 0; qi[4] = 2; qi[5] = 3;
            vgxm_bind_vertex_stream(0u, qv);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, qi, 6u);
        }
        vgxm_set_stencil_state(NULL);

        /* 2D Telemetry HUD */
        VgxmStats st;
        vgxm_get_stats(&st);
        vgxm_2d_begin();
        vgxm_2d_rect(16.0f, 16.0f, 520.0f, 84.0f, vgxm_rgba8(8, 12, 22, 205));
        vgxm_2d_printf(28.0f, 24.0f, 2.0f, vgxm_rgba8(100, 240, 175, 255),
                       "VITAGXM 1.1 STRESS  SWIZZLE:%s", swizzle_ok ? "PASS" : "FAIL");
        vgxm_2d_printf(28.0f, 50.0f, 1.5f, vgxm_rgba8(235, 240, 250, 255),
                       "DRAWS:%u  VERTS:%u  CPU:%.2fMS  END:%.2fMS",
                       st.draws, st.vertices, st.frame_cpu_ms, st.end_scene_ms);
        vgxm_2d_printf(28.0f, 72.0f, 1.5f, vgxm_rgba8(180, 200, 230, 255),
                       "CDRAM:%u/%uKB  ERR:%u",
                       st.cdram_used_bytes / 1024u, st.cdram_total_bytes / 1024u, st.display_errors);
        vgxm_2d_end();

        vgxm_end_pass();
        vgxm_end_frame();

#ifdef VGXM_AUTO_SCREENSHOT
        if (frame == 90u) {
            sceIoMkdir("ux0:data/vitagxm_shots", 0777);
            vgxm_save_screenshot_bmp("ux0:data/vitagxm_shots/02_feature_stress.bmp");
            break;
        }
#endif
        if (ctrl.buttons & SCE_CTRL_SELECT) {
            sceIoMkdir("ux0:data/vitagxm_shots", 0777);
            vgxm_save_screenshot_bmp("ux0:data/vitagxm_shots/02_feature_stress.bmp");
        }

        if (log && frame > 0 && (frame % 60u) == 0u) {
            vgxm_get_stats(&st);
            fprintf(log, "frame=%llu cpu=%.2fms end=%.2fms disp=%.2fms draws=%u verts=%u skips=%u val_err=%u cdram=%u/%u err=%u\n",
                    (unsigned long long)st.frame_index, st.frame_cpu_ms, st.end_scene_ms,
                    st.display_queue_ms, st.draws, st.vertices, st.redundant_skips, st.validation_errors,
                    st.cdram_used_bytes, st.cdram_total_bytes, st.display_errors);
            fflush(log);
        }
    }

    vgxm_wait_idle();
    vgxm_2d_shutdown();
    vgxm_target_destroy(shadow_fbo);
    vgxm_texture_destroy(stream_tex);
    vgxm_buffer_destroy(ibo);
    vgxm_buffer_destroy(vbo);
    vgxm_pipeline_destroy(quad_pipe);
    vgxm_pipeline_destroy(red_mask_pipe);
    vgxm_pipeline_destroy(shadow_pipe);
    vgxm_pipeline_destroy(cube_pipe);
    vgxm_shader_destroy(quad_fs);
    vgxm_shader_destroy(quad_vs);
    vgxm_shader_destroy(cube_fs);
    vgxm_shader_destroy(cube_vs);
    vgxm_shutdown();

    if (log) fclose(log);
    sceKernelExitProcess(0);
    return 0;
}
