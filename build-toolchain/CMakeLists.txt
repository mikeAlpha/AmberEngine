cmake_minimum_required(VERSION 3.10)
project(AmberEngine C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(AMBER_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/AmberSceneTools.cmake")

add_subdirectory("${AMBER_ROOT}/Engine" "${CMAKE_BINARY_DIR}/Engine")

set(AMBER_PROJECT "TheDepths" CACHE STRING "Amber game project directory")
if(NOT AMBER_PROJECT MATCHES "^[A-Za-z][A-Za-z0-9_]*$")
    message(FATAL_ERROR "AMBER_PROJECT must be a C++ identifier starting with a letter.")
endif()
if(NOT EXISTS "${AMBER_ROOT}/${AMBER_PROJECT}/CMakeLists.txt")
    message(FATAL_ERROR "Project '${AMBER_PROJECT}' does not have a CMakeLists.txt.")
endif()
add_subdirectory("${AMBER_ROOT}/${AMBER_PROJECT}" "${CMAKE_BINARY_DIR}/${AMBER_PROJECT}")

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_custom_target(amber_project_assets)
    if(TARGET export_assets)
        add_dependencies(amber_project_assets export_assets)
    endif()
endif()

message(STATUS "======================================")
message(STATUS " Building AmberEngine ")
message(STATUS " Configuration: ${CMAKE_BUILD_TYPE}")
message(STATUS " Compiler: ${CMAKE_CXX_COMPILER_ID}")
message(STATUS "======================================")