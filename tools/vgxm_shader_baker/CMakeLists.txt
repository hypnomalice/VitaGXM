# SPDX-License-Identifier: MIT
# VitaGXM On-Device .cg -> .gxp Shader Baker
# Optional developer tool: compiles ux0:data/vgxm_baker/in/*.cg into ux0:data/vgxm_baker/out/*.gxp
# on a PS Vita using vitaShaRK so shipping games can stay 100% pure-MIT (VITAGXM_ENABLE_RUNTIME_CG=OFF).
cmake_minimum_required(VERSION 3.16)
project(vgxm_shader_baker C)

if(NOT DEFINED VITASDK)
    set(VITASDK "$ENV{VITASDK}")
endif()
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITAGXM_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(VITAGXM_ENABLE_RUNTIME_CG ON CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../.." "${CMAKE_CURRENT_BINARY_DIR}/vitagxm")

add_executable(vgxm_shader_baker main.c)
set_target_properties(vgxm_shader_baker PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_options(vgxm_shader_baker PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(vgxm_shader_baker PRIVATE VitaGXM::VitaGXM SceCtrl_stub SceNet_stub SceNetCtl_stub)

vita_create_self(vgxm_shader_baker.self vgxm_shader_baker UNSAFE)
vita_create_vpk(VitaGXM_ShaderBaker.vpk VGXMB0002 vgxm_shader_baker.self
    VERSION 01.50
    NAME "VitaGXM Shader Baker"
)
