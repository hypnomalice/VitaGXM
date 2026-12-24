# VitaGXM On-Device & LAN Remote `.cg -> .gxp` Shader Baker

VitaGXM ships **100% pure-MIT** when built with `VITAGXM_ENABLE_RUNTIME_CG=OFF` (precompiled `.gxp` shaders packed into `.gxb` banks via `vitagxm_pack_shaders()`).

This optional developer utility compiles your `.cg` shaders on your dev PS Vita into validated `.gxp` binaries so your shipping game stays **100% MIT** with instant startup, zero shader stutter, and **zero `libshacccg.suprx` required for end users**.

## Mode 1: 1-Command LAN Remote Baking (Recommended, `v1.5.0+`)

1. Launch **VitaGXM Shader Baker** (`VGXMB0002`) on your PS Vita. It prints its LAN IP and listens on **TCP port `9099`**.
2. From your PC, compile, cache, and pack shaders directly over Wi-Fi:
   ```bash
   # Verify connection
   python3 tools/bake_remote.py --host <VITA_IP> --ping

   # Compile shaders and pack a .gxb bank in one command
   python3 tools/bake_remote.py --host <VITA_IP> \
       --out build/gxp --pack assets/shaders.gxb shaders/*.cg
   ```
3. Or integrate directly into CMake via `vitagxm_compile_shaders()` (auto-detects local `psp2cgc` or `VITAGXM_BAKER_HOST=<VITA_IP>`):
   ```cmake
   vitagxm_compile_shaders(OUTPUT_VAR MY_GXPS SHADERS shaders/my_v.cg shaders/my_f.cg)
   vitagxm_pack_shaders(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/shaders.gxb" SHADERS ${MY_GXPS})
   ```

## Mode 2: Offline Batch Folder (`ux0:data/vgxm_baker/`)

1. Copy `.cg` sources into `ux0:data/vgxm_baker/in/` (`*_v.cg` / `*_vs.cg` / `*_vert.cg` for vertex, `*_f.cg` / `*_fs.cg` / `*_frag.cg` for fragment).
2. Launch **VitaGXM Shader Baker**. Validated `.gxp` binaries are written to `ux0:data/vgxm_baker/out/` with a log in `ux0:data/vgxm_baker/log.txt`.

## Building `VitaGXM_ShaderBaker.vpk`

```bash
cmake -S tools/vgxm_shader_baker -B build-baker \
  -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake \
  -DVITAGXM_VITASHARK_PREFIX=/path/to/vitashark-prefix
cmake --build build-baker -j
```
