/* SPDX-License-Identifier: MIT */
#include <vitagxm/vitagxm.h>
#include "bench_common.h"

#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    bench_lock_clocks();
    sceIoMkdir("ux0:data/vitagxm_bench", 0777);

    uint64_t t_boot0 = sceKernelGetProcessTimeWide();

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.cdram_pool_bytes = 32u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 16u * 1024u * 1024u;
    desc.vsync = false; /* Uncapped throughput measurement */
    if (vgxm_init(&desc) != VGXM_OK) sceKernelExitProcess(1);

    VgxmBank   *bank    = vgxm_bank_load_file("app0:shaders.gxb");
    VgxmShader *cube_vs = vgxm_bank_get_shader(bank, "cube_v", VGXM_STAGE_VERTEX);
    VgxmShader *cube_fs = vgxm_bank_get_shader(bank, "cube_f", VGXM_STAGE_FRAGMENT);
    vgxm_bank_destroy(bank);

    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader = cube_vs;
    pd.fragment_shader = cube_fs;
    pd.attrib_count = 3u;
    pd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,                 SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    pd.attribs[1] = (VgxmVertexAttrib){ "a_nrm", 0, 3u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    pd.attribs[2] = (VgxmVertexAttrib){ "a_uv",  0, 6u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.stream_count = 1u;
    pd.streams[0] = (VgxmVertexStream){ sizeof(BenchVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    pd.depth_test = true;
    pd.depth_write = true;
    pd.cull = VGXM_CULL_CW;
    VgxmPipeline *pipe = vgxm_pipeline_create(&pd);

    VgxmUniform u_mvp   = vgxm_shader_uniform(cube_vs, "u_mvp");
    VgxmUniform u_model = vgxm_shader_uniform(cube_vs, "u_model");
    VgxmUniform u_tint  = vgxm_shader_uniform(cube_fs, "u_tint");

    VgxmBufferDesc vd = { sizeof(kBenchCubeVerts), 16u, VGXM_MEM_CDRAM, kBenchCubeVerts };
    VgxmBufferDesc id = { sizeof(kBenchCubeIndices), 16u, VGXM_MEM_CDRAM, kBenchCubeIndices };
    VgxmBuffer *vbo = vgxm_buffer_create(&vd);
    VgxmBuffer *ibo = vgxm_buffer_create(&id);

    uint32_t *pix = bench_make_checker_128();
    VgxmTextureDesc td;
    memset(&td, 0, sizeof(td));
    td.width = 128u; td.height = 128u;
    td.format = VGXM_TEX_RGBA8;
    td.domain = VGXM_MEM_CDRAM;
    td.swizzled = true;
    td.min_filter = VGXM_FILTER_LINEAR;
    td.mag_filter = VGXM_FILTER_LINEAR;
    td.wrap_u = VGXM_WRAP_REPEAT;
    td.wrap_v = VGXM_WRAP_REPEAT;
    td.initial_data = pix;
    VgxmTexture *tex = vgxm_texture_create(&td);
    free(pix);

    VgxmTargetDesc fd;
    vgxm_target_desc_defaults(&fd, 320u, 184u);
    VgxmTarget *fbo = vgxm_target_create(&fd);

    static BenchCubePos grid[BENCH_MAIN_DRAWS];
    bench_init_grid(grid);

    VgxmMat4 view = vgxm_mat4_lookat(0.0f, 18.0f, 34.0f,  0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f);
    VgxmMat4 proj = vgxm_mat4_perspective(1.0472f, 960.0f / 544.0f, 0.2f, 120.0f);
    VgxmMat4 vp   = vgxm_mat4_mul(proj, view);
    VgxmMat4 scale_m = vgxm_mat4_scale(0.38f, 0.38f, 0.38f);

    double cold_boot_ms = 0.0;
    double sum_submit_us = 0.0;
    double sum_frame_us  = 0.0;
    uint32_t measured = 0u;
    float t = 0.0f;

    for (uint32_t frame = 0; frame < BENCH_TOTAL_FRAMES; ++frame) {
        t += 0.02f;
        uint64_t f0 = sceKernelGetProcessTimeWide();

        vgxm_begin_frame();

        /* Pass 1: 32 cubes into 320x184 offscreen FBO */
        VgxmClear fbo_clr = { true, 0.06f, 0.04f, 0.12f, 1.0f, true, 1.0f, false, 0 };
        vgxm_begin_pass(fbo, &fbo_clr);
        vgxm_bind_pipeline(pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        vgxm_bind_texture(0u, tex);
        for (uint32_t i = 0; i < BENCH_FBO_DRAWS; ++i) {
            VgxmMat4 m = vgxm_mat4_mul(
                vgxm_mat4_translate(grid[i].x * 0.4f, 0.0f, grid[i].z * 0.4f),
                vgxm_mat4_mul(vgxm_mat4_rotate_y(t + (float)i * 0.1f), scale_m));
            VgxmMat4 mvp = vgxm_mat4_mul(vp, m);
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_write_fast(vu, u_mvp, mvp.m, 16u);
            vgxm_uniform_write_fast(vu, u_model, m.m, 16u);
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_write_fast(fu, u_tint, grid[i].tint, 4u);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 36u);
        }
        vgxm_end_pass();

        /* Pass 2: 1,000 cubes on main 960x544 swapchain */
        VgxmClear main_clr = { true, 0.05f, 0.08f, 0.14f, 1.0f, true, 1.0f, false, 0 };
        vgxm_begin_pass(NULL, &main_clr);
        vgxm_bind_pipeline(pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        vgxm_bind_texture(0u, tex);
        VgxmMat4 rot = vgxm_mat4_mul(vgxm_mat4_rotate_y(t), scale_m);
        for (uint32_t i = 0; i < BENCH_MAIN_DRAWS; ++i) {
            VgxmMat4 m = rot;
            m.m[12] = grid[i].x;
            m.m[13] = 0.0f;
            m.m[14] = grid[i].z;
            VgxmMat4 mvp = vgxm_mat4_mul(vp, m);
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_write_fast(vu, u_mvp, mvp.m, 16u);
            vgxm_uniform_write_fast(vu, u_model, m.m, 16u);
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_write_fast(fu, u_tint, grid[i].tint, 4u);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 36u);
        }
        uint64_t f_sub = sceKernelGetProcessTimeWide();
        vgxm_end_pass();
        vgxm_end_frame();
        uint64_t f1 = sceKernelGetProcessTimeWide();

        if (frame == 0u) {
            cold_boot_ms = (double)(f1 - t_boot0) * 0.001;
        }
        if (frame >= BENCH_WARMUP_FRAMES) {
            sum_submit_us += (double)(f_sub - f0);
            sum_frame_us  += (double)(f1 - f0);
            measured++;
        }
    }

    vgxm_wait_idle();
    VgxmStats st;
    vgxm_get_stats(&st);
    struct mallinfo mi = mallinfo();

    double avg_frame_ms  = (sum_frame_us  / (double)measured) * 0.001;
    double avg_submit_ms = (sum_submit_us / (double)measured) * 0.001;
    double fps = (avg_frame_ms > 0.0) ? (1000.0 / avg_frame_ms) : 0.0;
    double us_per_draw = (avg_submit_ms * 1000.0) / (double)BENCH_TOTAL_DRAWS;

    FILE *out = fopen("ux0:data/vitagxm_bench/vitagxm.txt", "w");
    if (out) {
        fprintf(out, "backend=VitaGXM\n");
        fprintf(out, "draws_per_frame=%u\n", (unsigned)BENCH_TOTAL_DRAWS);
        fprintf(out, "cold_boot_ms=%.2f\n", cold_boot_ms);
        fprintf(out, "avg_frame_ms=%.3f\n", avg_frame_ms);
        fprintf(out, "avg_submit_ms=%.3f\n", avg_submit_ms);
        fprintf(out, "us_per_draw=%.3f\n", us_per_draw);
        fprintf(out, "uncapped_fps=%.2f\n", fps);
        fprintf(out, "heap_uord_kb=%u\n", (unsigned)(mi.uordblks / 1024u));
        fprintf(out, "cdram_used_kb=%u\n", (unsigned)(st.cdram_used_bytes / 1024u));
        fprintf(out, "display_errors=%u\n", (unsigned)st.display_errors);
        fclose(out);
    }

    vgxm_target_destroy(fbo);
    vgxm_texture_destroy(tex);
    vgxm_buffer_destroy(ibo);
    vgxm_buffer_destroy(vbo);
    vgxm_pipeline_destroy(pipe);
    vgxm_shader_destroy(cube_fs);
    vgxm_shader_destroy(cube_vs);
    vgxm_shutdown();
    sceKernelExitProcess(0);
    return 0;
}
