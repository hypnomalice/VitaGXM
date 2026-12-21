# SPDX-License-Identifier: MIT
# Pure-MIT Dear ImGui + VitaGXM Live Hardware Demo (zero vitaGL)
# Build:
#   cmake -B build -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake \
#         -DIMGUI_DIR=/path/to/imgui
#   cmake --build build -j
cmake_minimum_required(VERSION 3.16)
project(vitagxm_imgui_demo C CXX)

if(NOT DEFINED VITASDK)
    set(VITASDK "$ENV{VITASDK}")
endif()
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(IMGUI_DIR "" CACHE PATH "Path to upstream Dear ImGui checkout (containing imgui.h and imgui.cpp)")
if(NOT EXISTS "${IMGUI_DIR}/imgui.cpp")
    message(FATAL_ERROR "Set -DIMGUI_DIR=/path/to/imgui (must contain imgui.cpp and imgui.h)")
endif()

set(VITAGXM_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(VITAGXM_ENABLE_RUNTIME_CG OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../.." "${CMAKE_CURRENT_BINARY_DIR}/vitagxm")

set(IMGUI_CUBE_BANK "${CMAKE_CURRENT_BINARY_DIR}/cube_shaders.gxb")
vitagxm_pack_shaders(
    OUTPUT "${IMGUI_CUBE_BANK}"
    SHADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/../../examples/01_textured_cube/shaders/cube_v.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../examples/01_textured_cube/shaders/cube_f.gxp"
)
add_custom_target(imgui_demo_shaders DEPENDS "${IMGUI_CUBE_BANK}")

add_executable(vitagxm_imgui_demo
    main.cpp
    "${CMAKE_CURRENT_SOURCE_DIR}/../imgui_impl_vitagxm.cpp"
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/imgui_demo.cpp"
)
add_dependencies(vitagxm_imgui_demo imgui_demo_shaders)
set_target_properties(vitagxm_imgui_demo PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(vitagxm_imgui_demo PRIVATE
    "${IMGUI_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/.."
)
target_compile_definitions(vitagxm_imgui_demo PRIVATE IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)
target_compile_options(vitagxm_imgui_demo PRIVATE -O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard)
target_link_libraries(vitagxm_imgui_demo PRIVATE VitaGXM::VitaGXM SceCtrl_stub SceTouch_stub m)

vita_create_self(vitagxm_imgui_demo.self vitagxm_imgui_demo)
vita_create_vpk(VitaGXM_ImGui.vpk VGXM00005 vitagxm_imgui_demo.self
    VERSION 01.00
    NAME "VitaGXM Dear ImGui"
    FILE "${IMGUI_CUBE_BANK}" "shaders.gxb"
)
