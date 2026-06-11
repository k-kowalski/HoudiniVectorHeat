cmake_minimum_required(VERSION 3.15)

if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

project(HoudiniVectorHeat LANGUAGES CXX)

if(NOT DEFINED ENV{HFS})
    message(FATAL_ERROR "Set HFS to your Houdini install path before configuring, for example D:/SideFX/h19.5")
endif()

if(MSVC)
    # Houdini's Windows HDK libraries are built against the DLL CRT. Force the
    # same runtime for third-party targets, including Debug, to avoid CRT link
    # mismatches when geometry-central is built in the same tree.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
endif()

list(APPEND CMAKE_PREFIX_PATH "$ENV{HFS}/toolkit/cmake")
find_package(Houdini REQUIRED)

set(_default_geometry_central_dir "${CMAKE_CURRENT_LIST_DIR}/geometry-central")
if(NOT EXISTS "${_default_geometry_central_dir}/CMakeLists.txt")
    set(_default_geometry_central_dir "${CMAKE_CURRENT_LIST_DIR}/../geometry-central")
endif()

set(GEOMETRY_CENTRAL_DIR "${_default_geometry_central_dir}" CACHE PATH
    "Path to a geometry-central checkout")

if(NOT EXISTS "${GEOMETRY_CENTRAL_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "Could not find geometry-central. Set -DGEOMETRY_CENTRAL_DIR=/path/to/geometry-central "
        "or add it as a submodule at HoudiniVectorHeat/geometry-central.")
endif()

set(library_name HoudiniVectorHeat)
set(HVH_DSO_OUTPUT_DIR "" CACHE PATH
    "Optional output directory for the compiled Houdini DSO. Defaults to Houdini's user dso directory.")

add_library(${library_name} SHARED
    src/SOP_HoudiniVectorHeat.C
)

add_subdirectory("${GEOMETRY_CENTRAL_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/geometry-central")

target_link_libraries(${library_name}
    PRIVATE
        Houdini
        geometry-central
)

target_compile_features(${library_name} PRIVATE cxx_std_17)

if(HVH_DSO_OUTPUT_DIR)
    houdini_configure_target(${library_name} INSTDIR "${HVH_DSO_OUTPUT_DIR}")
else()
    houdini_configure_target(${library_name})
endif()
