# VitaGXM

**A clean-room, MIT-licensed, native `SceGxm` 3D graphics library for the PlayStation Vita** — built directly on VitaSDK's `psp2/gxm.h` with **zero OpenGL / `vitaGL` dependencies**, designed to drop seamlessly into C and C++ Vita ports (console decomps, static recomps, custom 3D engines, and native homebrew).

> [!IMPORTANT]
> **Credits & Clean-Room Ethics Statement**
>
> **Founder & Inspiration:** This project exists because of [Rinnegatamante](https://x.com/Rinnegatamante), whose pioneering PS Vita graphics work (`vitaGL`, `vitaShaRK`, and countless Vita homebrew libraries) founded and inspired modern PS Vita porting.
>
> **100% Clean-Room & Anti-Slop Stance:** **VitaGXM contains ZERO code taken from `vitaGL` or `VitaRender`.** It is not an OpenGL wrapper or a license-laundered clone — it is an original, non-OpenGL native `SceGxm` C11 library written from scratch against VitaSDK's documented `SceGxm` headers. Stealing or laundering other developers' years of work through pure slop is an awful thing to do and hurts the entire homebrew community.

---

## Why VitaGXM?

PS Vita homebrew has long had `libvita2d` (2D sprites only) and raw `SceGxm` (verbose console-level setup), with no lightweight, modern, MIT-licensed **"Citro3D for Vita"** in between.

**VitaGXM** handles all of the error-prone `SceGxm` boilerplate while preserving direct console-hardware control:

- **Zero external dependencies by default:** Links *only* stock VitaSDK stubs (`SceGxm_stub`, `SceDisplay_stub`, `SceKernelDmacMgr_stub`, `SceSysmodule_stub`, `SceLibKernel_stub`) when using precompiled `.gxp` shader banks.
- **Explicit CDRAM & LPDDR memory pools:** Free-list suballocators with alignment, block coalescing, automatic `CDRAM → LPDDR` spillover, and a frame-delayed deferred-destruction ring so GPU-in-flight resources never corrupt or crash.
- **Static VBO/IBO + triple-buffered transient ring:** Put static geometry in fast CDRAM (`vgxm_buffer_create`) and stream dynamic per-frame geometry via zero-`malloc` bump allocations (`vgxm_alloc_transient`).
- **Multi-resolution offscreen render targets (FBOs):** Render 3D worlds at `544×312` / `640×528` / `720×408` (or GameCube/PS2 EFB passes) into `VgxmTarget`, then sample them directly as textures in the native `960×544` HUD/swapchain pass.
- **Precompiled `.gxb` shader banks + optional runtime Cg:** Pack offline `.gxp` shaders with `tools/vgxm_pack_bank.py` (FNV-1a binary-searched table, 16-byte aligned payloads) via one CMake call (`vitagxm_pack_shaders()`), or enable optional runtime Cg compilation (`VITAGXM_ENABLE_RUNTIME_CG=ON`) with automatic `.gxp` disk caching.
- **Upfront patched pipelines:** Blend presets + custom `SceGxmBlendInfo`, depth test/write/func, culling, MSAA, and vertex attribute layouts are patched once in `vgxm_pipeline_create()` — zero mid-frame shader patcher stalls.
- **Raw `SceGxm` escape hatch:** `vgxm_raw_context()` and `vgxm_raw_patcher()` remain available whenever a port needs custom low-level `sceGxm*` calls.

---

## Seamless Integration (CMake)

### Option 1: `FetchContent` (Recommended)
```cmake
include(FetchContent)
FetchContent_Declare(
    VitaGXM
    GIT_REPOSITORY https://github.com/hypnomalice/VitaGXM.git
    GIT_TAG        main
)
FetchContent_MakeAvailable(VitaGXM)

target_link_libraries(my_vita_port PRIVATE VitaGXM::VitaGXM)
```

### Option 2: `add_subdirectory()` (Git submodule)
```cmake
add_subdirectory(third_party/VitaGXM)
target_link_libraries(my_vita_port PRIVATE VitaGXM::VitaGXM)
```

### Option 3: Install into `$VITASDK` (`find_package`)
```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$VITASDK/arm-vita-eabi"
cmake --build build
cmake --install build
```
Then in any Vita project:
```cmake
find_package(VitaGXM REQUIRED)
target_link_libraries(my_vita_port PRIVATE VitaGXM::VitaGXM)
```

### Packing Precompiled `.gxp` Shaders
```cmake
vitagxm_pack_shaders(
    OUTPUT  "${CMAKE_BINARY_DIR}/shaders.gxb"
    SHADERS shader_v.gxp shader_f.gxp
)
```
Load at runtime with zero `libshacccg.suprx` requirement:
```c
VgxmBank   *bank = vgxm_bank_load_file("app0:shaders.gxb");
VgxmShader *vs   = vgxm_bank_get_shader(bank, "shader_v", VGXM_STAGE_VERTEX);
VgxmShader *fs   = vgxm_bank_get_shader(bank, "shader_f", VGXM_STAGE_FRAGMENT);
```

---

## Minimal 3D Frame Quickstart

```c
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_math.h>

VgxmDesc desc;
vgxm_desc_defaults(&desc);
vgxm_init(&desc);

// Create static CDRAM VBO/IBO, textures, shaders, and pipelines once...

while (running) {
    vgxm_begin_frame();

    VgxmClear clear = { .clear_color = true, .r = 0.08f, .g = 0.12f, .b = 0.22f, .a = 1.0f,
                        .clear_depth = true, .depth = 1.0f };
    vgxm_begin_pass(NULL, &clear); // NULL = native 960x544 swapchain (or pass a VgxmTarget*)

    vgxm_bind_pipeline(my_pipe);
    vgxm_bind_vertex_stream(0, vgxm_buffer_ptr(my_vbo));
    vgxm_bind_texture(0, my_tex);

    void *vu = vgxm_reserve_vertex_uniforms();
    vgxm_uniform_set_floats(vu, u_mvp, mvp.m, 16);

    vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(my_ibo), index_count);

    vgxm_end_pass();
    vgxm_end_frame();
}

vgxm_shutdown();
```

See [examples/01_textured_cube/main.c](examples/01_textured_cube/main.c) for a complete Vita VPK example rendering a lit textured 3D cube into both an offscreen `320×184` FBO and the `960×544` swapchain.

---

## Optional Runtime Cg Compilation

If your port dynamically generates Cg shaders at runtime (e.g., GameCube TEV or PS2 GS), enable:
```sh
-DVITAGXM_ENABLE_RUNTIME_CG=ON -DVITAGXM_VITASHARK_PREFIX=/path/to/vitashark
```
This optionally links [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) (`LGPL-3.0`) and [SceShaccCgExt](https://github.com/bythos14/SceShaccCgExt) (`GPL-3.0`) so `vgxm_shader_from_cg()` can compile Cg source on-device and cache the resulting `.gxp` files to disk. Note that enabling those optional libraries brings their respective `LGPL-3.0` / `GPL-3.0` terms into your final VPK; keeping `VITAGXM_ENABLE_RUNTIME_CG=OFF` keeps **VitaGXM** purely MIT with zero external dependencies.

---

## Building Examples

```sh
cmake -S . -B build-examples -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DVITAGXM_ENABLE_RUNTIME_CG=ON \
  -DVITAGXM_VITASHARK_PREFIX=/path/to/vitashark \
  -DVITAGXM_BUILD_EXAMPLES=ON
cmake --build build-examples
```

---

## License

**VitaGXM** itself is released under the [MIT License](LICENSE).
