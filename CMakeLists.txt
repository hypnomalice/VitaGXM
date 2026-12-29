# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.16)

if(DEFINED ENV{VITASDK} AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "VitaSDK toolchain file")
endif()

project(VitaGXM VERSION 1.5.1 LANGUAGES C)

if(NOT VITA)
    message(FATAL_ERROR "VitaGXM requires the PS Vita (VitaSDK) toolchain")
endif()

string(COMPARE EQUAL "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}" VITAGXM_IS_TOP_LEVEL)

option(VITAGXM_ENABLE_RUNTIME_CG "Enable optional runtime Cg compilation via vitaShaRK / SceShaccCg" OFF)
option(VITAGXM_BUILD_EXAMPLES "Build VitaGXM PS Vita example VPKs" OFF)
option(VITAGXM_VALIDATION "Enable extra runtime validation checks and error callbacks" OFF)
set(VITAGXM_VITASHARK_PREFIX "" CACHE PATH "Optional prefix containing include/vitashark.h and lib/libvitashark.a")

add_library(VitaGXM STATIC
    src/vgxm_mem.c
    src/vgxm_context.c
    src/vgxm_target.c
    src/vgxm_buffer.c
    src/vgxm_texture.c
    src/vgxm_shader.c
    src/vgxm_pipeline.c
    src/vgxm_transfer.c
    src/vgxm_query.c
    src/vgxm_deferred.c
    src/vgxm_cmdlist.c
    src/vgxm_2d.c
    src/vgxm_debug.c
    src/vgxm_intro.c
    src/vgxm_starter.c
)
add_library(VitaGXM::VitaGXM ALIAS VitaGXM)

set_target_properties(VitaGXM PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)

target_include_directories(VitaGXM
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_options(VitaGXM PRIVATE
    -Wall -Wextra -Wno-unused-parameter
    -ffunction-sections -fdata-sections
    -mcpu=cortex-a9 -mtune=cortex-a9 -mfpu=neon
    -fomit-frame-pointer -fno-math-errno -fno-trapping-math
)

target_link_libraries(VitaGXM PUBLIC
    SceGxm_stub
    SceDisplay_stub
    SceKernelDmacMgr_stub
    SceSysmodule_stub
    SceCtrl_stub
    SceLibKernel_stub
    m
)

if(VITAGXM_VALIDATION)
    target_compile_definitions(VitaGXM PUBLIC VITAGXM_ENABLE_VALIDATION=1)
endif()

set(VITAGXM_PC_EXTRA_LIBS "")
if(VITAGXM_ENABLE_RUNTIME_CG)
    target_compile_definitions(VitaGXM PUBLIC VITAGXM_HAS_RUNTIME_CG=1)
    set(VITAGXM_PC_EXTRA_LIBS " -lvitashark -lSceShaccCgExt -lSceShaccCg_stub -ltaihen_stub")
    if(VITAGXM_VITASHARK_PREFIX)
        target_include_directories(VitaGXM PRIVATE "${VITAGXM_VITASHARK_PREFIX}/include")
        target_link_libraries(VitaGXM PUBLIC
            "${VITAGXM_VITASHARK_PREFIX}/lib/libvitashark.a"
            "${VITAGXM_VITASHARK_PREFIX}/lib/libSceShaccCgExt.a"
            SceShaccCg_stub
            taihen_stub
        )
    else()
        target_link_libraries(VitaGXM PUBLIC
            vitashark
            SceShaccCgExt
            SceShaccCg_stub
            taihen_stub
        )
    endif()
endif()

include(cmake/VitaGXMShaders.cmake)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

install(TARGETS VitaGXM
    EXPORT VitaGXMTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/vitagxm DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES cmake/VitaGXMShaders.cmake tools/vgxm_pack_bank.py tools/bake_remote.py
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VitaGXM
)
install(EXPORT VitaGXMTargets
    FILE VitaGXMTargets.cmake
    NAMESPACE VitaGXM::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VitaGXM
)
configure_package_config_file(
    cmake/VitaGXMConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/VitaGXMConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VitaGXM
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/VitaGXMConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/VitaGXMConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/VitaGXMConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VitaGXM
)
configure_file(
    cmake/vitagxm.pc.in
    "${CMAKE_CURRENT_BINARY_DIR}/vitagxm.pc"
    @ONLY
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/vitagxm.pc"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)
install(FILES
    shaders/starter/vitagxm_starter.gxb
    DESTINATION ${CMAKE_INSTALL_DATADIR}/VitaGXM
)

if(VITAGXM_BUILD_EXAMPLES AND VITAGXM_IS_TOP_LEVEL)
    add_subdirectory(examples/01_textured_cube)
    add_subdirectory(examples/02_feature_stress)
    add_subdirectory(examples/03_shadow_mapping)
    add_subdirectory(examples/04_2d_sprites)
    add_subdirectory(examples/05_video_yuv)
endif()
