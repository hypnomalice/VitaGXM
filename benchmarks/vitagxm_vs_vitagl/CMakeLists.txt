# SPDX-License-Identifier: MIT
# Reproducible 1,032-draw hardware benchmark: VitaGXM (pure MIT) vs vitaGL.
# Build from WSL / Linux with VitaSDK:
#   cmake -B build -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake \
#         -DVITA_RENDERER_SDK=/path/to/vitagl-prefix
#   cmake --build build -j
cmake_minimum_required(VERSION 3.16)
project(vitagxm_vs_vitagl C CXX)

if(NOT DEFINED VITASDK)
    set(VITASDK "$ENV{VITASDK}")
endif()
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_RENDERER_SDK "/home/sophie/.cache/nier-vita/tools/renderer-sdk"
    CACHE PATH "Prefix containing libvitaGL.a, libvitashark.a, libSceShaccCgExt.a, libmathneon.a")

set(VITAGXM_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(VITAGXM_ENABLE_RUNTIME_CG OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../.." "${CMAKE_CURRENT_BINARY_DIR}/vitagxm")

# --- Benchmark A: VitaGXM (pure MIT, precompiled .gxb shaders) ---
set(BENCH_SHADER_BANK "${CMAKE_CURRENT_BINARY_DIR}/bench_shaders.gxb")
vitagxm_pack_shaders(
    OUTPUT "${BENCH_SHADER_BANK}"
    SHADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/../../examples/01_textured_cube/shaders/cube_v.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../examples/01_textured_cube/shaders/cube_f.gxp"
)
add_custom_target(bench_shaders DEPENDS "${BENCH_SHADER_BANK}")

add_executable(bench_vitagxm bench_vitagxm.c)
add_dependencies(bench_vitagxm bench_shaders)
target_compile_options(bench_vitagxm PRIVATE -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -O3 -fno-math-errno)
target_link_libraries(bench_vitagxm PRIVATE VitaGXM::VitaGXM ScePower_stub SceCtrl_stub m)
vita_create_self(bench_vitagxm.self bench_vitagxm)
vita_create_vpk(Bench_VitaGXM.vpk VGXMB1001 bench_vitagxm.self
    VERSION 01.00
    NAME "Bench VitaGXM"
    FILE "${CMAKE_CURRENT_BINARY_DIR}/bench_shaders.gxb" shaders.gxb
)

# --- Benchmark B: vitaGL (identical workload, Cg shaders, same pools & clocks) ---
if(EXISTS "${VITA_RENDERER_SDK}/lib/libvitaGL.a")
    add_executable(bench_vitagl bench_vitagl.c)
    target_include_directories(bench_vitagl PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/../../include"
        "${VITA_RENDERER_SDK}/include"
    )
    target_compile_options(bench_vitagl PRIVATE -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -O3 -fno-math-errno)
    target_link_libraries(bench_vitagl PRIVATE
        -Wl,--start-group
            "${VITA_RENDERER_SDK}/lib/libvitaGL.a"
            "${VITA_RENDERER_SDK}/lib/libvitashark.a"
            "${VITA_RENDERER_SDK}/lib/libSceShaccCgExt.a"
            "${VITA_RENDERER_SDK}/lib/libmathneon.a"
            stdc++
            m
        -Wl,--end-group
        taihen_stub
        SceShaccCg_stub
        SceKernelDmacMgr_stub
        SceGxm_stub
        SceDisplay_stub
        SceCommonDialog_stub
        SceAppUtil_stub
        SceSysmodule_stub
        ScePower_stub
        SceCtrl_stub
        SceAppMgr_stub
    )
    vita_create_self(bench_vitagl.self bench_vitagl UNSAFE)
    vita_create_vpk(Bench_VitaGL.vpk VGXMB1002 bench_vitagl.self
        VERSION 01.00
        NAME "Bench vitaGL"
    )
endif()
