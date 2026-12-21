<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/logo_dark.png">
    <source media="(prefers-color-scheme: light)" srcset="docs/logo_light.png">
    <img alt="VitaGXM — Native SceGxm" src="docs/logo_dark.png" width="460">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/hypnomalice/VitaGXM/actions/workflows/build.yml"><img src="https://github.com/hypnomalice/VitaGXM/actions/workflows/build.yml/badge.svg" alt="VitaSDK CI"></a>
</p>

**A clean-room, MIT-licensed, native `SceGxm` 3D graphics library for the PlayStation Vita** — built directly on [VitaSDK](https://github.com/vitasdk)'s `psp2/gxm.h` with **zero OpenGL / `vitaGL` dependencies**, designed to drop seamlessly into C and C++ Vita ports (console decomps, static recomps, custom 3D engines, and native homebrew).

> [!IMPORTANT]
> **Credits & Clean-Room Ethics Statement**
>
> **Founder & Inspiration:** This project exists because of [Rinnegatamante](https://x.com/Rinnegatamante), whose pioneering PS Vita graphics work (`vitaGL`, `vitaShaRK`, and countless Vita homebrew libraries) founded and inspired modern PS Vita porting.
>
> **Built On:** [VitaSDK](https://github.com/vitasdk) (`vitasdk/vita-headers`, `vitasdk/vita-toolchain`) and its open-source PS Vita headers and stub libraries. See [THIRD_PARTY.md](THIRD_PARTY.md) for full attribution and license details.
>
> **100% Clean-Room Stance:** **VitaGXM contains ZERO code taken from `vitaGL` or `VitaRender`.** It is not an OpenGL wrapper or a license-laundered clone — it is an original, non-OpenGL native `SceGxm` C11 library written from scratch against VitaSDK's documented `SceGxm` headers. Stealing or laundering other developers' years of work through pure slop is an awful thing to do and hurts the entire homebrew community.

---

## Scope, Caveats & When to Use VitaGXM

- **Not an OpenGL / `vitaGL` replacement:** VitaGXM is **not** meant to replace OpenGL or `vitaGL`, and existing OpenGL/GLES ports will not compile against it unchanged. It is an explicit, native `SceGxm` library (similar to `Citro3D` on the 3DS) intended specifically for **new ports, console decomps/recomps, emulators, custom engines, and native homebrew where targeting `SceGxm` directly is a better fit than emulating OpenGL**.
- **Offline vs. starter vs. on-device shader baking:** No open-source desktop `.cg -> .gxp` compiler exists for PowerVR SGX543 USSE bytecode yet. In **Pure-MIT mode** (`VITAGXM_ENABLE_RUNTIME_CG=OFF`, default), you can start building 3D apps **immediately on PC** using the embedded pre-baked starter shader bank (`<vitagxm/vitagxm_starter.h>` — unlit, vertex-color, Blinn-Phong lit, 32-bone skinned, cubemap skybox, and HDR post-FX), or write your own Vita `.cg` shaders, bake them **once** on your dev Vita with [tools/vgxm_shader_baker/](tools/vgxm_shader_baker/) into `.gxp` binaries, and pack them into a `.gxb` bank via `vitagxm_pack_shaders()`. End users always get a 100% MIT binary with instant startup, zero stutter, and **no `libshacccg.suprx` required**. If your port synthesizes shaders dynamically at runtime (e.g., GameCube TEV), opt into `VITAGXM_ENABLE_RUNTIME_CG=ON` + `vgxm_shader_from_cg_cached()` (see [THIRD_PARTY.md](THIRD_PARTY.md) for the `GPL-3.0` notice on that optional mode).
- **Native `SceGxm` hardware rules:** `SceGxm` limits each render target to `<= 8` scenes per frame (validated & clamped by VitaGXM), and calling `vgxm_reserve_*_uniforms()` allocates a fresh uninitialized uniform block (write all active uniforms for that stage after reserving, or skip reserving if unchanged).

👉 **New to VitaGXM? Start with the full step-by-step [Developer Workflow Guide (docs/WORKFLOW.md)](docs/WORKFLOW.md).**

---

## Real PS Vita Hardware Showcase (`960x544` Native Captures)

Captured directly on retail PS Vita hardware via `vgxm_save_screenshot_bmp()` (100% pure-MIT builds, zero `vitaGL`, zero runtime `libshacccg.suprx`):

**Built-In Opt-In Splash Intro (`vgxm_play_intro(NULL)` — 100% pure-MIT, skippable, zero permanent VRAM):**

![VitaGXM Minimalist Splash Intro](docs/screenshots/00_intro_splash.png)

| 01 — Textured Cube + Offscreen FBO PiP | 02 — Feature Stress (322 Draws + Swizzle Check) |
|---|---|
| ![Textured Cube + Offscreen FBO](docs/screenshots/01_textured_cube.png) | ![Feature Stress](docs/screenshots/02_feature_stress.png) |
| **03 — Two-Pass `DF32M` Shadow Mapping** | **04 — Pure-MIT 2D Batcher (808 Quads / 4 Draws)** |
| ![Two-Pass Shadow Mapping](docs/screenshots/03_shadow_mapping.png) | ![2D Sprite Batcher](docs/screenshots/04_2d_sprites.png) |

| **05 — Official Pure-MIT Dear ImGui `v1.91.6` Backend** | **06 — Built-In `720x408->960x544` Scaling + 1-Line Profiler HUD** |
|---|---|
| ![VitaGXM Dear ImGui Pure-MIT Demo](docs/screenshots/05_dear_imgui.png) | ![Scaled Pass + Native Profiler HUD](docs/screenshots/06_scaled_profiler_hud.png) |

---

## Hardware Self-Test Suite (`17/17 PASS` on Retail Vita)

[tests/hw_selftest/](tests/hw_selftest/) (`VGXMT0001`) verifies core `SceGxm` paths via automated GPU pixel readback on real PS Vita hardware:
- `TEST1_SWIZZLE`: PowerVR SGX543 Morton texture swizzle bit-order (`PASS`)
- `TEST2_P8_PALETTE`: `VGXM_TEX_P8_RGBA` 8-bit indexed texture + live `vgxm_texture_set_palette()` swap (`PASS`)
- `TEST3_RGBA16F_HDR`: `VGXM_COLOR_RGBA16F` offscreen FBO preserving HDR `>1.0` float values across passes (`PASS`)
- `TEST4_UBOS`: Explicit vertex `BUFFER[0]` + fragment `BUFFER[0]` Uniform Buffer Objects (`PASS`)
- `TEST5_INSTANCED`: `vgxm_draw_instanced()` with per-instance `SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT` stream (`PASS`)
- `TEST6_MSAA_4X`: `4x MSAA` offscreen render target + hardware resolve (`PASS`)
- `TEST7_DXT1_3_5`: `DXT1`, `DXT3`, and `DXT5` linear block upload with automatic 4x4-block SGX543 Morton swizzling (`PASS`)
- `TEST8_PVRT4`: `VGXM_TEX_PVRT4` PVRTC 4bpp hardware texture decoding (`PASS`)
- `TEST9_SWIZZLED_MIPMAPS`: 5-level swizzled mipmap chain (`mip 0..4` sampled via `tex2Dlod`) (`PASS`)
- `TEST10_VERTEX_TEXTURE`: Vertex texture fetch via `vgxm_bind_vertex_texture()` (`PASS`)
- `TEST11_NONINDEXED_LARGE`: Non-indexed `vgxm_draw()` across `70,002` vertices (`>65,535` stream chunking) (`PASS`)
- `TEST12_PRESERVE_DEPTH_AND_ALLOC`: Multi-pass `preserve_depth` persistence + 120-frame continuous alloc/destroy leak check (`0` leaked bytes, `0` validation errors) (`PASS`)
- `TEST13_CUBEMAP`: 6-face swizzled cubemap (`+X,-X,+Y,-Y,+Z,-Z`) sampled via `texCUBE` (`PASS`)
- `TEST14_MIP_FILTER_LOD_BIAS`: Hardware mipmap filter toggle and `lod_bias` register readback (`PASS`)
- `TEST15_YUV420_P2_P3_ZERO_COPY`: Hardware BT.601 YUV420 CSC on NV12 (`P2`), I420 (`P3`), and zero-copy `vgxm_texture_wrap_external()` / `set_external_data()` frame swaps (`PASS`)
- `TEST16_STARTER_BANK_SKINNED`: Embedded pre-baked MIT starter shader bank (`11/11` shaders loaded + 32-bone UBO skeletal skinning + Blinn-Phong shading) (`PASS`)
- `TEST17_RES_SCALE_AND_HUD`: Dynamic `720x408 -> 960x544` internal resolution scaling + `vgxm_begin_native_pass(true)` + 1-line `vgxm_debug_draw_hud()` + leak-free restore to `960x544` (`PASS`)

---

## Features (`v1.4.0` — Batteries Included)

- **100% pure MIT with zero external dependencies by default:** Links *only* stock VitaSDK stubs (`SceGxm_stub`, `SceDisplay_stub`, `SceKernelDmacMgr_stub`, `SceSysmodule_stub`, `SceCtrl_stub`, `SceLibKernel_stub`). Includes `CMake FetchContent` and `pkg-config` (`vitagxm.pc`) support.
- **Pre-baked pure-MIT starter shader bank (`<vitagxm/vitagxm_starter.h>`):** `vgxm_starter_bank_open()` provides 11 hardware-baked 3D shaders from memory (`unlit_tex`, `vcolor`, `lit_phong`, 32-bone `skinned_lit`, `skybox_cube`, and HDR/vignette `post_fx` — source in [shaders/starter/](shaders/starter/)) so PC and Vita3K devs can build full 3D apps on day one with zero shader baking (strips to `0` bytes when unused).
- **Built-in internal resolution scaling:** Set `VgxmDesc.render_width` / `render_height` (or call `vgxm_set_render_resolution()` at runtime) to render heavy 3D scenes at sub-native resolution (e.g. `720x408` or `640x368`) with automatic bilinear upscaling to `960x544`, plus `vgxm_begin_native_pass(true)` for crisp native-resolution HUD/UI overlays on top.
- **Fast native submission:** Pass-level **driver state shadowing**, **UBO binding** (`vgxm_bind_*_ubo`), and **pre-resolved `VgxmUniform` direct writes** (`vgxm_uniform_write_fast`).
- **O(1) segregated-bin GPU allocator + hardware DMAC:** 24-bin CDRAM & LPDDR heaps with immediate physical coalescing, automatic `CDRAM -> LPDDR` spillover, 4-frame deferred GPU destruction, and `sceDmacMemcpy` for large static transfers (`>= 16 KiB`).
- **Static VBO/IBO + triple-buffered transient ring:** Fast CDRAM buffers (`vgxm_buffer_create`) plus zero-stall per-frame bump allocations (`vgxm_alloc_transient`).
- **Complete texture, cubemap, YUV video & FBO support:**
  - 2D formats: `RGBA8`, `RGB565`, `RGBA4444`, `RGBA5551`, `U8`, `L8A8`, `DXT1`, `DXT3`, `DXT5`, `PVRT2`, `PVRT4`, `P8_RGBA` (with dynamic `vgxm_texture_set_palette`), `RGBA16F`, `R16F`.
  - **Hardware YUV420 video textures:** `YUV420P2` (NV12 BT.601/BT.709 for `SceAvPlayer`), `YVU420P2` (NV21), and `YUV420P3` (I420 BT.601/BT.709 for `ffmpeg`) with `vgxm_set_yuv_profile()` and zero-copy `vgxm_texture_wrap_external()` / `vgxm_texture_set_external_data()`.
  - **Cubemaps & mipmap control:** `vgxm_texture_create_cube()` (`+X,-X,+Y,-Y,+Z,-Z`), `vgxm_texture_set_mip_filter()`, and `vgxm_texture_get_lod_bias()`.
  - Automatic CPU **PowerVR SGX543 Morton swizzling**, `vgxm_texture_update_rect()`, and 2x2 box-filter `vgxm_texture_generate_mipmaps()`.
  - Offscreen `VgxmTarget` FBOs supporting `RGBA8`, `RGB565`, `RGBA16F` (HDR), `R16F`, `4x MSAA`, **depth-only sampleable `DF32M` shadow maps**, multi-scene `preserve_depth` persistence, hardware tile depth/stencil clears, and mid-pass scissored `vgxm_clear()`.
- **Built-in 2D batcher, 1-line C11 Profiler HUD & official Dear ImGui backend:** Pure-MIT `<vitagxm/vitagxm_2d.h>` batched quads/sprites + bitmap font, `<vitagxm/vitagxm_debug.h>` (`vgxm_debug_draw_hud()` live FPS/VRAM/draw-call overlay with zero C++ deps), plus [backends/imgui_impl_vitagxm.cpp](backends/imgui_impl_vitagxm.cpp) for drop-in Dear ImGui UI.
- **NEON-accelerated math (`<vitagxm/vitagxm_math.h>`):** ARMv7 NEON 4x4 matrix multiply, vector transform, `[0, 1]` SceGxm projections, and 6-plane frustum culling.
- **Precompiled `.gxb` shader banks + On-Device Shader Baker + optional cached runtime Cg:** Pack offline `.gxp` shaders via `vitagxm_pack_shaders()`, bake `.cg -> .gxp` once on a dev Vita with [tools/vgxm_shader_baker/](tools/vgxm_shader_baker/), or opt into `VITAGXM_ENABLE_RUNTIME_CG=ON` with 1-line hash-keyed disk caching (`vgxm_shader_from_cg_cached`).
- **Opt-in minimalist splash intro (`vgxm_play_intro`):** 1-line built-in pure-MIT WipEout-inspired OLED splash, skippable by default, releases 100% of its temporary GPU memory before returning (strips to `0` bytes via `--gc-sections` when unused).
- **Safe tear-free screenshots & validation layer:** Built-in `vgxm_save_screenshot_bmp()` plus `-DVITAGXM_VALIDATION=ON` error callbacks.

---

## Documentation & Companions
- **[End-to-End Developer Workflow & Caveats (docs/WORKFLOW.md)](docs/WORKFLOW.md)** *(start here!)*
- **[API Reference (docs/API.md)](docs/API.md)**
- **[Migration Guide: `vitaGL` / `libvita2d` / raw `SceGxm` (docs/MIGRATION.md)](docs/MIGRATION.md)**
- **[Official Dear ImGui Backend (backends/README.md)](backends/README.md)**
- **[On-Device `.cg -> .gxp` Shader Baker (tools/vgxm_shader_baker/README.md)](tools/vgxm_shader_baker/README.md)**
- **[Changelog (CHANGELOG.md)](CHANGELOG.md)**
- **[Third-Party Credits & Licensing (THIRD_PARTY.md)](THIRD_PARTY.md)**

---

## Seamless Integration (CMake)

### Option 1: `FetchContent` (Recommended)
```cmake
include(FetchContent)
FetchContent_Declare(
    VitaGXM
    GIT_REPOSITORY https://github.com/hypnomalice/VitaGXM.git
    GIT_TAG        v1.4.0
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
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$VITASDK/arm-vita-eabi"
cmake --build build -j
cmake --install build
```
Then in any Vita project:
```cmake
find_package(VitaGXM 1.4 REQUIRED)
target_link_libraries(my_vita_port PRIVATE VitaGXM::VitaGXM)
```

---

## Pure-MIT Examples

All 4 examples build cleanly with stock VitaSDK alone (`VITAGXM_ENABLE_RUNTIME_CG=OFF`). Press `SELECT` in any demo to capture a `960x544` BMP to `ux0:data/vitagxm_shots/`, or `START` to exit:
1. **[examples/01_textured_cube](examples/01_textured_cube)** (`VGXM00001`): Swizzled textured 3D cube rendered into an offscreen `320x184` FBO and `960x544` swapchain with a live PiP quad and 2D HUD.
2. **[examples/02_feature_stress](examples/02_feature_stress)** (`VGXM00002`): Hardware self-test & stress benchmark verifying SGX543 Morton swizzling via GPU readback, `vgxm_texture_update_rect()` streaming, depth-only shadow FBO, stencil, wireframe, depth bias, per-channel color masks, mid-pass scissored clears, and 320+ draws/frame at locked 60 FPS.
3. **[examples/03_shadow_mapping](examples/03_shadow_mapping)** (`VGXM00003`): Two-pass real-time shadow-mapped 3D scene (`512x512` `DF32M` shadow map + mipmapped swizzled floor & orbiting cubes).
4. **[examples/04_2d_sprites](examples/04_2d_sprites)** (`VGXM00004`): Pure-MIT 2D scrolling tilemap + 250 animated sprites (800+ batched quads/frame) using `<vitagxm/vitagxm_2d.h>` with zero custom shaders.

```sh
cmake -S . -B build-examples -DCMAKE_BUILD_TYPE=Release -DVITAGXM_BUILD_EXAMPLES=ON
cmake --build build-examples -j
```

---

## Optional Runtime Cg Compilation

If your port dynamically generates Cg shaders at runtime (e.g., GameCube TEV or PS2 GS), opt in via:
```sh
-DVITAGXM_ENABLE_RUNTIME_CG=ON -DVITAGXM_VITASHARK_PREFIX=/path/to/vitashark
```
This optionally links [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) (`LGPL-3.0`) and [SceShaccCgExt](https://github.com/bythos14/SceShaccCgExt) (`GPL-3.0`) for `vgxm_shader_from_cg()` and `vgxm_shader_from_cg_cached()`. See [THIRD_PARTY.md](THIRD_PARTY.md) for the `GPL-3.0` binary distribution notice when enabling this optional mode; keeping `VITAGXM_ENABLE_RUNTIME_CG=OFF` keeps **VitaGXM** 100% MIT.

---

## License

**VitaGXM** is licensed under the [MIT License](LICENSE). See [THIRD_PARTY.md](THIRD_PARTY.md) for platform and optional dependency credits.
