# VitaGXM 1.5 API Reference

VitaGXM exposes five public headers under `include/vitagxm/`:
- `<vitagxm/vitagxm.h>` (includes `vitagxm_types.h`) — Core 3D GPU lifecycle, internal resolution scaling, targets, buffers, textures, cubemaps, YUV video interop, shaders, pipelines, UBOs, dynamic state, and drawing.
- `<vitagxm/vitagxm_2d.h>` — Pure-MIT immediate-mode 2D sprite, rectangle, and 5×7 ASCII debug font batcher.
- `<vitagxm/vitagxm_debug.h>` — 1-line pure-MIT C11 performance & VRAM profiler HUD (`vgxm_debug_draw_hud()`).
- `<vitagxm/vitagxm_starter.h>` — Embedded pre-baked pure-MIT 3D starter shader bank (`vgxm_starter_bank_open()`).
- `<vitagxm/vitagxm_math.h>` — NEON-accelerated column-major 4×4 matrix (`[0, 1]` SceGxm Z range), vector, and frustum-culling helpers.

---

## 1. Lifecycle, Validation & Telemetry

```c
void vgxm_set_error_callback(VgxmErrorCallback cb);
void vgxm_desc_defaults(VgxmDesc *desc);
VgxmResult vgxm_init(const VgxmDesc *desc);
void vgxm_shutdown(void);
VgxmResult vgxm_begin_frame(void);
VgxmResult vgxm_end_frame(void);
void vgxm_wait_idle(void);
void vgxm_set_vsync(bool enabled);
VgxmResult vgxm_set_yuv_profile(uint32_t csc_index, SceGxmYuvProfile profile);
VgxmResult vgxm_set_render_resolution(uint32_t width, uint32_t height);
void vgxm_get_render_resolution(uint32_t *out_w, uint32_t *out_h);
void vgxm_get_stats(VgxmStats *out_stats);
VgxmResult vgxm_save_screenshot_bmp(const char *path);
void vgxm_intro_desc_defaults(VgxmIntroDesc *desc);
VgxmResult vgxm_play_intro(const VgxmIntroDesc *desc);
```

- **Opt-In Splash Intro (`vgxm_play_intro`):** Pass `NULL` for defaults (`2.4s`, skippable with face buttons or `START`). Renders a minimalist jet-black WipEout-inspired typographic splash using built-in pure-MIT 2D shaders and frees all temporary GPU resources before returning.
- **Screenshots:** `vgxm_save_screenshot_bmp(path)` waits for GPU idle and writes the most recently presented `960x544` swapchain buffer to a top-down 24-bit BMP file safely during live rendering.

- **Memory Pools:** `VgxmDesc.cdram_pool_bytes` (default `48 MiB`) and `lpddr_pool_bytes` (default `32 MiB`) back an **O(1) segregated-bin GPU allocator** with automatic `CDRAM → LPDDR` spillover and 4-frame deferred destruction.
- **Validation:** Build with `-DVITAGXM_VALIDATION=ON` and register `vgxm_set_error_callback()` to receive explicit diagnostics for `scenes_per_frame` overflow, index-type mismatches, transient ring exhaustion, and out-of-pass draws.
- **Telemetry (`VgxmStats`):** Reports `frame_cpu_ms`, `end_scene_ms`, `display_queue_ms`, `draws`, `vertices`, `transient_peak_bytes`, `cdram_used_bytes`, `lpddr_used_bytes`, `redundant_skips` (driver writes avoided by state shadowing), `display_errors`, and `validation_errors`.

---

## 2. Render Targets (FBOs) & Render Passes

```c
void vgxm_target_desc_defaults(VgxmTargetDesc *desc, uint32_t width, uint32_t height);
VgxmTarget *vgxm_target_create(const VgxmTargetDesc *desc);
void vgxm_target_destroy(VgxmTarget *target);
const VgxmTexture *vgxm_target_texture(const VgxmTarget *target);
const VgxmTexture *vgxm_target_depth_texture(const VgxmTarget *target);
void vgxm_target_size(const VgxmTarget *target, uint32_t *out_w, uint32_t *out_h);
VgxmColorFormat vgxm_target_color_format(const VgxmTarget *target);
VgxmResult vgxm_begin_pass(VgxmTarget *target, const VgxmClear *clear);
VgxmResult vgxm_begin_native_pass(bool blit_scaled);
void vgxm_clear(const VgxmClear *clear);
VgxmResult vgxm_end_pass(void);
```

- Pass `target = NULL` to render to the active main render resolution (`960×544` native by default, or `render_width × render_height` when internal resolution scaling is enabled).
- **Internal Resolution Scaling:** Set `VgxmDesc.render_width` / `render_height` (or call `vgxm_set_render_resolution(720, 408)` outside a frame) to render 3D passes at sub-native resolution. `vgxm_end_frame()` automatically bilinearly upscales to `960×544`, or call `vgxm_begin_native_pass(true)` to blit the scaled scene and draw crisp `960×544` HUD/UI on top.
- **Color Formats (`VgxmColorFormat`):** `VGXM_COLOR_RGBA8`, `VGXM_COLOR_RGB565`, `VGXM_COLOR_RGBA16F` (HDR — pair with `SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4`), `VGXM_COLOR_R16F`.
- **Shadow Maps:** Set `desc.depth_only = true` and `desc.depth_sampleable = true` to allocate a linear `DF32M` depth-only target and sample it via `vgxm_target_depth_texture()`.
- **Multi-Pass EFB Persistence:** Set `desc.preserve_depth = true` and `desc.scenes_per_frame = 8` when switching between an offscreen EFB and copy targets multiple times in one frame without losing depth.
- **Clears:** Depth/stencil clears in `vgxm_begin_pass()` use zero-cost SGX543 tile background clear. Color clears and mid-pass scissored `vgxm_clear()` use VitaGXM's embedded pure-MIT clear shaders.

---

## 3. Buffers & Per-Frame Transient Ring

```c
VgxmBuffer *vgxm_buffer_create(const VgxmBufferDesc *desc);
VgxmResult vgxm_buffer_update(VgxmBuffer *buf, size_t offset, const void *data, size_t bytes);
void *vgxm_buffer_ptr(const VgxmBuffer *buf);
size_t vgxm_buffer_size(const VgxmBuffer *buf);
void vgxm_buffer_destroy(VgxmBuffer *buf);
void *vgxm_alloc_transient(size_t bytes, size_t align);
```

- Static buffers (`vgxm_buffer_create`) live in fast CDRAM by default and use hardware DMAC (`sceDmacMemcpy`) for transfers `>= 16 KiB`.
- `vgxm_alloc_transient()` bump-allocates from a triple-buffered LPDDR ring (`transient_bytes_per_slot × 3`), ideal for dynamic vertices, indices, and UBO payloads.

---

## 4. Textures

```c
VgxmTexture *vgxm_texture_create(const VgxmTextureDesc *desc);
VgxmResult vgxm_texture_update(VgxmTexture *tex, uint32_t mip, const void *pixels, size_t bytes);
VgxmResult vgxm_texture_update_rect(VgxmTexture *tex, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                    const void *pixels, uint32_t src_row_pitch_bytes);
VgxmResult vgxm_texture_set_palette(VgxmTexture *tex, const uint32_t *palette_rgba);
VgxmResult vgxm_texture_generate_mipmaps(VgxmTexture *tex, const void *base_rgba8);
void vgxm_texture_set_sampler(VgxmTexture *tex, VgxmFilter min_f, VgxmFilter mag_f,
                              VgxmWrap wrap_u, VgxmWrap wrap_v);
void vgxm_texture_set_mip_filter(VgxmTexture *tex, VgxmMipFilter mip_filter, uint32_t lod_bias);
uint32_t vgxm_texture_get_lod_bias(const VgxmTexture *tex);
VgxmTexture *vgxm_texture_create_cube(const VgxmCubeTextureDesc *desc);
VgxmResult vgxm_texture_update_cube_face(VgxmTexture *tex, VgxmCubeFace face, uint32_t mip,
                                         const void *pixels, size_t bytes);
VgxmTexture *vgxm_texture_wrap_external(const VgxmTextureDesc *desc, void *gpu_ptr);
VgxmResult vgxm_texture_set_external_data(VgxmTexture *tex, void *gpu_ptr);
void vgxm_texture_destroy(VgxmTexture *tex);
```

- **Formats:** `RGBA8`, `RGB565`, `RGBA4444`, `RGBA5551`, `U8`, `L8A8`, `DXT1`, `DXT3`, `DXT5`, `PVRT2`, `PVRT4`, `P8_RGBA`, `RGBA16F`, `R16F`, plus hardware CSC YUV420 formats (`YUV420P2_BT601`, `YUV420P2_BT709`, `YVU420P2_BT601`, `YUV420P3_BT601`, `YUV420P3_BT709`).
- **Zero-Copy Video (`SceAvPlayer`):** Wrap externally allocated GPU-mapped YUV frames with `vgxm_texture_wrap_external()` and repoint per-frame via `vgxm_texture_set_external_data()`.
- **Cubemaps & LOD Bias:** `vgxm_texture_create_cube()` creates 6-face (`+X,-X,+Y,-Y,+Z,-Z`) swizzled cubemaps for `samplerCUBE`. `vgxm_texture_set_mip_filter()` controls hardware mip filtering and `lod_bias` (`0..63`, neutral `31`).
- **Automatic Morton Swizzling:** Set `desc.swizzled = true` (with `pre_swizzled = false`) to automatically swizzle linear CPU pixels into PowerVR SGX543 Morton order during upload (`vgxm_texture_update`, `vgxm_texture_update_rect`, and `vgxm_texture_generate_mipmaps`). Standard linear `.dds` `DXT1`/`DXT3`/`DXT5` blocks are also automatically Morton-swizzled into 4×4 block order unless `desc.pre_swizzled = true` is set.

---

## 5. Shaders & `.gxb` Shader Banks

```c
VgxmBank   *vgxm_bank_load_file(const char *path);
VgxmBank   *vgxm_bank_load_mem(const void *data, size_t bytes);
void        vgxm_bank_destroy(VgxmBank *bank);
VgxmShader *vgxm_bank_get_shader(const VgxmBank *bank, const char *name, VgxmShaderStage stage);
VgxmShader *vgxm_shader_from_gxp(const void *gxp_bytes, size_t gxp_size, VgxmShaderStage stage);
VgxmShader *vgxm_shader_from_cg(const char *cg_source, size_t cg_len,
                                VgxmShaderStage stage, const char *cache_path);
VgxmShader *vgxm_shader_from_cg_cached(const char *cache_dir, const char *cg_source, size_t cg_len,
                                       VgxmShaderStage stage);
void        vgxm_shader_destroy(VgxmShader *shader);
const SceGxmProgramParameter *vgxm_shader_param(const VgxmShader *shader, const char *name);
VgxmUniform vgxm_shader_uniform(const VgxmShader *shader, const char *name);
```

- Use `vitagxm_pack_shaders(OUTPUT shaders.gxb SHADERS ...)` in CMake to pack precompiled `.gxp` binaries into a single FNV-1a binary-searched bank.
- For dynamic Cg shaders (`VITAGXM_ENABLE_RUNTIME_CG=ON`), `vgxm_shader_from_cg_cached("ux0:data/mygame/shaders", src, len, stage)` automatically hashes source + stage and caches compiled `.gxp` binaries on disk.

---

## 6. Pipelines, State Shadowing, Uniforms & Drawing

```c
void vgxm_pipeline_desc_defaults(VgxmPipelineDesc *desc);
SceGxmBlendInfo vgxm_make_blend_info(...);
VgxmPipeline *vgxm_pipeline_create(const VgxmPipelineDesc *desc);
void vgxm_pipeline_destroy(VgxmPipeline *pipe);
void vgxm_bind_pipeline(const VgxmPipeline *pipe);
void vgxm_flush_state_cache(void);

/* Cheap state-shadowed register overrides (zero shader repatching) */
void vgxm_set_cull(VgxmCullMode cull);
void vgxm_set_depth_state(bool depth_test, bool depth_write, VgxmDepthFunc func);
void vgxm_set_depth_bias(int32_t factor, int32_t units);
void vgxm_set_stencil_state(const VgxmStencilDesc *stencil);
void vgxm_set_stencil_ref(uint8_t front_ref, uint8_t back_ref);
void vgxm_set_polygon_mode(VgxmPolygonMode mode);
void vgxm_set_line_width(uint32_t width);
void vgxm_set_viewport(float x, float y, float w, float h, float zmin, float zmax);
void vgxm_set_scissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h);

/* Streams, textures, UBOs, and fast uniform writes */
void vgxm_bind_vertex_stream(uint32_t stream_index, const void *ptr);
void vgxm_bind_texture(uint32_t unit, const VgxmTexture *tex);
void vgxm_bind_vertex_texture(uint32_t unit, const VgxmTexture *tex);
void vgxm_bind_vertex_ubo(uint32_t buffer_index, const void *gpu_ptr);
void vgxm_bind_fragment_ubo(uint32_t buffer_index, const void *gpu_ptr);
void *vgxm_reserve_vertex_uniforms(void);
void *vgxm_reserve_fragment_uniforms(void);
void vgxm_uniform_write_fast(void *uniform_buf, VgxmUniform uniform, const float *values, uint32_t count);

/* Draws */
void vgxm_draw_indexed(VgxmPrimitive prim, VgxmIndexType index_type, const void *indices, uint32_t index_count);
void vgxm_draw_instanced(VgxmPrimitive prim, VgxmIndexType index_type, const void *indices, uint32_t index_count, uint32_t instance_count);
void vgxm_draw(VgxmPrimitive prim, uint32_t first_vertex, uint32_t vertex_count);
```

> [!TIP]
> **Native `SceGxm` Uniform Rule:** Calling `vgxm_reserve_vertex_uniforms()` or `vgxm_reserve_fragment_uniforms()` allocates a fresh, uninitialized chunk in the command ring for that draw. Write **all** uniforms used by that stage after reserving; if none changed since the previous draw on the same pipeline, skip reserving to reuse the previous chunk automatically.

---

## 7. Built-in 2D Batcher (`<vitagxm/vitagxm_2d.h>`) & Optional TrueType (`<vitagxm/vitagxm_ttf.h>`)

```c
VgxmResult vgxm_2d_init(void);
void vgxm_2d_shutdown(void);
void vgxm_2d_begin(void);
void vgxm_2d_rect(float x, float y, float w, float h, uint32_t abgr);
void vgxm_2d_rect_outline(float x, float y, float w, float h, float thickness, uint32_t abgr);
void vgxm_2d_line(float x0, float y0, float x1, float y1, float thickness, uint32_t abgr);
void vgxm_2d_triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t abgr);
void vgxm_2d_circle(float cx, float cy, float radius, uint32_t segments, uint32_t abgr);
void vgxm_2d_circle_outline(float cx, float cy, float radius, float thickness, uint32_t segments, uint32_t abgr);
void vgxm_2d_sprite(const VgxmTexture *tex, float x, float y, float w, float h,
                    float u0, float v0, float u1, float v1, uint32_t abgr);
void vgxm_2d_sprite_ex(const VgxmTexture *tex, float x, float y, float w, float h,
                       float u0, float v0, float u1, float v1,
                       float origin_x, float origin_y, float angle_rad, uint32_t abgr);
void vgxm_2d_nineslice(const VgxmTexture *tex, float x, float y, float w, float h,
                       float border_l, float border_t, float border_r, float border_b, uint32_t abgr);
void vgxm_2d_text(float x, float y, float scale, uint32_t abgr, const char *text);
void vgxm_2d_measure_text(float scale, const char *text, float *out_w, float *out_h);
void vgxm_2d_printf(float x, float y, float scale, uint32_t abgr, const char *fmt, ...);
void vgxm_2d_flush(void);
void vgxm_2d_end(void);
void vgxm_builtin_2d_shaders(const void **out_vs_gxp, size_t *out_vs_size,
                             const void **out_fs_gxp, size_t *out_fs_size);
```

Uses embedded pure-MIT shaders and VitaGXM's transient ring, batching up to 1,024 quads per texture into a single draw call. `vgxm_builtin_2d_shaders()` exposes the embedded 2D bytecode for custom UI backends (ImGui, Nuklear, SDL2 2D).

---

## 8. Hardware 2D Blitter (`SceGxmTransfer`), Visibility Queries & Deferred Command Lists

```c
/* Hardware 2D blitter (zero 3D scene slots consumed) */
VgxmResult vgxm_transfer_fill(VgxmTexture *dst, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t abgr, bool wait);
VgxmResult vgxm_transfer_copy(const VgxmTexture *src, uint32_t sx, uint32_t sy, VgxmTexture *dst, uint32_t dx, uint32_t dy, uint32_t w, uint32_t h, bool wait);
VgxmResult vgxm_transfer_copy_colorkey(const VgxmTexture *src, uint32_t sx, uint32_t sy, VgxmTexture *dst, uint32_t dx, uint32_t dy, uint32_t w, uint32_t h, uint32_t key_color, uint32_t key_mask, VgxmColorKeyMode key_mode, bool wait);
VgxmResult vgxm_transfer_downscale(const VgxmTexture *src, uint32_t sx, uint32_t sy, uint32_t sw, uint32_t sh, VgxmTexture *dst, uint32_t dx, uint32_t dy, bool wait);
VgxmResult vgxm_transfer_generate_mipmaps(VgxmTexture *tex);
VgxmResult vgxm_transfer_finish(void);

/* 4-core SGX543 visibility / occlusion queries */
VgxmQueryPool *vgxm_query_pool_create(uint32_t count);
void           vgxm_query_pool_destroy(VgxmQueryPool *pool);
VgxmResult     vgxm_query_pool_bind(VgxmQueryPool *pool);
void           vgxm_query_pool_reset(VgxmQueryPool *pool);
void           vgxm_query_begin(uint32_t index, VgxmQueryOp op);
void           vgxm_query_end(void);
uint32_t       vgxm_query_get_result(const VgxmQueryPool *pool, uint32_t index);

/* Multi-threaded deferred command lists (ARM Cores 1 & 2) */
void                 vgxm_deferred_desc_defaults(VgxmDeferredDesc *desc);
VgxmDeferredContext *vgxm_deferred_create(const VgxmDeferredDesc *desc);
void                 vgxm_deferred_destroy(VgxmDeferredContext *dctx);
VgxmResult           vgxm_deferred_begin(VgxmDeferredContext *dctx);
VgxmResult           vgxm_deferred_end(VgxmDeferredContext *dctx, VgxmCommandList *out_list);
VgxmResult           vgxm_execute_command_list(const VgxmCommandList *list);
void                *vgxm_dctx_alloc_transient(VgxmDeferredContext *dctx, size_t bytes, size_t align);
/* Full vgxm_dctx_* recording API mirrors vgxm_* draw/state commands */
```

- **Textures & sRGB:** `VGXM_TEX_P4_RGBA` adds 4-bit 16-color paletted textures (`vgxm_texture_set_palette()` accepts 16 entries for P4 or 256 for P8). Set `VgxmTextureDesc.srgb = true` (or call `vgxm_texture_set_srgb()`) for hardware sRGB→linear decode, and `VgxmTargetDesc.srgb = true` with `HALF4` output pipelines for hardware PBE linear→sRGB encode.
- **Pre-swizzled `.vgxt` loader (`<vitagxm/vitagxm_texfile.h>`):** `vgxm_texture_load_vgxt_file()` / `vgxm_texture_load_vgxt_mem()` load pre-swizzled mipmapped assets created by `tools/vgxm_texconv.py`.
- **C++17 RAII (`<vitagxm/vitagxm.hpp>`):** Move-only handles (`vgxm::Context`, `Texture`, `Target`, `Buffer`, `Pipeline`, `QueryPool`, `DeferredContext`, `FrameScope`, `PassScope`, `Batch2DScope`).

---

## 9. 1-Line Profiler HUD (`<vitagxm/vitagxm_debug.h>`) & 22-Shader Starter Bank (`<vitagxm/vitagxm_starter.h>`)

```c
/* Pure-MIT C11 telemetry HUD (FPS, CPU ms, resolution, draws/verts, CDRAM/LPDDR bars) */
void vgxm_debug_draw_hud(VgxmDebugCorner corner);

/* Embedded 22-shader pre-baked MIT starter bank (12.6 KiB) — zero disk I/O, zero libshacccg.suprx */
VgxmBank *vgxm_starter_bank_open(void);
```

Both modules compile into separate translation units and dead-code strip to `0` bytes via `-Wl,--gc-sections` when unreferenced.

---

## 10. Companion Backends, Tools & Verification

- **Opt-In Backends ([backends/README.md](../backends/README.md)):** Pure-MIT Dear ImGui (`imgui_impl_vitagxm.{h,cpp}`), Pure-C Nuklear (`nuklear_vitagxm.h`), and SDL2-style batched 2D renderer (`sdl_render_vitagxm.{h,c}`).
- **On-Device & LAN Shader Baker ([tools/vgxm_shader_baker/](../tools/vgxm_shader_baker/)):** `VGXMB0002` + `tools/bake_remote.py` (TCP `:9099` + optional `psp2cgc` fallback) + `vitagxm_compile_shaders()` in CMake.
- **Offline Pre-Swizzler ([tools/vgxm_texconv.py](../tools/vgxm_texconv.py)):** Pre-swizzles, generates mipmaps, and quantizes P4/P8 palettes into `.vgxt`.
- **Hardware Readback Self-Test ([tests/hw_selftest/](../tests/hw_selftest/)):** Automated **24/24 PASS** GPU pixel readback suite on retail PS Vita hardware + Vita3K verified.
