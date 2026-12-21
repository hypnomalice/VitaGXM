# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.16)
project(vitagxm_hw_selftest C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITAGXM_ENABLE_RUNTIME_CG ON CACHE BOOL "" FORCE)
set(VITAGXM_VALIDATION ON CACHE BOOL "" FORCE)
set(VITAGXM_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../.." "${CMAKE_CURRENT_BINARY_DIR}/vitagxm")

add_executable(hw_selftest main.c)
set_target_properties(hw_selftest PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_options(hw_selftest PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(hw_selftest PRIVATE VitaGXM::VitaGXM)

vita_create_self(hw_selftest.self hw_selftest UNSAFE)
vita_create_vpk(VitaGXM_SelfTest.vpk VGXMT0001 hw_selftest.self
    VERSION 01.00
    NAME "VitaGXM HW SelfTest"
)
