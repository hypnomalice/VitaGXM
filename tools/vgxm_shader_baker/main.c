/* SPDX-License-Identifier: MIT */
/*
 * VitaGXM On-Device & LAN Remote Cg -> GXP Shader Baker (VGXMB0002)
 *
 * Dual-mode developer companion app:
 *   1. Batch mode (on launch): compiles any .cg files in ux0:data/vgxm_baker/in/ to
 *      ux0:data/vgxm_baker/out/ (.gxp) and logs to ux0:data/vgxm_baker/log.txt.
 *   2. LAN daemon mode (live): listens on TCP port 9099 so PC builds can run
 *      `python3 tools/bake_remote.py --host <VITA_IP> --out build/gxp shaders`
 *      for instant 1-command hardware shader baking over Wi-Fi.
 *
 * Binary TCP protocol (little-endian):
 *   Request:  magic[4]="VGBK", stage(u32: 0=vert, 1=frag, 2=ping), name_len(u32), src_len(u32),
 *             name[name_len], src[src_len]
 *   Response: magic[4]="VGBR", status(u32: 0=ok, !=0 err), payload_len(u32), payload[payload_len]
 */
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>

#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BAKER_ROOT      "ux0:data/vgxm_baker"
#define BAKER_IN        "ux0:data/vgxm_baker/in"
#define BAKER_OUT       "ux0:data/vgxm_baker/out"
#define BAKER_LOG       "ux0:data/vgxm_baker/log.txt"
#define BAKER_TMP_GXP   "ux0:data/vgxm_baker/_remote_tmp.gxp"
#define BAKER_TCP_PORT  9099u
#define BAKER_MAX_SRC   (512u * 1024u)
#define BAKER_NET_MEM   (256u * 1024u)
#define BAKER_LOG_LINES 18u

static char     g_lines[BAKER_LOG_LINES][96];
static uint32_t g_line_count = 0u;
static uint32_t g_ok_count = 0u;
static uint32_t g_fail_count = 0u;
static uint32_t g_skipped_count = 0u;
static uint32_t g_lan_count = 0u;

static void push_ui_line(const char *msg) {
    if (g_line_count < BAKER_LOG_LINES) {
        snprintf(g_lines[g_line_count++], sizeof(g_lines[0]), "%.94s", msg);
    } else {
        memmove(g_lines[0], g_lines[1], (BAKER_LOG_LINES - 1u) * sizeof(g_lines[0]));
        snprintf(g_lines[BAKER_LOG_LINES - 1u], sizeof(g_lines[0]), "%.94s", msg);
    }
}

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

static uint8_t *read_file_bytes(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz + 1u);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[got] = '\0';
    if (out_len) *out_len = got;
    return buf;
}

static bool recv_exact(int sock, void *buf, size_t len) {
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0u;
    while (got < len) {
        int r = sceNetRecv(sock, p + got, (unsigned int)(len - got), 0);
        if (r <= 0) return false;
        got += (size_t)r;
    }
    return true;
}

static bool send_exact(int sock, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0u;
    while (sent < len) {
        int r = sceNetSend(sock, p + sent, (unsigned int)(len - sent), 0);
        if (r <= 0) return false;
        sent += (size_t)r;
    }
    return true;
}

static void send_reply(int sock, uint32_t status, const void *payload, uint32_t payload_len) {
    uint8_t hdr[12];
    memcpy(hdr, "VGBR", 4);
    memcpy(hdr + 4, &status, 4);
    memcpy(hdr + 8, &payload_len, 4);
    if (!send_exact(sock, hdr, sizeof(hdr))) return;
    if (payload && payload_len > 0u) {
        send_exact(sock, payload, payload_len);
    }
}

static void handle_lan_client(int client) {
    /* Make client socket blocking with 10s receive timeout */
    int nbio = 0;
    sceNetSetsockopt(client, SCE_NET_SOL_SOCKET, SCE_NET_SO_NBIO, &nbio, sizeof(nbio));
    int rcv_to = 10000000; /* 10 seconds in us */
    sceNetSetsockopt(client, SCE_NET_SOL_SOCKET, SCE_NET_SO_RCVTIMEO, &rcv_to, sizeof(rcv_to));

    uint8_t hdr[16];
    if (!recv_exact(client, hdr, sizeof(hdr)) || memcmp(hdr, "VGBK", 4) != 0) {
        const char *err = "bad magic";
        send_reply(client, 1u, err, (uint32_t)strlen(err));
        return;
    }

    uint32_t stage_u32 = 0u, name_len = 0u, src_len = 0u;
    memcpy(&stage_u32, hdr + 4, 4);
    memcpy(&name_len,  hdr + 8, 4);
    memcpy(&src_len,   hdr + 12, 4);

    if (stage_u32 == 2u) {
        const char *pong = "VGXM-BAKER-1.5";
        send_reply(client, 0u, pong, (uint32_t)strlen(pong));
        return;
    }

    if ((stage_u32 != 0u && stage_u32 != 1u) || name_len > 128u || src_len == 0u || src_len > BAKER_MAX_SRC) {
        const char *err = "invalid stage or payload size";
        send_reply(client, 2u, err, (uint32_t)strlen(err));
        return;
    }

    char name[132];
    memset(name, 0, sizeof(name));
    if (name_len > 0u && !recv_exact(client, name, name_len)) return;

    char *src = (char *)malloc(src_len + 1u);
    if (!src) {
        const char *err = "out of memory";
        send_reply(client, 3u, err, (uint32_t)strlen(err));
        return;
    }
    if (!recv_exact(client, src, src_len)) {
        free(src);
        return;
    }
    src[src_len] = '\0';

    sceIoRemove(BAKER_TMP_GXP);
    VgxmShaderStage stage = (stage_u32 == 0u) ? VGXM_STAGE_VERTEX : VGXM_STAGE_FRAGMENT;
    VgxmShader *sh = vgxm_shader_from_cg(src, src_len, stage, BAKER_TMP_GXP);
    free(src);

    char msg[96];
    if (!sh) {
        g_fail_count++;
        snprintf(msg, sizeof(msg), "FAIL [LAN] %.72s", name[0] ? name : "shader");
        push_ui_line(msg);
        const char *err = "SceShaccCg compilation or SceGxm validation failed";
        send_reply(client, 4u, err, (uint32_t)strlen(err));
        return;
    }
    vgxm_shader_destroy(sh);

    size_t gxp_len = 0u;
    uint8_t *gxp = read_file_bytes(BAKER_TMP_GXP, &gxp_len);
    sceIoRemove(BAKER_TMP_GXP);
    if (!gxp || gxp_len == 0u) {
        g_fail_count++;
        free(gxp);
        const char *err = "failed reading compiled gxp";
        send_reply(client, 5u, err, (uint32_t)strlen(err));
        return;
    }

    g_ok_count++;
    g_lan_count++;
    snprintf(msg, sizeof(msg), "OK   [LAN] %.60s (%u B)", name[0] ? name : "shader", (unsigned)gxp_len);
    push_ui_line(msg);
    send_reply(client, 0u, gxp, (uint32_t)gxp_len);
    free(gxp);
}

static void run_batch_folder_bake(void) {
    FILE *log = fopen(BAKER_LOG, "w");
    SceUID dir = sceIoDopen(BAKER_IN);
    if (dir >= 0) {
        SceIoDirent ent;
        memset(&ent, 0, sizeof(ent));
        while (sceIoDread(dir, &ent) > 0) {
            if (!ends_with_ci(ent.d_name, ".cg")) continue;

            VgxmShaderStage stage = VGXM_STAGE_VERTEX;
            if (!detect_stage(ent.d_name, &stage)) {
                g_skipped_count++;
                if (log) fprintf(log, "SKIP %s (use *_v.cg / *_f.cg suffix)\n", ent.d_name);
                continue;
            }

            char in_path[320], out_path[320], stem[128];
            snprintf(in_path, sizeof(in_path), "%s/%s", BAKER_IN, ent.d_name);
            strncpy(stem, ent.d_name, sizeof(stem) - 1u);
            stem[sizeof(stem) - 1u] = '\0';
            size_t sl = strlen(stem);
            if (sl >= 3u) stem[sl - 3u] = '\0';
            snprintf(out_path, sizeof(out_path), "%s/%s.gxp", BAKER_OUT, stem);
            sceIoRemove(out_path);

            size_t src_len = 0u;
            uint8_t *src = read_file_bytes(in_path, &src_len);
            bool ok = false;
            if (src) {
                VgxmShader *sh = vgxm_shader_from_cg((const char *)src, src_len, stage, out_path);
                if (sh) {
                    ok = true;
                    vgxm_shader_destroy(sh);
                }
                free(src);
            }

            if (ok) g_ok_count++; else g_fail_count++;
            if (log) {
                fprintf(log, "%s %s -> %s.gxp (%s)\n",
                        ok ? "OK  " : "FAIL", ent.d_name, stem,
                        (stage == VGXM_STAGE_VERTEX) ? "VERT" : "FRAG");
                fflush(log);
            }
            char line[96];
            snprintf(line, sizeof(line), "%s [UX0] %.72s.gxp", ok ? "OK  " : "FAIL", stem);
            push_ui_line(line);
        }
        sceIoDclose(dir);
    }
    if (log) {
        fprintf(log, "DONE: ok=%u fail=%u skipped=%u\n", g_ok_count, g_fail_count, g_skipped_count);
        fclose(log);
    }
}

int main(void) {
    sceIoMkdir(BAKER_ROOT, 0777);
    sceIoMkdir(BAKER_IN, 0777);
    sceIoMkdir(BAKER_OUT, 0777);

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.enable_runtime_cg = true;
    desc.cdram_pool_bytes = 16u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 16u * 1024u * 1024u;

    if (vgxm_init(&desc) != VGXM_OK) {
        sceKernelExitProcess(1);
    }
    vgxm_2d_init();

    /* Step 1: compile any local batch shaders dropped in ux0:data/vgxm_baker/in/ */
    run_batch_folder_bake();

    /* Step 2: start non-blocking LAN remote shader baker daemon on TCP :9099 */
    void *net_mem = malloc(BAKER_NET_MEM);
    bool net_ready = false;
    int listen_sock = -1;
    char ip_str[32] = "OFFLINE";

    if (net_mem && sceSysmoduleLoadModule(SCE_SYSMODULE_NET) >= 0) {
        SceNetInitParam nparam;
        nparam.memory = net_mem;
        nparam.size   = (int)BAKER_NET_MEM;
        nparam.flags  = 0;
        if (sceNetInit(&nparam) >= 0 && sceNetCtlInit() >= 0) {
            net_ready = true;
            SceNetCtlInfo info;
            memset(&info, 0, sizeof(info));
            if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) >= 0 && info.ip_address[0]) {
                snprintf(ip_str, sizeof(ip_str), "%s", info.ip_address);
            }
            listen_sock = sceNetSocket("vgxm_baker", SCE_NET_AF_INET, SCE_NET_SOCK_STREAM, 0);
            if (listen_sock >= 0) {
                int one = 1;
                sceNetSetsockopt(listen_sock, SCE_NET_SOL_SOCKET, SCE_NET_SO_REUSEADDR, &one, sizeof(one));
                sceNetSetsockopt(listen_sock, SCE_NET_SOL_SOCKET, SCE_NET_SO_NBIO, &one, sizeof(one));

                SceNetSockaddrIn addr;
                memset(&addr, 0, sizeof(addr));
                addr.sin_len    = sizeof(addr);
                addr.sin_family = SCE_NET_AF_INET;
                addr.sin_port   = sceNetHtons((unsigned short)BAKER_TCP_PORT);
                addr.sin_addr.s_addr = SCE_NET_INADDR_ANY;

                if (sceNetBind(listen_sock, (SceNetSockaddr *)&addr, sizeof(addr)) < 0 ||
                    sceNetListen(listen_sock, 4) < 0) {
                    sceNetSocketClose(listen_sock);
                    listen_sock = -1;
                }
            }
        }
    }

    for (;;) {
        SceCtrlData ctrl;
        if (sceCtrlPeekBufferPositive(0, &ctrl, 1) > 0 &&
            (ctrl.buttons & (SCE_CTRL_START | SCE_CTRL_CROSS))) {
            break;
        }

        if (listen_sock >= 0) {
            SceNetSockaddrIn peer;
            unsigned int peer_len = sizeof(peer);
            int client = sceNetAccept(listen_sock, (SceNetSockaddr *)&peer, &peer_len);
            if (client >= 0) {
                handle_lan_client(client);
                sceNetSocketClose(client);
            }
        }

        vgxm_begin_frame();
        VgxmClear clr = { true, 0.04f, 0.06f, 0.11f, 1.0f, false, 1.0f, false, 0 };
        vgxm_begin_pass(NULL, &clr);
        vgxm_2d_begin();

        vgxm_2d_rect(24.0f, 18.0f, 912.0f, 108.0f, vgxm_rgba8(10, 16, 28, 230));
        vgxm_2d_printf(40.0f, 28.0f, 2.0f, vgxm_rgba8(120, 230, 255, 255),
                       "VITAGXM SHADER BAKER (ON-DEVICE + LAN DAEMON)");
        vgxm_2d_printf(40.0f, 58.0f, 1.5f,
                       (listen_sock >= 0) ? vgxm_rgba8(120, 245, 170, 255) : vgxm_rgba8(255, 150, 110, 255),
                       "LAN SERVER: %s:%u   [%s]",
                       ip_str, BAKER_TCP_PORT, (listen_sock >= 0) ? "LISTENING" : "OFFLINE");
        vgxm_2d_printf(40.0f, 84.0f, 1.5f, vgxm_rgba8(220, 235, 245, 255),
                       "OK: %u (LAN: %u)   FAIL: %u   SKIPPED: %u   (PRESS CROSS/START TO EXIT)",
                       g_ok_count, g_lan_count, g_fail_count, g_skipped_count);

        if (g_line_count == 0u) {
            vgxm_2d_printf(40.0f, 150.0f, 1.5f, vgxm_rgba8(255, 215, 130, 255),
                           "FROM PC: PYTHON3 TOOLS/BAKE_REMOTE.PY --HOST %s SHADERS/*.CG", ip_str);
            vgxm_2d_printf(40.0f, 178.0f, 1.5f, vgxm_rgba8(190, 210, 230, 255),
                           "OR DROP *_V.CG / *_F.CG INTO UX0:DATA/VGXM_BAKER/IN/ BEFORE LAUNCH");
        } else {
            for (uint32_t i = 0; i < g_line_count; ++i) {
                uint32_t col = (g_lines[i][0] == 'O') ? vgxm_rgba8(120, 245, 170, 255)
                                                      : vgxm_rgba8(255, 110, 110, 255);
                vgxm_2d_text(40.0f, 142.0f + (float)i * 20.0f, 1.5f, col, g_lines[i]);
            }
        }

        vgxm_2d_end();
        vgxm_end_pass();
        vgxm_end_frame();
    }

    if (listen_sock >= 0) sceNetSocketClose(listen_sock);
    if (net_ready) {
        sceNetCtlTerm();
        sceNetTerm();
    }
    free(net_mem);

    vgxm_wait_idle();
    vgxm_2d_shutdown();
    vgxm_shutdown();
    sceKernelExitProcess(0);
    return 0;
}
