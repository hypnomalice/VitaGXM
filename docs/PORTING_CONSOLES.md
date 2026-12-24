# Porting Classic Consoles (PS2, GameCube, PSP, Dreamcast, N64) to VitaGXM

VitaGXM is purpose-built for **source ports, static recompilations, and decompilation ports** where a game's original graphics API (`GX`, `sceGs`, `sceGu`, `PVR2`, `RDP`) maps far more naturally—and faster—to PowerVR SGX543MP4+ (`SceGxm`) than to an OpenGL compatibility wrapper.

---

## 1. Hardware Feature Mapping Cheatsheet

| Source Console Concept | VitaGXM Equivalent | Why It Beats OpenGL Wrappers |
|---|---|---|
| **PS2 GS / GC GX / PSP CLUT4 (16-color)** | `VGXM_TEX_P4_RGBA` + `vgxm_texture_set_palette()` | Native 4-bit hardware CLUT lookup in SGX543 — zero CPU RGBA expansion, 8× smaller VRAM footprint, instant palette cycling |
| **PS2 GS / GC GX / PSP CLUT8 (256-color)** | `VGXM_TEX_P8_RGBA` + `vgxm_texture_set_palette()` | Native 8-bit hardware CLUT lookup in CDRAM |
| **GC EFB Copy / PS2 VRAM Blit / PSP `sceGuCopyImage`** | `vgxm_transfer_copy()`, `vgxm_transfer_fill()`, `vgxm_transfer_downscale()` | Uses SGX543's dedicated `SceGxmTransfer` 2D engine — consumes **0** of your 3D render-target scene slots |
| **GC/PS2 Scissored Mid-Pass Clear** | `vgxm_set_scissor()` + `vgxm_clear()` | Preserves existing depth/color outside clip rect without breaking the TBDR tile scene |
| **GC/PS2 Occlusion / Lens Flare / Z-Query** | `vgxm_query_pool_create()` + `vgxm_query_begin()` / `vgxm_query_end()` | Native 4-core SGX543 visibility buffer with zero pipeline stall |
| **PSP/PS2 Multi-Pass UI & Scene Overlays** | `vgxm_set_render_resolution(720, 408)` + `vgxm_begin_native_pass(true)` | Renders 3D at scaled resolution for locked 60 FPS while keeping HUD/text razor-sharp at native `960×544` |
| **CPU-Bound Draw Submission (PS2 VIF / GC Display Lists)** | `vgxm_deferred_create()` + `vgxm_dctx_*` + `vgxm_execute_command_list()` | Record GPU command lists in parallel on ARM Cores 1 & 2 with thread-local transient memory, then replay on Core 0 |
| **GC/PS2 Hardware Fog + Vertex Color + Alpha Cutout** | Starter bank `lit_fog_vcolor_v` / `lit_fog_vcolor_f` | Pre-baked pure-MIT `.gxp` ready out of the box (zero `libshacccg.suprx` needed) |
| **Cutscenes (FMV / MPEG / Bink / THP / PSS)** | `VGXM_TEX_YUV420P2_BT601` / `YUV420P3` + `vgxm_texture_wrap_external()` + `yuv_video_f` | Zero-copy hardware YUV→RGB CSC on SGX543 (works directly with `SceAvPlayer` and `ffmpeg`) |
| **Static Texture Loading Stalls** | `tools/vgxm_texconv.py` → `.vgxt` + `vgxm_texture_load_vgxt_file()` | Pre-swizzled Morton layout + pre-generated mipmaps loaded straight into CDRAM |

---

## 2. Architecture Pattern for a 60 FPS Console Port

### A. Pre-Bake Shaders Once, Ship 100% Pure MIT
Classic console ports typically need **5–15 fixed shaders** (opaque textured, alpha cutout, additive particle, vertex-colored UI, skinned character, shadow depth, post-FX), NOT thousands of arbitrary GLSL permutations:

1. Start immediately with `<vitagxm/vitagxm_starter.h>` (22 pre-baked shaders embedded in `libVitaGXM.a`).
2. When you add custom console-specific shaders (e.g. a GameCube TEV combiner or PS2 alpha-test shader), run the **VitaGXM LAN Shader Baker** (`VGXMB0002`) on your Vita and bake straight from your PC build:
   ```bash
   python3 tools/bake_remote.py --host <VITA_IP> --out shaders/gxp --pack assets/shaders.gxb shaders/*.cg
   ```
3. Ship your port with `VITAGXM_ENABLE_RUNTIME_CG=OFF` — users **never** need `libshacccg.suprx` or `kubridge`.

### B. Avoid SGX543 Tile-Based Pitfalls
1. **Minimize `vgxm_begin_pass()` switches:** SGX543 is a Tile-Based Deferred Renderer (TBDR). Each pass flushes tile memory to CDRAM and counts toward the `SceGxm` per-target `scenes_per_frame` limit (max 8). Sort shadow/reflection FBO passes *before* your main scene pass.
2. **Use CDRAM for static meshes & hot textures, LPDDR for per-frame streaming:** Place FBOs, level geometry, and swizzled textures in `VGXM_MEM_CDRAM`. Stream dynamic vertices/indices/UBOs from `vgxm_alloc_transient()` (or `vgxm_dctx_alloc_transient()` on worker threads).
3. **Never recreate `VgxmPipeline` per frame:** Patch all `(shader, vertex layout, blend mode)` combinations once at startup or lazily into a small hash table. Change cull, depth, depth bias, stencil, polygon mode, viewport, and scissor dynamically for free via `vgxm_set_*()`.
4. **Offload Core 0 with `VgxmDeferredContext`:** If your main thread spends >6 ms submitting draw calls, split world chunks or entity lists across 1–2 worker threads on ARM Cores 1 & 2, each owning its own `VgxmDeferredContext`. Record concurrently, then call `vgxm_execute_command_list()` inside `vgxm_begin_pass()` on Core 0.

### C. Quick Verification Checklist
- Enable `vgxm_debug_draw_hud(VGXM_DEBUG_TOP_LEFT)` during development to watch FPS, frame CPU ms, `end_scene_ms`, draw count, redundant state skips, and CDRAM/LPDDR pool watermarks live.
- Enable `-DVITAGXM_VALIDATION=ON` + `vgxm_set_error_callback(...)` in debug builds to catch index-format mismatches, out-of-bounds texture rects, or scene-limit overflows immediately.
- Test on both **retail PS Vita hardware** and **Vita3K** before release.
