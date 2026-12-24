# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.16)
project(vitagxm_video_yuv C)

include("${VITASDK}/share/vita.cmake" REQUIRED)

add_executable(vitagxm_video_yuv main.c)
set_target_properties(vitagxm_video_yuv PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_options(vitagxm_video_yuv PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(vitagxm_video_yuv PRIVATE VitaGXM::VitaGXM SceCtrl_stub)

vita_create_self(vitagxm_video_yuv.self vitagxm_video_yuv)
vita_create_vpk(VitaGXM_VideoYUV.vpk VGXM00005 vitagxm_video_yuv.self
    VERSION 01.50
    NAME "VitaGXM Video YUV"
)
