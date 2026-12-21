#ifndef VITAGXM_H
#define VITAGXM_H

#include "vitagxm_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * Lifecycle & Frame Management
 * ========================================================================= */

/** Populate a VgxmDesc with balanced Vita defaults (16 MiB PB, 48 MiB CDRAM pool, VSync on). */
void vgxm_desc_defaults(VgxmDesc *desc);

/** Initialize SceGxm, triple-buffered 960x544 swapchain, shader patcher, and memory pools. */
VgxmResult vgxm_init(const VgxmDesc *desc);

/** Wait for GPU idle, release all pools and swapchain memory, and terminate SceGxm cleanly. */
void vgxm_shutdown(void);

/** Begin a frame (rotates transient ring slot and retires completed deferred frees). */
VgxmResult vgxm_begin_frame(void);

/** Present the active swapchain backbuffer via SceDisplay and update frame telemetry. */
VgxmResult vgxm_end_frame(void);

/** Block until all submitted GPU work completes. */
void vgxm_wait_idle(void);

/** Enable or disable VSync on display queue presentation. */
void vgxm_set_vsync(bool enabled);

/** Copy the latest frame telemetry and GPU pool usage statistics. */
void vgxm_get_stats(VgxmStats *out_stats);

/* =========================================================================
 * Render Targets (Offscreen FBOs) & Render Passes
 * ========================================================================= */

/** Create an offscreen render target usable as both a pass destination and a texture. */
VgxmTarget *vgxm_target_create(const VgxmTargetDesc *desc);

/** Destroy an offscreen render target (safely deferred until GPU frames retire). */
void vgxm_target_destroy(VgxmTarget *target);

/** Borrow the sampleable VgxmTexture backing a target's color surface. */
const VgxmTexture *vgxm_target_texture(const VgxmTarget *target);

/** Query offscreen target dimensions. */
void vgxm_target_size(const VgxmTarget *target, uint32_t *out_w, uint32_t *out_h);

/**
 * Begin a render pass targeting `target`, or pass NULL for the native 960x544 swapchain.
 * When `clear` is non-NULL and clear_color or clear_depth is true, issues a fast fullscreen clear
 * (requires a clear shader registered via vgxm_set_clear_shaders() or runtime Cg enabled).
 */
VgxmResult vgxm_begin_pass(VgxmTarget *target, const VgxmClear *clear);

/** End the active render pass (issues sceGxmEndScene). */
VgxmResult vgxm_end_pass(void);

/**
 * Optional: supply precompiled clear vertex & fragment shaders for vgxm_begin_pass() clears
 * when VITAGXM_ENABLE_RUNTIME_CG is OFF.
 * Vertex shader: `float2 a_pos : POSITION; out float4 o_pos : POSITION;`
 * Fragment shader: `uniform float4 u_color; out float4 o_col : COLOR;`
 */
VgxmResult vgxm_set_clear_shaders(const VgxmShader *vert, const VgxmShader *frag);

/* =========================================================================
 * Static Buffers & Per-Frame Transient Ring
 * ========================================================================= */

/** Allocate a resident GPU buffer (static VBO or IBO) in CDRAM or LPDDR. */
VgxmBuffer *vgxm_buffer_create(const VgxmBufferDesc *desc);

/** Copy bytes into a resident GPU buffer. Caller ensures GPU is not reading the overwritten range. */
VgxmResult vgxm_buffer_update(VgxmBuffer *buf, size_t offset, const void *data, size_t bytes);

/** Return CPU-writable GPU-mapped pointer to a static buffer. */
void *vgxm_buffer_ptr(const VgxmBuffer *buf);

/** Return buffer size in bytes. */
size_t vgxm_buffer_size(const VgxmBuffer *buf);

/** Destroy a resident GPU buffer (safely deferred until in-flight GPU frames finish). */
void vgxm_buffer_destroy(VgxmBuffer *buf);

/**
 * Allocate temporary vertex/index bytes from the current frame's triple-buffered LPDDR ring.
 * Valid until vgxm_end_frame() for the current frame. Returns NULL on overflow.
 */
void *vgxm_alloc_transient(size_t bytes, size_t align);

/* =========================================================================
 * Textures
 * ========================================================================= */

/** Create a GPU texture in CDRAM or LPDDR (optional initial level-0 upload). */
VgxmTexture *vgxm_texture_create(const VgxmTextureDesc *desc);

/** Upload/replace mip level `mip` (0 = base level). */
VgxmResult vgxm_texture_update(VgxmTexture *tex, uint32_t mip, const void *pixels, size_t bytes);

/** Configure texture filtering and wrap modes. */
void vgxm_texture_set_sampler(VgxmTexture *tex, VgxmFilter min_f, VgxmFilter mag_f,
                              VgxmWrap wrap_u, VgxmWrap wrap_v);

/** Destroy a texture (safely deferred until in-flight GPU frames finish). */
void vgxm_texture_destroy(VgxmTexture *tex);

/** Access the underlying SceGxmTexture for advanced raw interop. */
const SceGxmTexture *vgxm_texture_raw(const VgxmTexture *tex);

/* =========================================================================
 * Shaders & Precompiled Shader Banks (.gxb)
 * ========================================================================= */

/** Load a binary shader bank produced by tools/vgxm_pack_bank.py (e.g. "app0:shaders.gxb"). */
VgxmBank *vgxm_bank_load_file(const char *path);

/** Load a binary shader bank from an existing memory buffer (copied internally). */
VgxmBank *vgxm_bank_load_mem(const void *data, size_t bytes);

/** Destroy a loaded shader bank (previously created VgxmShaders remain valid). */
void vgxm_bank_destroy(VgxmBank *bank);

/** Look up a precompiled .gxp shader by stem name in `bank` and register it with SceGxm. */
VgxmShader *vgxm_bank_get_shader(const VgxmBank *bank, const char *name, VgxmShaderStage stage);

/** Create a shader directly from raw precompiled .gxp bytes (copied internally). */
VgxmShader *vgxm_shader_from_gxp(const void *gxp_bytes, size_t gxp_size, VgxmShaderStage stage);

/**
 * Compile a Cg shader at runtime via vitaShaRK / SceShaccCg.
 * Requires VITAGXM_ENABLE_RUNTIME_CG=ON and desc.enable_runtime_cg=true.
 * If `cache_path` is non-NULL, loads cached .gxp bytes if present or saves compiled bytes there.
 */
VgxmShader *vgxm_shader_from_cg(const char *cg_source, size_t cg_len,
                                VgxmShaderStage stage, const char *cache_path);

/** Destroy a shader and unregister it from SceGxmShaderPatcher. */
void vgxm_shader_destroy(VgxmShader *shader);

/** Look up a uniform or vertex attribute parameter by name (returns NULL if absent). */
const SceGxmProgramParameter *vgxm_shader_param(const VgxmShader *shader, const char *name);

/* =========================================================================
 * Pipelines, State & Drawing
 * ========================================================================= */

/** Populate a VgxmPipelineDesc with sensible defaults (LEQUAL depth, no cull, UCHAR4 output). */
void vgxm_pipeline_desc_defaults(VgxmPipelineDesc *desc);

/** Create a patched vertex+fragment pipeline (all shader patching happens up front here). */
VgxmPipeline *vgxm_pipeline_create(const VgxmPipelineDesc *desc);

/** Destroy a pipeline (safely deferred). */
void vgxm_pipeline_destroy(VgxmPipeline *pipe);

/** Bind a pipeline (vertex program, fragment program, depth & cull state). */
void vgxm_bind_pipeline(const VgxmPipeline *pipe);

/** Set viewport in top-left pixel coordinates (handles Vita NDC Y-flip automatically). */
void vgxm_set_viewport(float x, float y, float w, float h, float zmin, float zmax);

/** Set scissor clip rectangle in top-left pixel coordinates. */
void vgxm_set_scissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h);

/** Bind a GPU-mapped vertex stream pointer (from vgxm_buffer_ptr() or vgxm_alloc_transient()). */
void vgxm_bind_vertex_stream(uint32_t stream_index, const void *ptr);

/** Bind a texture to a fragment texture unit (0..15). */
void vgxm_bind_texture(uint32_t unit, const VgxmTexture *tex);

/** Reserve the default uniform buffer for the currently bound vertex or fragment program. */
void *vgxm_reserve_vertex_uniforms(void);
void *vgxm_reserve_fragment_uniforms(void);

/** Write float values into a reserved uniform buffer for `param` (safe no-op if param == NULL). */
void vgxm_uniform_set_floats(void *uniform_buf, const SceGxmProgramParameter *param,
                             const float *values, uint32_t float_count);

/** Issue an indexed draw call using a GPU-mapped index pointer (static or transient). */
void vgxm_draw_indexed(VgxmPrimitive prim, VgxmIndexType index_type,
                       const void *indices, uint32_t index_count);

/** Issue a non-indexed draw call using VitaGXM's sequential 16-bit index buffer (<= 65536 verts). */
void vgxm_draw(VgxmPrimitive prim, uint32_t first_vertex, uint32_t vertex_count);

/* =========================================================================
 * Raw SceGxm Escape Hatch
 * ========================================================================= */

SceGxmContext       *vgxm_raw_context(void);
SceGxmShaderPatcher *vgxm_raw_patcher(void);

#ifdef __cplusplus
}
#endif

#endif /* VITAGXM_H */
