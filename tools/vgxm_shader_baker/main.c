/* SPDX-License-Identifier: MIT */
/*
 * VitaGXM On-Device Cg -> GXP Shader Baker (VGXMB0002)
 *
 * Scans `ux0:data/vgxm_baker/in/` for `.cg` shader files, compiles them on-device via
 * VitaGXM's optional vitaShaRK backend, validates every program against SceGxm, and
 * writes `.gxp` binaries into `ux0:data/vgxm_baker/out/` + a report in `log.txt`.
 *
 * Naming convention for automatic stage detection (case-insensitive):
 *   Vertex shaders:   *_v.cg, *_vs.cg, *_vert.cg, *.vert.cg
 *   Fragment shaders: *_f.cg, *_fs.cg, *_frag.cg, *.frag.cg
 */
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>

#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BAKER_ROOT "ux0:data/vgxm_baker"
#define BAKER_IN   "ux0:data/vgxm_baker/in"
#define BAKER_OUT  "ux0:data/vgxm_baker/out"
#define BAKER_LOG  "ux0:data/vgxm_baker/log.txt"

static bool ends_with_ci(const char *str, const char *suffix) {
    size_t sl = strlen(str);
    size_t fl = strlen(suffix);
    if (sl < fl) return false;
    const char *p = str + (sl - fl);
    for (size_t i = 0; i < fl; ++i) {
        if (tolower((unsigned char)p[i]) != tolower((unsigned char)suffix[i])) return false;
    }
    return true;
}

static bool detect_stage(const char *filename, VgxmShaderStage *out_stage) {
    if (ends_with_ci(filename, "_v.cg") || ends_with_ci(filename, "_vs.cg") ||
        ends_with_ci(filename, "_vert.cg") || ends_with_ci(filename, ".vert.cg")) {
        *out_stage = VGXM_STAGE_VERTEX;
        return true;
    }
    if (ends_with_ci(filename, "_f.cg") || ends_with_ci(filename, "_fs.cg") ||
        ends_with_ci(filename, "_frag.cg") || ends_with_ci(filename, ".frag.cg")) {
        *out_stage = VGXM_STAGE_FRAGMENT;
        return true;
    }
    return false;
}

static char *read_text_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)sz + 1u);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[got] = '\0';
    if (out_len) *out_len = got;
    return buf;
}

int main(void) {
    sceIoMkdir(BAKER_ROOT, 0777);
    sceIoMkdir(BAKER_IN, 0777);
    sceIoMkdir(BAKER_OUT, 0777);

    FILE *log = fopen(BAKER_LOG, "w");

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.enable_runtime_cg = true;
    desc.cdram_pool_bytes = 16u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 16u * 1024u * 1024u;

    VgxmResult rc = vgxm_init(&desc);
    if (rc != VGXM_OK) {
        if (log) { fprintf(log, "vgxm_init failed: %d\n", (int)rc); fclose(log); }
        sceKernelExitProcess(1);
    }
    vgxm_2d_init();

    uint32_t ok_count = 0u, fail_count = 0u, skipped_count = 0u;
    char lines[20][96];
    uint32_t line_count = 0u;

    SceUID dir = sceIoDopen(BAKER_IN);
    if (dir >= 0) {
        SceIoDirent ent;
        memset(&ent, 0, sizeof(ent));
        while (sceIoDread(dir, &ent) > 0) {
            if (!ends_with_ci(ent.d_name, ".cg")) continue;

            VgxmShaderStage stage = VGXM_STAGE_VERTEX;
            if (!detect_stage(ent.d_name, &stage)) {
                skipped_count++;
                if (log) fprintf(log, "SKIP %s (use *_v.cg / *_f.cg suffix)\n", ent.d_name);
                continue;
            }

            char in_path[320], out_path[320], stem[128];
            snprintf(in_path, sizeof(in_path), "%s/%s", BAKER_IN, ent.d_name);
            strncpy(stem, ent.d_name, sizeof(stem) - 1u);
            stem[sizeof(stem) - 1u] = '\0';
            size_t sl = strlen(stem);
            if (sl >= 3u) stem[sl - 3u] = '\0'; /* strip .cg */
            snprintf(out_path, sizeof(out_path), "%s/%s.gxp", BAKER_OUT, stem);

            /* Remove stale output so vgxm_shader_from_cg always recompiles freshly */
            sceIoRemove(out_path);

            size_t src_len = 0u;
            char *src = read_text_file(in_path, &src_len);
            bool ok = false;
            if (src) {
                VgxmShader *sh = vgxm_shader_from_cg(src, src_len, stage, out_path);
                if (sh) {
                    ok = true;
                    vgxm_shader_destroy(sh);
                }
                free(src);
            }

            if (ok) ok_count++; else fail_count++;
            if (log) {
                fprintf(log, "%s %s -> %s.gxp (%s)\n",
                        ok ? "OK  " : "FAIL", ent.d_name, stem,
                        (stage == VGXM_STAGE_VERTEX) ? "VERT" : "FRAG");
                fflush(log);
            }
            if (line_count < 20u) {
                snprintf(lines[line_count++], sizeof(lines[0]), "%s %.80s.gxp",
                         ok ? "OK  " : "FAIL", stem);
            }
        }
        sceIoDclose(dir);
    }

    if (log) {
        fprintf(log, "DONE: ok=%u fail=%u skipped=%u\n", ok_count, fail_count, skipped_count);
        fclose(log);
    }

    /* Display summary screen until user presses START or CROSS */
    for (;;) {
        SceCtrlData ctrl;
        if (sceCtrlPeekBufferPositive(0, &ctrl, 1) > 0 &&
            (ctrl.buttons & (SCE_CTRL_START | SCE_CTRL_CROSS))) {
            break;
        }

        vgxm_begin_frame();
        VgxmClear clr = { true, 0.05f, 0.08f, 0.14f, 1.0f, false, 1.0f, false, 0 };
        vgxm_begin_pass(NULL, &clr);
        vgxm_2d_begin();

        vgxm_2d_rect(24.0f, 20.0f, 912.0f, 84.0f, vgxm_rgba8(10, 16, 28, 220));
        vgxm_2d_printf(40.0f, 32.0f, 2.0f, vgxm_rgba8(120, 230, 255, 255),
                       "VITAGXM ON-DEVICE SHADER BAKER");
        vgxm_2d_printf(40.0f, 62.0f, 1.5f, vgxm_rgba8(220, 235, 245, 255),
                       "OK: %u   FAIL: %u   SKIPPED: %u   (PRESS CROSS OR START TO EXIT)",
                       ok_count, fail_count, skipped_count);

        if (line_count == 0u) {
            vgxm_2d_printf(40.0f, 130.0f, 1.5f, vgxm_rgba8(255, 215, 130, 255),
                           "DROP *_V.CG / *_F.CG FILES IN UX0:DATA/VGXM_BAKER/IN/");
            vgxm_2d_printf(40.0f, 158.0f, 1.5f, vgxm_rgba8(190, 210, 230, 255),
                           "COMPILED .GXP BINARIES ARE WRITTEN TO UX0:DATA/VGXM_BAKER/OUT/");
        } else {
            for (uint32_t i = 0; i < line_count; ++i) {
                uint32_t col = (lines[i][0] == 'O') ? vgxm_rgba8(120, 245, 170, 255)
                                                    : vgxm_rgba8(255, 110, 110, 255);
                vgxm_2d_text(40.0f, 122.0f + (float)i * 20.0f, 1.5f, col, lines[i]);
            }
        }

        vgxm_2d_end();
        vgxm_end_pass();
        vgxm_end_frame();
    }

    vgxm_wait_idle();
    vgxm_2d_shutdown();
    vgxm_shutdown();
    sceKernelExitProcess(0);
    return 0;
}
