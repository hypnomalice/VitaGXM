# VitaGXM End-to-End Developer Workflow

This guide walks you from an empty VitaSDK project to a shipping, pure-MIT PS Vita `.vpk` using **VitaGXM**, covering shader baking, CMake setup, common porting patterns, hardware gotchas, and licensing.

---

## 1. Mental Model & Honest Caveats (Read First)

Before adopting VitaGXM, make sure it matches what you are building:

1. **VitaGXM is NOT an OpenGL / `vitaGL` replacement.**
   - It is an explicit, native `SceGxm` graphics library (similar in philosophy to **Citro3D** on the 3DS) intended for projects where targeting `SceGxm` directly is a better fit than emulating OpenGL.
   - If you have an existing OpenGL/GLES codebase and do not want to write a renderer backend, `vitaGL` (or OpenGL) is what that codebase expects — VitaGXM will not compile `glBegin`/`glDrawArrays` calls unchanged.
   - If you are writing a **new Vita port backend** (console decomp/recomp, custom engine, LÖVE2D/Godot/SDL backend, emulator, or native homebrew), VitaGXM gives you native `SceGxm` control without rewriting swapchain, allocator, swizzle, or shader-patcher boilerplate.

2. **How Shaders Work (Two Modes):**
   - **Recommended — Pure-MIT Precompiled Mode (`VITAGXM_ENABLE_RUNTIME_CG=OFF`, default):**
     - **Fastest start (zero Vita baking needed):** Include `<vitagxm/vitagxm_starter.h>` and call `vgxm_starter_bank_open()` to immediately load 11 hardware-baked MIT 3D shaders (`unlit_tex`, `vcolor`, `lit_phong`, 32-bone `skinned_lit`, `skybox_cube`, and HDR/vignette `post_fx`) straight from memory — works on PC and Vita3K on day one.
     - **Custom shaders:** Write standard Vita Cg shaders (`*_v.cg` / `*_f.cg`), **bake them once on your dev Vita** using [tools/vgxm_shader_baker/](../tools/vgxm_shader_baker/) (`VitaGXM_ShaderBaker.vpk`), commit the tiny `.gxp` binaries (400–800 bytes each), and pack them into `shaders.gxb` in CMake.
     - **Result for end users:** 100% MIT binary, instant startup, zero shader stutter, and **no `libshacccg.suprx` required**.
   - **Optional — Runtime Cg Mode (`VITAGXM_ENABLE_RUNTIME_CG=ON`):**
     - For ports that synthesize hundreds of dynamic shader permutations at runtime (e.g., GameCube GX/TEV).
     - Links optional `vitaShaRK` (`LGPL-3.0`) + `SceShaccCgExt` (`GPL-3.0`), requires `ur0:data/libshacccg.suprx` on the user's Vita, and uses `vgxm_shader_from_cg_cached()` to cache compiled `.gxp` binaries on `ux0:data/` automatically.
     - **License note:** Enabling `VITAGXM_ENABLE_RUNTIME_CG=ON` makes the combined linked binary subject to `GPL-3.0` distribution terms (see [THIRD_PARTY.md](../THIRD_PARTY.md)).

3. **Hardware Limits Inherited from `SceGxm` / PowerVR SGX543:**
   - **Render target scenes/frame:** `SceGxm` caps `scenesPerFrame` at **`8`** per render target (`vgxm_target_create()` clamps and reports a validation warning if exceeded).
   - **Default uniform buffers are fresh per reserve:** Calling `vgxm_reserve_vertex_uniforms()` or `vgxm_reserve_fragment_uniforms()` allocates a brand-new, uninitialized block in the command ring for that draw. Always write **every** uniform used by that stage after reserving; if none changed on the same bound pipeline, skip reserving to reuse the previous block.
   - **Non-blocking screenshots:** Never run external screen-capture plugins while `sceGxm` is actively submitting frames — call `vgxm_save_screenshot_bmp()` between frames instead.

---

## 2. Step-by-Step Project Setup

### Step 1: Add VitaGXM in `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.16)
project(my_vita_game C)

include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)
include(FetchContent)

FetchContent_Declare(
    VitaGXM
    GIT_REPOSITORY https://github.com/hypnomalice/VitaGXM.git
    GIT_TAG        v1.4.0
)
# Optional during development: catch misuse loudly via vgxm_set_error_callback()
set(VITAGXM_VALIDATION ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(VitaGXM)

# Pack precompiled .gxp shaders into a single binary shader bank (.gxb)
set(MY_SHADER_BANK "${CMAKE_CURRENT_BINARY_DIR}/shaders.gxb")
vitagxm_pack_shaders(
    OUTPUT "${MY_SHADER_BANK}"
    SHADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/mesh_v.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/mesh_f.gxp"
)
add_custom_target(my_shaders DEPENDS "${MY_SHADER_BANK}")

add_executable(my_vita_game main.c)
add_dependencies(my_vita_game my_shaders)
target_link_libraries(my_vita_game PRIVATE VitaGXM::VitaGXM SceCtrl_stub)

vita_create_self(my_vita_game.self my_vita_game)
vita_create_vpk(MyVitaGame.vpk MYGM00001 my_vita_game.self
    VERSION 01.00
    NAME "My Vita Game"
    FILE "${MY_SHADER_BANK}" "shaders.gxb"
)
```

Build with stock VitaSDK alone:
```sh
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

---

### Step 2: Write & Bake Your Shaders (Pure-MIT Workflow)

1. Write your Cg vertex and fragment shaders (note Vita Cg conventions: row-vector `mul(float4(pos, 1.0f), u_mvp)`, explicit `: TEXUNIT0` on samplers, `: POSITION` / `: COLOR` semantics):

   **`shaders/mesh_v.cg`:**
   ```hlsl
   void main(
       float3 a_pos,
       float2 a_uv,
       uniform float4x4 u_mvp,
       out float4 o_pos : POSITION,
       out float2 o_uv  : TEXCOORD0
   ) {
       o_pos = mul(float4(a_pos, 1.0f), u_mvp);
       o_uv  = a_uv;
   }
   ```

   **`shaders/mesh_f.cg`:**
   ```hlsl
   float4 main(
       float2 v_uv : TEXCOORD0,
       uniform sampler2D u_tex : TEXUNIT0,
       uniform float4 u_tint
   ) : COLOR {
       return tex2D(u_tex, v_uv) * u_tint;
   }
   ```

2. Build [tools/vgxm_shader_baker/](../tools/vgxm_shader_baker/) once on your dev machine (`VitaGXM_ShaderBaker.vpk`, requires `vitaShaRK` on your dev machine/Vita only) and install it on your dev Vita.
3. Copy `mesh_v.cg` and `mesh_f.cg` to `ux0:data/vgxm_baker/in/` on your Vita and launch **VitaGXM Shader Baker**:
   - Vertex suffixes recognized automatically: `*_v.cg`, `*_vs.cg`, `*_vert.cg`, `*.vert.cg`
   - Fragment suffixes recognized automatically: `*_f.cg`, `*_fs.cg`, `*_frag.cg`, `*.frag.cg`
4. Copy the validated `.gxp` binaries back from `ux0:data/vgxm_baker/out/` into your repo's `shaders/` folder (check `ux0:data/vgxm_baker/log.txt` if any shader failed to compile).
5. Rebuild your game — `vitagxm_pack_shaders()` packs all `.gxp` files into `shaders.gxb` automatically, and your shipped VPK stays **100% pure MIT**.

---

### Step 3: Minimal Game Loop Skeleton (`main.c`)

```c
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>
#include <vitagxm/vitagxm_math.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>

static void on_vgxm_error(VgxmResult code, const char *where, const char *msg) {
    printf("[VitaGXM ERR %d] %s: %s\n", (int)code, where, msg);
}

int main(void) {
    vgxm_set_error_callback(on_vgxm_error);

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.cdram_pool_bytes = 48u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 24u * 1024u * 1024u;
    if (vgxm_init(&desc) != VGXM_OK) sceKernelExitProcess(1);
    vgxm_play_intro(NULL); /* Optional 1-line minimalist splash (skippable, frees all VRAM) */
    vgxm_2d_init();

    /* 1. Load precompiled pure-MIT shaders */
    VgxmBank   *bank = vgxm_bank_load_file("app0:shaders.gxb");
    VgxmShader *vs   = vgxm_bank_get_shader(bank, "mesh_v", VGXM_STAGE_VERTEX);
    VgxmShader *fs   = vgxm_bank_get_shader(bank, "mesh_f", VGXM_STAGE_FRAGMENT);
    vgxm_bank_destroy(bank);

    /* 2. Build patched pipeline once at startup (zero runtime shader patching!) */
    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader   = vs;
    pd.fragment_shader = fs;
    pd.attrib_count    = 2u;
    pd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,                 SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    pd.attribs[1] = (VgxmVertexAttrib){ "a_uv",  0, 3u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.stream_count = 1u;
    pd.streams[0]   = (VgxmVertexStream){ 5u * sizeof(float), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    pd.cull         = VGXM_CULL_CW;
    VgxmPipeline *pipe = vgxm_pipeline_create(&pd);

    /* 3. Resolve fast uniform handles once */
    VgxmUniform u_mvp  = vgxm_shader_uniform(vs, "u_mvp");
    VgxmUniform u_tint = vgxm_shader_uniform(fs, "u_tint");

    /* 4. Create static buffers / textures (swizzled=true auto Morton-swizzles on upload) */
    // VgxmBuffer  *vbo = vgxm_buffer_create(...);
    // VgxmBuffer  *ibo = vgxm_buffer_create(...);
    // VgxmTexture *tex = vgxm_texture_create(...);

    /* 5. Main frame loop */
    for (;;) {
        SceCtrlData ctrl = {0};
        sceCtrlPeekBufferPositive(0, &ctrl, 1);
        if (ctrl.buttons & SCE_CTRL_START) break;

        vgxm_begin_frame();

        VgxmClear clr = { true, 0.06f, 0.09f, 0.16f, 1.0f, true, 1.0f, false, 0 };
        vgxm_begin_pass(NULL, &clr); /* NULL = native 960x544 swapchain */

        vgxm_bind_pipeline(pipe);
        // vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        // vgxm_bind_texture(0u, tex);
        // void *vu = vgxm_reserve_vertex_uniforms();
        // vgxm_uniform_write_fast(vu, u_mvp, mvp.m, 16u);
        // void *fu = vgxm_reserve_fragment_uniforms();
        // vgxm_uniform_write_fast(fu, u_tint, tint, 4u);
        // vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), index_count);

        /* Built-in pure-MIT 2D telemetry HUD */
        VgxmStats st;
        vgxm_get_stats(&st);
        vgxm_2d_begin();
        vgxm_2d_printf(16.0f, 16.0f, 1.5f, vgxm_rgba8(240, 245, 255, 255),
                       "DRAWS:%u  CPU:%.2fMS  CDRAM:%uKB",
                       st.draws, st.frame_cpu_ms, st.cdram_used_bytes / 1024u);
        vgxm_2d_end();

        vgxm_end_pass();
        vgxm_end_frame();
    }

    vgxm_wait_idle();
    vgxm_2d_shutdown();
    vgxm_pipeline_destroy(pipe);
    vgxm_shader_destroy(fs);
    vgxm_shader_destroy(vs);
    vgxm_shutdown();
    sceKernelExitProcess(0);
}
```

---

## 3. Common Porting Patterns

| Porting Need | VitaGXM API to Use | Notes |
|---|---|---|
| **Static level / character meshes** | `vgxm_buffer_create()` (`VGXM_MEM_CDRAM`) | Uses `sceDmacMemcpy` automatically for uploads `>= 16 KiB`. |
| **Per-frame dynamic meshes / particles / UI** | `vgxm_alloc_transient(bytes, 16)` | Triple-buffered LPDDR bump ring; zero `malloc`, zero GPU stalls. |
| **Standard `.dds` compressed textures** | `VGXM_TEX_DXT1` / `DXT3` / `DXT5` (`pre_swizzled = false`) | Automatically 4×4-block Morton-swizzled for SGX543. Set `pre_swizzled = true` for pre-swizzled `.gxt` data. |
| **PVRTC textures** | `VGXM_TEX_PVRT2` / `VGXM_TEX_PVRT4` | Natively twiddled by spec; copied directly to GPU memory. |
| **PS2 / Retro paletted CLUT textures** | `VGXM_TEX_P8_RGBA` + `vgxm_texture_set_palette()` | Native SGX543 hardware palette lookup (4× less VRAM than RGBA8). |
| **Shadow maps (depth-only)** | `VgxmTargetDesc` with `depth_only = true, depth_sampleable = true` | `DF32M` linear depth target; `vgxm_begin_pass()` clears all tiles cleanly. Sample via `vgxm_target_depth_texture()`. |
| **Multi-pass EFB / PS2 GS rendering** | `VgxmTargetDesc` with `preserve_depth = true` | Preserves depth across multiple `vgxm_begin_pass()` calls (`scenes_per_frame <= 8`). |
| **HDR bloom / tone mapping** | `VGXM_COLOR_RGBA16F` + `SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4` | Preserves `>1.0` floating-point color values across passes. |
| **Large uniform blocks / skinning matrices** | `vgxm_bind_vertex_ubo(0, gpu_ptr)` / `vgxm_bind_fragment_ubo()` | Pair with Cg `uniform float4 ... : BUFFER[0]`, backed by `vgxm_alloc_transient()`. |
| **Live port debugger / tweak UI** | [backends/imgui_impl_vitagxm.cpp](../backends/imgui_impl_vitagxm.cpp) | Add `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS` for Dear ImGui `v1.91+`. |

---

## 4. Debugging & Performance Checklist

1. **Enable `-DVITAGXM_VALIDATION=ON` during development** and register `vgxm_set_error_callback()`. It catches out-of-pass calls, `scenes_per_frame` overflows, index-source mismatches, out-of-bounds `update_rect`, and transient ring exhaustion immediately.
2. **Watch `VgxmStats` every frame:**
   - `transient_peak_bytes`: if it nears `desc.transient_bytes_per_slot`, increase `transient_bytes_per_slot` in `vgxm_init()`.
   - `redundant_skips`: confirms state shadowing is working (sort draws by pipeline and texture to maximize skips).
   - `cdram_used_bytes` / `lpddr_used_bytes`: verify steady-state memory does not grow across level loads (all `*_destroy()` calls are safely deferred 4 frames until GPU completion).
   - `display_errors`: should always remain `0`.
3. **Skip redundant uniform reserves:** If 50 draws in a row use the same bound pipeline and same fragment uniforms, reserve & write fragment uniforms once before the loop — `SceGxm` keeps the last reserved block active until you call `vgxm_reserve_fragment_uniforms()` again.
4. **Capture screenshots safely:** Bind a debug button (e.g., `SELECT`) to `vgxm_save_screenshot_bmp("ux0:data/mygame/shot.bmp")` after `vgxm_end_frame()`.

---

## 5. Pre-Release Licensing Checklist

- **Shipping with `VITAGXM_ENABLE_RUNTIME_CG=OFF` (default):**
  - Your VPK links **only** stock VitaSDK stubs + MIT VitaGXM.
  - Include VitaGXM's [LICENSE](../LICENSE) notice and your own license. Zero GPL/LGPL obligations and zero `libshacccg.suprx` requirement for users.
- **Shipping with `VITAGXM_ENABLE_RUNTIME_CG=ON`:**
  - Your VPK links `vitaShaRK` (`LGPL-3.0`) and `SceShaccCgExt` (`GPL-3.0`), so the distributed VPK must comply with `GPL-3.0` (source availability + license notice) and users must have `ur0:data/libshacccg.suprx` installed. See [THIRD_PARTY.md](../THIRD_PARTY.md).
