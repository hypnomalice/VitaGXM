/* SPDX-License-Identifier: MIT */
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>
#include <vitagxm/vitagxm_math.h>

#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>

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
    /* +Z */
    { -1, -1,  1,   0,  0,  1,  0, 1 }, {  1, -1,  1,   0,  0,  1,  1, 1 },
    {  1,  1,  1,   0,  0,  1,  1, 0 }, { -1,  1,  1,   0,  0,  1,  0, 0 },
    /* -Z */
    {  1, -1, -1,   0,  0, -1,  0, 1 }, { -1, -1, -1,   0,  0, -1,  1, 1 },
    { -1,  1, -1,   0,  0, -1,  1, 0 }, {  1,  1, -1,   0,  0, -1,  0, 0 },
    /* +X */
    {  1, -1,  1,   1,  0,  0,  0, 1 }, {  1, -1, -1,   1,  0,  0,  1, 1 },
    {  1,  1, -1,   1,  0,  0,  1, 0 }, {  1,  1,  1,   1,  0,  0,  0, 0 },
    /* -X */
    { -1, -1, -1,  -1,  0,  0,  0, 1 }, { -1, -1,  1,  -1,  0,  0,  1, 1 },
    { -1,  1,  1,  -1,  0,  0,  1, 0 }, { -1,  1, -1,  -1,  0,  0,  0, 0 },
    /* +Y */
    { -1,  1,  1,   0,  1,  0,  0, 1 }, {  1,  1,  1,   0,  1,  0,  1, 1 },
    {  1,  1, -1,   0,  1,  0,  1, 0 }, { -1,  1, -1,   0,  1,  0,  0, 0 },
    /* -Y */
    { -1, -1, -1,   0, -1,  0,  0, 1 }, {  1, -1, -1,   0, -1,  0,  1, 1 },
    {  1, -1,  1,   0, -1,  0,  1, 0 }, { -1, -1,  1,   0, -1,  0,  0, 0 },
};

static const uint16_t kCubeIndices[36] = {
     0,  1,  2,   0,  2,  3,
     4,  5,  6,   4,  6,  7,
     8,  9, 10,   8, 10, 11,
    12, 13, 14,  12, 14, 15,
    16, 17, 18,  16, 18, 19,
    20, 21, 22,  20, 22, 23,
};

static VgxmTexture *create_checker_texture(void) {
    const uint32_t sz = 128u;
    uint32_t *pix = (uint32_t *)malloc((size_t)sz * sz * sizeof(uint32_t));
    if (!pix) return NULL;
    for (uint32_t y = 0; y < sz; ++y) {
        for (uint32_t x = 0; x < sz; ++x) {
            bool dark = (((x >> 4) ^ (y >> 4)) & 1u) != 0u;
            uint32_t r = dark ? 40u  : 235u;
            uint32_t g = dark ? 155u : 245u;
            uint32_t b = dark ? 235u : 255u;
            pix[y * sz + x] = 0xFF000000u | (b << 16) | (g << 8) | r;
        }
    }

    VgxmTextureDesc td;
    memset(&td, 0, sizeof(td));
    td.width = sz;
    td.height = sz;
    td.format = VGXM_TEX_RGBA8;
    td.domain = VGXM_MEM_CDRAM;
    td.swizzled = true; /* Auto Morton-swizzled on CPU upload */
    td.min_filter = VGXM_FILTER_LINEAR;
    td.mag_filter = VGXM_FILTER_LINEAR;
    td.wrap_u = VGXM_WRAP_REPEAT;
    td.wrap_v = VGXM_WRAP_REPEAT;
    td.initial_data = pix;

    VgxmTexture *tex = vgxm_texture_create(&td);
    free(pix);
    return tex;
}

int main(void) {
    sceIoMkdir("ux0:data/vitagxm_demo", 0777);
    FILE *log = fopen("ux0:data/vitagxm_demo/log.txt", "w");

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.cdram_pool_bytes = 32u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 16u * 1024u * 1024u;

    VgxmResult res = vgxm_init(&desc);
    if (log) { fprintf(log, "vgxm_init=%d (pure-MIT)\n", (int)res); fflush(log); }
    if (res != VGXM_OK) {
        if (log) fclose(log);
        sceKernelExitProcess(1);
    }

    vgxm_2d_init();

    /* Optional built-in 3D spinning VitaGXM splash (press any face button or START to skip) */
    {
        VgxmIntroDesc idesc;
        vgxm_intro_desc_defaults(&idesc);
#ifdef VGXM_CAPTURE_INTRO
        sceIoMkdir("ux0:data/vitagxm_shots", 0777);
        idesc.capture_bmp_path = "ux0:data/vitagxm_shots/00_intro_splash.bmp";
#endif
        vgxm_play_intro(&idesc);
#ifdef VGXM_CAPTURE_INTRO
        vgxm_wait_idle();
        vgxm_2d_shutdown();
        vgxm_shutdown();
        if (log) fclose(log);
        sceKernelExitProcess(0);
#endif
    }

    /* Load precompiled pure-MIT shader bank packed via vitagxm_pack_shaders() */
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
    pd.depth_test = true;
    pd.depth_write = true;
    pd.cull = VGXM_CULL_CW;
    VgxmPipeline *cube_pipe = vgxm_pipeline_create(&pd);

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

    const SceGxmProgramParameter *u_mvp   = vgxm_shader_param(cube_vs, "u_mvp");
    const SceGxmProgramParameter *u_model = vgxm_shader_param(cube_vs, "u_model");
    const SceGxmProgramParameter *u_tint  = vgxm_shader_param(cube_fs, "u_tint");

    VgxmBufferDesc vd = { sizeof(kCubeVerts), 16u, VGXM_MEM_CDRAM, kCubeVerts };
    VgxmBufferDesc id = { sizeof(kCubeIndices), 16u, VGXM_MEM_CDRAM, kCubeIndices };
    VgxmBuffer *vbo = vgxm_buffer_create(&vd);
    VgxmBuffer *ibo = vgxm_buffer_create(&id);
    VgxmTexture *tex = create_checker_texture();

    VgxmTargetDesc td;
    vgxm_target_desc_defaults(&td, 320u, 184u);
    VgxmTarget *fbo = vgxm_target_create(&td);

    if (log) {
        fprintf(log, "resources: cube_pipe=%p quad_pipe=%p vbo=%p ibo=%p tex=%p fbo=%p\n",
                (void *)cube_pipe, (void *)quad_pipe, (void *)vbo, (void *)ibo, (void *)tex, (void *)fbo);
        fflush(log);
    }

    float angle = 0.0f;
    for (uint32_t frame = 0; ; ++frame) {
        SceCtrlData ctrl;
        memset(&ctrl, 0, sizeof(ctrl));
        if (sceCtrlPeekBufferPositive(0, &ctrl, 1) > 0 && (ctrl.buttons & SCE_CTRL_START)) {
            break;
        }

        angle += 0.025f;
        VgxmMat4 view  = vgxm_mat4_lookat(0.0f, 1.3f, 4.2f,  0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f);
        VgxmMat4 proj  = vgxm_mat4_perspective(1.0472f, 960.0f / 544.0f, 0.1f, 50.0f);
        VgxmMat4 model = vgxm_mat4_mul(vgxm_mat4_rotate_y(angle), vgxm_mat4_rotate_x(angle * 0.6f));
        VgxmMat4 mvp   = vgxm_mat4_mul(proj, vgxm_mat4_mul(view, model));

        vgxm_begin_frame();

        /* Pass 1: Offscreen 320x184 FBO */
        VgxmClear fbo_clear = { true, 0.08f, 0.05f, 0.16f, 1.0f, true, 1.0f, false, 0 };
        vgxm_begin_pass(fbo, &fbo_clear);
        vgxm_bind_pipeline(cube_pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        vgxm_bind_texture(0u, tex);
        {
            VgxmMat4 fbo_model = vgxm_mat4_mul(vgxm_mat4_rotate_y(-angle * 1.4f), vgxm_mat4_rotate_z(angle * 0.5f));
            VgxmMat4 fbo_mvp   = vgxm_mat4_mul(proj, vgxm_mat4_mul(view, fbo_model));
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_set_floats(vu, u_mvp, fbo_mvp.m, 16u);
            vgxm_uniform_set_floats(vu, u_model, fbo_model.m, 16u);
            float tint[4] = { 1.0f, 0.55f, 0.85f, 1.0f };
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_set_floats(fu, u_tint, tint, 4u);
        }
        vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 36u);
        vgxm_end_pass();

        /* Pass 2: Native 960x544 swapchain + PiP FBO + 2D HUD overlay */
        VgxmClear main_clear = { true, 0.07f, 0.10f, 0.18f, 1.0f, true, 1.0f, false, 0 };
        vgxm_begin_pass(NULL, &main_clear);
        vgxm_bind_pipeline(cube_pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        vgxm_bind_texture(0u, tex);
        {
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_set_floats(vu, u_mvp, mvp.m, 16u);
            vgxm_uniform_set_floats(vu, u_model, model.m, 16u);
            float tint[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_set_floats(fu, u_tint, tint, 4u);
        }
        vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 36u);

        QuadVert *qv = (QuadVert *)vgxm_alloc_transient(4u * sizeof(QuadVert), 16u);
        uint16_t *qi = (uint16_t *)vgxm_alloc_transient(6u * sizeof(uint16_t), 16u);
        if (qv && qi) {
            qv[0] = (QuadVert){ 0.35f,  0.35f, 0.0f, 1.0f };
            qv[1] = (QuadVert){ 0.95f,  0.35f, 1.0f, 1.0f };
            qv[2] = (QuadVert){ 0.95f,  0.95f, 1.0f, 0.0f };
            qv[3] = (QuadVert){ 0.35f,  0.95f, 0.0f, 0.0f };
            qi[0] = 0; qi[1] = 1; qi[2] = 2;
            qi[3] = 0; qi[4] = 2; qi[5] = 3;
            vgxm_bind_pipeline(quad_pipe);
            vgxm_bind_vertex_stream(0u, qv);
            vgxm_bind_texture(0u, vgxm_target_texture(fbo));
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, qi, 6u);
        }

        VgxmStats st;
        vgxm_get_stats(&st);
        vgxm_2d_begin();
        vgxm_2d_rect(16.0f, 16.0f, 430.0f, 64.0f, vgxm_rgba8(10, 14, 24, 195));
        vgxm_2d_printf(28.0f, 26.0f, 2.0f, vgxm_rgba8(120, 225, 255, 255), "VITAGXM 1.1 (PURE MIT)");
        vgxm_2d_printf(28.0f, 52.0f, 1.5f, vgxm_rgba8(230, 235, 245, 255),
                       "FRAME %llu  CPU %.2fMS  CDRAM %uKB",
                       (unsigned long long)st.frame_index, st.frame_cpu_ms, st.cdram_used_bytes / 1024u);
        vgxm_2d_end();

        vgxm_end_pass();
        vgxm_end_frame();

#ifdef VGXM_AUTO_SCREENSHOT
        if (frame == 90u) {
            sceIoMkdir("ux0:data/vitagxm_shots", 0777);
            vgxm_save_screenshot_bmp("ux0:data/vitagxm_shots/01_textured_cube.bmp");
            break;
        }
#endif
        if (ctrl.buttons & SCE_CTRL_SELECT) {
            sceIoMkdir("ux0:data/vitagxm_shots", 0777);
            vgxm_save_screenshot_bmp("ux0:data/vitagxm_shots/01_textured_cube.bmp");
        }

        if (log && frame > 0 && (frame % 60u) == 0u) {
            vgxm_get_stats(&st);
            fprintf(log, "frame=%llu cpu=%.2fms end=%.2fms disp=%.2fms draws=%u verts=%u cdram=%u/%u err=%u\n",
                    (unsigned long long)st.frame_index, st.frame_cpu_ms, st.end_scene_ms,
                    st.display_queue_ms, st.draws, st.vertices,
                    st.cdram_used_bytes, st.cdram_total_bytes, st.display_errors);
            fflush(log);
        }
    }

    vgxm_wait_idle();
    vgxm_2d_shutdown();
    vgxm_target_destroy(fbo);
    vgxm_texture_destroy(tex);
    vgxm_buffer_destroy(ibo);
    vgxm_buffer_destroy(vbo);
    vgxm_pipeline_destroy(quad_pipe);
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
