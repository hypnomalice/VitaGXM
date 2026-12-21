/* SPDX-License-Identifier: MIT */
#include <vitaGL.h>
#include "bench_common.h"

#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <malloc.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Identical Cg shaders as examples/01_textured_cube/shaders/cube_{v,f}.cg */
static const char *kCubeVertCg =
    "void main(\n"
    "    float3 a_pos,\n"
    "    float3 a_nrm,\n"
    "    float2 a_uv,\n"
    "    uniform float4x4 u_mvp,\n"
    "    uniform float4x4 u_model,\n"
    "    out float4 o_pos : POSITION,\n"
    "    out float3 o_nrm : TEXCOORD0,\n"
    "    out float2 o_uv  : TEXCOORD1\n"
    ") {\n"
    "    o_pos = mul(float4(a_pos, 1.0f), u_mvp);\n"
    "    o_nrm = mul(float4(a_nrm, 0.0f), u_model).xyz;\n"
    "    o_uv  = a_uv;\n"
    "}\n";

static const char *kCubeFragCg =
    "float4 main(\n"
    "    float3 v_nrm : TEXCOORD0,\n"
    "    float2 v_uv  : TEXCOORD1,\n"
    "    uniform sampler2D u_tex : TEXUNIT0,\n"
    "    uniform float4 u_tint\n"
    ") : COLOR {\n"
    "    float3 n = normalize(v_nrm);\n"
    "    float3 l = normalize(float3(0.45f, 0.8f, 0.6f));\n"
    "    float ndl = max(dot(n, l), 0.0f);\n"
    "    float light = 0.28f + 0.72f * ndl;\n"
    "    float4 tex = tex2D(u_tex, v_uv);\n"
    "    return float4(tex.rgb * u_tint.rgb * light, tex.a * u_tint.a);\n"
    "}\n";

static GLuint compile_cg(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    GLint len = (GLint)strlen(src);
    glShaderSource(s, 1, &src, &len);
    glCompileShader(s);
    return s;
}

int main(void) {
    bench_lock_clocks();
    sceIoMkdir("ux0:data/vitagxm_bench", 0777);

    uint64_t t_boot0 = sceKernelGetProcessTimeWide();

    vglInitWithCustomSizes(
        0x200000,
        960, 544,
        16 * 1024 * 1024,
        32 * 1024 * 1024,
        0, 0,
        SCE_GXM_MULTISAMPLE_NONE);
    vglWaitVblankStart(GL_FALSE);

    GLuint vs = compile_cg(GL_CG_VERTEX_SHADER_EXT, kCubeVertCg);
    GLuint fs = compile_cg(GL_CG_FRAGMENT_SHADER_EXT, kCubeFragCg);
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "a_pos");
    glBindAttribLocation(prog, 1, "a_nrm");
    glBindAttribLocation(prog, 2, "a_uv");
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint u_mvp   = glGetUniformLocation(prog, "u_mvp");
    GLint u_model = glGetUniformLocation(prog, "u_model");
    GLint u_tint  = glGetUniformLocation(prog, "u_tint");

    GLuint vbo = 0, ibo = 0;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kBenchCubeVerts), kBenchCubeVerts, GL_STATIC_DRAW);

    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kBenchCubeIndices), kBenchCubeIndices, GL_STATIC_DRAW);

    uint32_t *pix = bench_make_checker_128();
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 128, 128, 0, GL_RGBA, GL_UNSIGNED_BYTE, pix);
    free(pix);

    GLuint fbo_tex = 0, fbo_depth = 0, fbo = 0;
    glGenTextures(1, &fbo_tex);
    glBindTexture(GL_TEXTURE_2D, fbo_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 320, 184, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    glGenRenderbuffers(1, &fbo_depth);
    glBindRenderbuffer(GL_RENDERBUFFER, fbo_depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 320, 184);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, fbo_depth);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    static BenchCubePos grid[BENCH_MAIN_DRAWS];
    bench_init_grid(grid);

    VgxmMat4 view = vgxm_mat4_lookat(0.0f, 18.0f, 34.0f,  0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f);
    VgxmMat4 proj = vgxm_mat4_perspective(1.0472f, 960.0f / 544.0f, 0.2f, 120.0f);
    VgxmMat4 vp   = vgxm_mat4_mul(proj, view);
    VgxmMat4 scale_m = vgxm_mat4_scale(0.38f, 0.38f, 0.38f);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);

    glUseProgram(prog);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(BenchVert), (const void *)offsetof(BenchVert, px));
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(BenchVert), (const void *)offsetof(BenchVert, nx));
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(BenchVert), (const void *)offsetof(BenchVert, u));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);

    double cold_boot_ms = 0.0;
    double sum_submit_us = 0.0;
    double sum_frame_us  = 0.0;
    uint32_t measured = 0u;
    float t = 0.0f;

    for (uint32_t frame = 0; frame < BENCH_TOTAL_FRAMES; ++frame) {
        t += 0.02f;
        uint64_t f0 = sceKernelGetProcessTimeWide();

        /* Pass 1: 32 cubes into 320x184 offscreen FBO */
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, 320, 184);
        glClearColor(0.06f, 0.04f, 0.12f, 1.0f);
        glClearDepthf(1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        for (uint32_t i = 0; i < BENCH_FBO_DRAWS; ++i) {
            VgxmMat4 m = vgxm_mat4_mul(
                vgxm_mat4_translate(grid[i].x * 0.4f, 0.0f, grid[i].z * 0.4f),
                vgxm_mat4_mul(vgxm_mat4_rotate_y(t + (float)i * 0.1f), scale_m));
            VgxmMat4 mvp = vgxm_mat4_mul(vp, m);
            glUniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp.m);
            glUniformMatrix4fv(u_model, 1, GL_FALSE, m.m);
            glUniform4fv(u_tint, 1, grid[i].tint);
            glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, (const void *)0);
        }

        /* Pass 2: 1,000 cubes on main 960x544 swapchain */
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, 960, 544);
        glClearColor(0.05f, 0.08f, 0.14f, 1.0f);
        glClearDepthf(1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        VgxmMat4 rot = vgxm_mat4_mul(vgxm_mat4_rotate_y(t), scale_m);
        for (uint32_t i = 0; i < BENCH_MAIN_DRAWS; ++i) {
            VgxmMat4 m = rot;
            m.m[12] = grid[i].x;
            m.m[13] = 0.0f;
            m.m[14] = grid[i].z;
            VgxmMat4 mvp = vgxm_mat4_mul(vp, m);
            glUniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp.m);
            glUniformMatrix4fv(u_model, 1, GL_FALSE, m.m);
            glUniform4fv(u_tint, 1, grid[i].tint);
            glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, (const void *)0);
        }
        uint64_t f_sub = sceKernelGetProcessTimeWide();
        vglSwapBuffers(GL_FALSE);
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

    glFinish();
    struct mallinfo mi = mallinfo();

    double avg_frame_ms  = (sum_frame_us  / (double)measured) * 0.001;
    double avg_submit_ms = (sum_submit_us / (double)measured) * 0.001;
    double fps = (avg_frame_ms > 0.0) ? (1000.0 / avg_frame_ms) : 0.0;
    double us_per_draw = (avg_submit_ms * 1000.0) / (double)BENCH_TOTAL_DRAWS;

    FILE *out = fopen("ux0:data/vitagxm_bench/vitagl.txt", "w");
    if (out) {
        fprintf(out, "backend=vitaGL\n");
        fprintf(out, "draws_per_frame=%u\n", (unsigned)BENCH_TOTAL_DRAWS);
        fprintf(out, "cold_boot_ms=%.2f\n", cold_boot_ms);
        fprintf(out, "avg_frame_ms=%.3f\n", avg_frame_ms);
        fprintf(out, "avg_submit_ms=%.3f\n", avg_submit_ms);
        fprintf(out, "us_per_draw=%.3f\n", us_per_draw);
        fprintf(out, "uncapped_fps=%.2f\n", fps);
        fprintf(out, "heap_uord_kb=%u\n", (unsigned)(mi.uordblks / 1024u));
        fclose(out);
    }

    sceKernelExitProcess(0);
    return 0;
}
