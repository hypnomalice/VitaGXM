# VitaGXM

[![VitaSDK CI](https://github.com/hypnomalice/VitaGXM/actions/workflows/build.yml/badge.svg)](https://github.com/hypnomalice/VitaGXM/actions/workflows/build.yml)

**A clean-room, MIT-licensed, native `SceGxm` 3D graphics library for the PlayStation Vita** — built directly on [VitaSDK](https://github.com/vitasdk)'s `psp2/gxm.h` with **zero OpenGL / `vitaGL` dependencies**, designed to drop seamlessly into C and C++ Vita ports (console decomps, static recomps, custom 3D engines, and native homebrew).

> [!IMPORTANT]
> **Credits & Clean-Room Ethics Statement**
>
> **Founder & Inspiration:** This project exists because of [Rinnegatamante](https://x.com/Rinnegatamante), whose pioneering PS Vita graphics work (`vitaGL`, `vitaShaRK`, and countless Vita homebrew libraries) founded and inspired modern PS Vita porting.
>
> **Built On:** [VitaSDK](https://github.com/vitasdk) (`vitasdk/vita-headers`, `vitasdk/vita-toolchain`) and its open-source PS Vita headers and stub libraries. See [THIRD_PARTY.md](THIRD_PARTY.md) for full attribution and license details.
>
> **100% Clean-Room & Anti-Slop Stance:** **VitaGXM contains ZERO code taken from `vitaGL` or `VitaRender`.** It is not an OpenGL wrapper or a license-laundered clone — it is an original, non-OpenGL native `SceGxm` C11 library written from scratch against VitaSDK's documented `SceGxm` headers. Stealing or laundering other developers' years of work through pure slop is an awful thing to do and hurts the entire homebrew community.

---

## Features (`v1.0.0`)

- **100% pure MIT with zero external dependencies by default:** Links *only* stock VitaSDK stubs (`SceGxm_stub`, `SceDisplay_stub`, `SceKernelDmacMgr_stub`, `SceSysmodule_stub`, `SceLibKernel_stub`). Embedded pure-MIT clear and 2D shaders (source in [shaders/](shaders/)) let clears, 2D HUDs, and all 4 examples build and run out of the box with stock VitaSDK alone.
- **Fast native submission:** Pass-level **driver state shadowing** (skips redundant program, texture, stream, depth, cull, stencil, bias, viewport, and scissor writes), **UBO binding** (`vgxm_bind_*_ubo`), and **pre-resolved `VgxmUniform` direct writes** (`vgxm_uniform_write_fast`).
- **O(1) segregated-bin GPU allocator + hardware DMAC:** 24-bin CDRAM & LPDDR heaps with immediate physical coalescing, automatic `CDRAM → LPDDR` spillover, 4-frame deferred GPU destruction, and `sceDmacMemcpy` for large static transfers (`>= 16 KiB`).
- **Static VBO/IBO + triple-buffered transient ring:** Fast CDRAM buffers (`vgxm_buffer_create`) plus zero-stall per-frame bump allocations (`vgxm_alloc_transient`) for dynamic geometry and UBOs.
- **Complete texture & FBO support:**
  - `RGBA8`, `RGB565`, `RGBA4444`, `RGBA5551`, `U8`, `L8A8`, `DXT1`, `DXT3`, `DXT5`, `PVRT2`, `PVRT4`, `P8_RGBA` (with dynamic `vgxm_texture_set_palette`), `RGBA16F`, and `R16F`.
  - Automatic CPU **PowerVR SGX543 Morton swizzling** (hardware readback verified), `vgxm_texture_update_rect()`, and 2×2 box-filter `vgxm_texture_generate_mipmaps()`.
  - Offscreen `VgxmTarget` FBOs supporting `RGBA8`, `RGB565`, `RGBA16F` (HDR), `R16F`, **depth-only sampleable `DF32M` shadow maps**, multi-scene `preserve_depth` persistence, hardware tile depth/stencil clears, and mid-pass scissored `vgxm_clear()`.
- **Full GPU state & geometry:** Blend presets + custom `SceGxmBlendInfo` + per-channel `VgxmColorMask`, two-sided stencil, depth bias, wireframe/point modes, line width, instanced drawing (`vgxm_draw_instanced`), vertex textures, and >65K non-indexed draws.
- **Built-in 2D sprite & debug font batcher (`<vitagxm/vitagxm_2d.h>`):** Pure-MIT batched quads/sprites (up to 1,024 quads/draw) + crisp 5×7 ASCII bitmap debug font (`vgxm_2d_printf`).
- **NEON-accelerated math (`<vitagxm/vitagxm_math.h>`):** ARMv7 NEON 4×4 matrix multiply, vector transform, `[0, 1]` SceGxm projections, and 6-plane frustum culling.
- **Precompiled `.gxb` shader banks + optional cached runtime Cg:** Pack offline `.gxp` shaders via `vitagxm_pack_shaders()`, or opt into `VITAGXM_ENABLE_RUNTIME_CG=ON` with 1-line hash-keyed disk caching (`vgxm_shader_from_cg_cached`).
- **Validation layer (`-DVITAGXM_VALIDATION=ON`):** Optional error callback catching `scenes_per_frame` overflow, index-source mismatches, out-of-bounds updates, and transient exhaustion loudly.

---

## Documentation
- **[API Reference (docs/API.md)](docs/API.md)**
- **[Migration Guide: `vitaGL` / `libvita2d` / raw `SceGxm` (docs/MIGRATION.md)](docs/MIGRATION.md)**
- **[Third-Party Credits & Licensing (THIRD_PARTY.md)](THIRD_PARTY.md)**

---

## Seamless Integration (CMake)

### Option 1: `FetchContent` (Recommended)
```cmake
include(FetchContent)
FetchContent_Declare(
    VitaGXM
    GIT_REPOSITORY https://github.com/hypnomalice/VitaGXM.git
    GIT_TAG        v1.0.0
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
find_package(VitaGXM 1.0 REQUIRED)
target_link_libraries(my_vita_port PRIVATE VitaGXM::VitaGXM)
```

---

## Pure-MIT Examples

All 4 examples build cleanly with stock VitaSDK alone (`VITAGXM_ENABLE_RUNTIME_CG=OFF`):
1. **[examples/01_textured_cube](examples/01_textured_cube)** (`VGXM00001`): Swizzled textured 3D cube rendered into an offscreen `320×184` FBO and `960×544` swapchain with a live PiP quad and 2D HUD.
2. **[examples/02_feature_stress](examples/02_feature_stress)** (`VGXM00002`): Hardware self-test & stress benchmark verifying SGX543 Morton swizzling via GPU readback, `vgxm_texture_update_rect()` streaming, depth-only shadow FBO, stencil, wireframe, depth bias, per-channel color masks, mid-pass scissored clears, and 320+ draws/frame at locked 60 FPS.
3. **[examples/03_shadow_mapping](examples/03_shadow_mapping)** (`VGXM00003`): Two-pass real-time shadow-mapped 3D scene (`512×512` `DF32M` shadow map + mipmapped swizzled floor & orbiting cubes).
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
