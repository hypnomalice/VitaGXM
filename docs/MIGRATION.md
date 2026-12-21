# Migrating to VitaGXM

## 1. Moving from `vitaGL` / OpenGL ES

VitaGXM is **not** an OpenGL wrapper — it maps directly to `SceGxm` concepts so you avoid OpenGL state validation, client-array copies, and mid-frame shader patcher stalls.

| OpenGL / `vitaGL` | VitaGXM 1.0 | Notes |
|---|---|---|
| `vglInitWithCustomSizes(...)` | `vgxm_desc_defaults(&d); vgxm_init(&d);` | Explicit CDRAM/LPDDR pool sizes + transient ring |
| `glGenBuffers` + `glBufferData(STATIC)` | `vgxm_buffer_create(&desc)` | Lives in CDRAM by default; `vgxm_buffer_ptr()` is GPU-mapped |
| `glBufferData(DYNAMIC)` every frame | `vgxm_alloc_transient(bytes, 16)` | Zero-stall triple-buffered LPDDR ring |
| `glGenFramebuffers` + color/depth | `vgxm_target_create(&td)` | Supports `depth_only`, `depth_sampleable`, `preserve_depth`, `RGBA16F` |
| `glUseProgram` + `glBlendFunc` + `glColorMask` + `glVertexAttribPointer` | `vgxm_pipeline_create(&pd)` + `vgxm_bind_pipeline(pipe)` | Blend, color mask, and vertex layout are patched once up front |
| `glDepthFunc` / `glDepthMask` / `glCullFace` / `glStencilFunc` | `vgxm_set_depth_state` / `vgxm_set_cull` / `vgxm_set_stencil_state` | Cheap state-shadowed register writes (no shader repatching) |
| `glUniform4fv` / `glUniformMatrix4fv` | `vgxm_reserve_*_uniforms()` + `vgxm_uniform_write_fast()` or `vgxm_bind_*_ubo()` | Write all active uniforms on each reserve; reuse across draws if unchanged |
| `glClear(...)` | Pass `VgxmClear` to `vgxm_begin_pass()` or call `vgxm_clear()` mid-pass | Depth/stencil clear at pass start is zero-cost in tile hardware |
| `vglSwapBuffers(GL_FALSE)` | `vgxm_end_pass(); vgxm_end_frame();` | Automatically rotates swapchain & deferred free slots |

### Key Gotchas When Porting from OpenGL
1. **Clip-space Z is `[0, 1]`**, not `[-1, 1]`. Use `vgxm_mat4_perspective()` / `vgxm_mat4_ortho()` or remap `z = z * 0.5 + 0.5`.
2. **FBO UVs are top-down (`v = 0` at top)**, matching standard images — remove OpenGL's upside-down FBO Y-flips.
3. **Multiple passes on the same FBO in one frame:** Set `VgxmTargetDesc.scenes_per_frame` high enough (default `4`) and set `preserve_depth = true` if later passes need the earlier pass's depth buffer.

---

## 2. Moving from `libvita2d`

If you only need 2D sprites, rectangles, tilemaps, and debug text (or want to combine 2D HUDs with 3D rendering in the same pass):

| `libvita2d` | VitaGXM 1.0 (`<vitagxm/vitagxm_2d.h>`) |
|---|---|
| `vita2d_init()` | `vgxm_init(&d); vgxm_2d_init();` |
| `vita2d_start_drawing()` | `vgxm_begin_frame(); vgxm_begin_pass(NULL, &clr); vgxm_2d_begin();` |
| `vita2d_draw_rectangle(...)` | `vgxm_2d_rect(x, y, w, h, vgxm_rgba8(r, g, b, a));` |
| `vita2d_draw_texture_part(...)` | `vgxm_2d_sprite(tex, x, y, w, h, u0, v0, u1, v1, color);` |
| `vita2d_pgf_draw_textf(...)` | `vgxm_2d_printf(x, y, scale, color, "FPS: %.1f", fps);` |
| `vita2d_end_drawing(); vita2d_swap_buffers();` | `vgxm_2d_end(); vgxm_end_pass(); vgxm_end_frame();` |

Unlike `libvita2d`, VitaGXM automatically batches up to 1,024 quads per texture into a single GPU draw call and lets you mix 3D passes, offscreen FBOs, and 2D overlays freely.

---

## 3. Moving from Raw `SceGxm`

VitaGXM removes ~800 lines of error-prone boilerplate (ring buffers, USSE memory mapping, swapchain sync objects, tiled depth alignment, shader patcher setup, deferred GPU destruction, Morton swizzling, and state shadowing) while keeping full escape hatches:
- `vgxm_raw_context()` returns `SceGxmContext *`
- `vgxm_raw_patcher()` returns `SceGxmShaderPatcher *`
- `vgxm_texture_raw(tex)` returns `const SceGxmTexture *`
- Call `vgxm_flush_state_cache()` after issuing direct `sceGxmSet*` calls so VitaGXM's state shadow cache stays synchronized.
