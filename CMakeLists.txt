cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

# The ONE place the version lives is mod.json ("version"): CMake reads it from there.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/mod.json" XFC_MOD_JSON)
string(JSON XFC_MOD_VERSION GET "${XFC_MOD_JSON}" version)
string(REGEX REPLACE "^[vV]" "" XFC_MOD_VERSION "${XFC_MOD_VERSION}")
string(REGEX REPLACE "[-+].*$" "" XFC_CMAKE_VERSION "${XFC_MOD_VERSION}")

project(XFrameCounter VERSION ${XFC_CMAKE_VERSION})

file(GLOB SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(${PROJECT_NAME} SHARED ${SOURCES})

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Unzipped SDK")
else()
    message(STATUS "Found Geode: $ENV{GEODE_SDK}")
endif()

# Build codegen locally from the pinned bindings (needed for Geode 4.10 + GD 2.2074)
set(SKIP_BUILDING_CODEGEN OFF CACHE BOOL "" FORCE)

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)
setup_geode_mod(${PROJECT_NAME})
