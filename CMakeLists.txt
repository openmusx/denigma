# Minimum version of CMake required
cmake_minimum_required(VERSION 3.22)

# Deduplicate archives only when the linker can resolve earlier libraries.
if(POLICY CMP0156)
    cmake_policy(SET CMP0156 NEW)
endif()
if(POLICY CMP0179)
    cmake_policy(SET CMP0179 NEW)
endif()

# Project name and version
project(denigma VERSION 4.0.0)

# Under Emscripten the natural products are the WebAssembly module and nothing
# that has to run on the host, so the defaults flip accordingly.
if(EMSCRIPTEN)
    set(_denigma_default_native OFF)
    set(_denigma_default_wasm ${PROJECT_IS_TOP_LEVEL})
else()
    set(_denigma_default_native ${PROJECT_IS_TOP_LEVEL})
    set(_denigma_default_wasm OFF)
endif()
option(denigma_BUILD_CLI "Build the Denigma command-line application" ${_denigma_default_native})
option(denigma_BUILD_TESTING "Build the Denigma test suite" ${_denigma_default_native})
option(denigma_BUILD_WASM "Build the Denigma WebAssembly module (requires Emscripten)" ${_denigma_default_wasm})
option(denigma_BUILD_GAP_REPORT "Build the Denigma gap report library (JSON serialization of conversion gaps)" ON)
unset(_denigma_default_native)
unset(_denigma_default_wasm)

# Specify C++ standard and minimum macOS version
set(DENIGMA_CXX_STANDARD "23" CACHE STRING "C++ standard used to build Denigma; must be at least 20")
set_property(CACHE DENIGMA_CXX_STANDARD PROPERTY STRINGS 20 23 26)
if(NOT DENIGMA_CXX_STANDARD MATCHES "^[0-9]+$")
    message(FATAL_ERROR "DENIGMA_CXX_STANDARD must be numeric")
endif()
if(DENIGMA_CXX_STANDARD LESS 20)
    message(FATAL_ERROR "DENIGMA_CXX_STANDARD must be at least 20")
endif()
set(CMAKE_CXX_STANDARD ${DENIGMA_CXX_STANDARD})
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(EMSCRIPTEN)
    # Emscripten disables exceptions unless asked at both compile and link time.
    # The language flags reach every compile and compiler-driver link, including
    # the FetchContent dependencies, which is what makes throwing safe throughout.
    #
    # These are WebAssembly's own exceptions. The -fexceptions alternative emulates them by
    # routing every call that might throw through JavaScript, which is far slower. The two
    # cannot be mixed, so no dependency may add -fexceptions.
    # C sources take the flag too, because it also selects how longjmp is implemented.
    string(APPEND CMAKE_C_FLAGS " -fwasm-exceptions")
    string(APPEND CMAKE_CXX_FLAGS " -fwasm-exceptions")
endif()

# Prevent in-source builds
if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(FATAL_ERROR "In-source builds are not allowed. Please use a separate directory for building.\n"
                        "For example:\n"
                        "  cmake -S . -B build\n"
                        "  cmake --build build"
    )
endif()

# Set default build type to Release if not specified
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    #set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build, options are: Debug Release RelWithDebInfo MinSizeRel." FORCE)
    #message(STATUS "No build type specified. Defaulting to Release.")
endif()

if (NOT CMAKE_CONFIGURATION_TYPES) # Only applies to single-config generators
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/${CMAKE_BUILD_TYPE})
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/${CMAKE_BUILD_TYPE})
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/${CMAKE_BUILD_TYPE})
endif()

message(STATUS "C++ Standard: ${DENIGMA_CXX_STANDARD}")
message(STATUS "Build Type: ${CMAKE_BUILD_TYPE}")
message(STATUS "Configution Types: ${CMAKE_CONFIGURATION_TYPES}")
message(STATUS "Generator: ${CMAKE_GENERATOR}")

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 10.15)
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        # Build for both arm64 and x86_64 in Release mode
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures for Release" FORCE)
    else()
        # Use CMAKE_SYSTEM_PROCESSOR for Debug mode to match the current architecture
        if(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
            set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "macOS architecture for Debug" FORCE)
        elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "amd64")
            set(CMAKE_OSX_ARCHITECTURES "x86_64" CACHE STRING "macOS architecture for Debug" FORCE)
        else()
            message(FATAL_ERROR "Unsupported architecture: ${CMAKE_SYSTEM_PROCESSOR}")
        endif()
    endif()
    message(STATUS "macOS Deployment Target: ${CMAKE_OSX_DEPLOYMENT_TARGET}")
    message(STATUS "macOS Architectures: ${CMAKE_OSX_ARCHITECTURES}")
endif()

if(MSVC)
    add_compile_options(/utf-8) # interpret source and execution character sets as UTF-8
    add_compile_options(/Zc:__cplusplus) # force MSVC to report correct c++ version
    add_compile_options(/DNOMINMAX) # do not use min and max macros from Win32
    add_compile_options(/bigobj) # stoopid Microsoft can't handle industrial size without holding its hand
    add_compile_options(/Zc:preprocessor) # so stoopid we have to do this in 2026
endif()

set(DENIGMA_WARNING_OPTIONS "")
if(CMAKE_CXX_COMPILER_ID MATCHES "AppleClang|Clang|GNU")
    list(APPEND DENIGMA_WARNING_OPTIONS -Wall -Wextra -Wpedantic -Werror)
elseif(MSVC)
    list(APPEND DENIGMA_WARNING_OPTIONS /W4 /WX)
endif()

add_compile_definitions(
    DENIGMA_NAME="${PROJECT_NAME}"
    DENIGMA_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    DENIGMA_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    DENIGMA_VERSION_PATCH=${PROJECT_VERSION_PATCH}
    DENIGMA_VERSION="${PROJECT_VERSION}"
)

include(FetchContent)

set(BUILD_SHARED_LIBS OFF)

# Define output directory for executables
set(OUTPUT_DIR "${PROJECT_BINARY_DIR}/build")

#define other directories
set(GENERATED_DIR "${PROJECT_BINARY_DIR}/generated")
set(SMUFL_METADATA_DIR "${CMAKE_CURRENT_LIST_DIR}/smufl")

find_package(Git QUIET)
set(DENIGMA_GIT_COMMIT_CPP "${GENERATED_DIR}/denigma_git_commit.cpp")
add_custom_target(denigma_git_commit ALL
    BYPRODUCTS "${DENIGMA_GIT_COMMIT_CPP}"
    COMMAND "${CMAKE_COMMAND}"
        -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
        -DDENIGMA_GIT_COMMIT_SRC_DIR=${PROJECT_SOURCE_DIR}
        -DDENIGMA_GIT_COMMIT_TEMPLATE=${PROJECT_SOURCE_DIR}/src/core/git_commit.cpp.in
        -DDENIGMA_GIT_COMMIT_OUT=${DENIGMA_GIT_COMMIT_CPP}
        -P "${PROJECT_SOURCE_DIR}/cmake/DenigmaGitCommit.cmake"
    COMMENT "Capturing Denigma git commit"
    VERBATIM
)
set_source_files_properties("${DENIGMA_GIT_COMMIT_CPP}" PROPERTIES GENERATED TRUE)

# Set output directory for compiled executable
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${OUTPUT_DIR})

# Disable building tests for pugixml
set(PUGIXML_BUILD_TESTS OFF CACHE BOOL "Do not build tests for pugixml")
# Fetch pugixml
FetchContent_Declare(
    pugixml
    URL https://github.com/zeux/pugixml/releases/download/v1.16/pugixml-1.16.tar.gz
    URL_HASH SHA256=4cee1ca4aad395170f4c7a07824f3bdd41f28316c6e1e1090a1425b278ec0b4b
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(pugixml)

set(NLOHMANN_JSON_VERSION 3.12.0)
set(JSON_BuildTests OFF CACHE BOOL "Do not build tests for nlohmann_json")
set(JSON_Install ON)
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v${NLOHMANN_JSON_VERSION}/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(nlohmann_json)

# Fetch zlib
set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "Do not build zlib examples")
FetchContent_Declare(
    zlib
    URL https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
    URL_HASH SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
# zlib 1.3.1 always declares a SHARED target, which CMake warns about on
# platforms without shared library support such as Emscripten. Only zlibstatic
# is used below, so scope the developer warning to zlib's own configure rather
# than suppressing it for the whole project.
set(_denigma_saved_dev_warnings "${CMAKE_SUPPRESS_DEVELOPER_WARNINGS}")
set(CMAKE_SUPPRESS_DEVELOPER_WARNINGS ON CACHE INTERNAL "")
FetchContent_MakeAvailable(zlib)
set(CMAKE_SUPPRESS_DEVELOPER_WARNINGS "${_denigma_saved_dev_warnings}" CACHE INTERNAL "")

if(TARGET zlib)
    set_target_properties(zlib PROPERTIES
        EXCLUDE_FROM_ALL TRUE
        EXCLUDE_FROM_DEFAULT_BUILD TRUE
    )
    if(EMSCRIPTEN)
        # Without shared library support the SHARED target becomes a static
        # library named libz.a, the same file zlibstatic produces. Ninja refuses
        # two rules for one output even though the target is never built.
        set_target_properties(zlib PROPERTIES OUTPUT_NAME z_shared)
    endif()
endif()

if(TARGET zlibstatic)
    set(_denigma_zlib_target zlibstatic)
elseif(TARGET zlib)
    set(_denigma_zlib_target zlib)
elseif(TARGET ZLIB::ZLIB)
    set(_denigma_zlib_target ZLIB::ZLIB)
else()
    message(FATAL_ERROR "Unable to determine zlib target name after FetchContent_MakeAvailable(zlib).")
endif()
message(STATUS "Using zlib target: ${_denigma_zlib_target}")

set(_denigma_minizip_sources
    "${zlib_SOURCE_DIR}/contrib/minizip/ioapi.c"
    "${zlib_SOURCE_DIR}/contrib/minizip/unzip.c"
    "${zlib_SOURCE_DIR}/contrib/minizip/zip.c"
)
if(WIN32)
    list(APPEND _denigma_minizip_sources "${zlib_SOURCE_DIR}/contrib/minizip/iowin32.c")
endif()

add_library(denigma_minizip STATIC ${_denigma_minizip_sources})
target_include_directories(denigma_minizip PUBLIC
    "${zlib_SOURCE_DIR}"
    "${zlib_BINARY_DIR}"
    "${zlib_SOURCE_DIR}/contrib/minizip"
)
target_link_libraries(denigma_minizip PUBLIC ${_denigma_zlib_target})

include(cmake/Dependencies.cmake) # GitHub branches/tags for MNX and MUSX

# Define a cache variable for the local Musx C++ DOM path relative to the source directory.
set(MUSX_LOCAL_PATH "" CACHE STRING "Path to local Musx C++ DOM checkout relative to the source directory (if provided)")

if(MUSX_LOCAL_PATH)
    # Combine the source directory with the relative path to get an absolute path.
    get_filename_component(MUSX_LOCAL_PATH_ABS "${PROJECT_SOURCE_DIR}/${MUSX_LOCAL_PATH}" ABSOLUTE)
    if(EXISTS "${MUSX_LOCAL_PATH_ABS}/CMakeLists.txt")
        message(STATUS "Local Musx C++ DOM found at ${MUSX_LOCAL_PATH_ABS}")
        # Set the FetchContent source directory to the computed absolute path.
        set(FETCHCONTENT_SOURCE_DIR_MUSX "${MUSX_LOCAL_PATH_ABS}" CACHE INTERNAL "")
    else()
        message(FATAL_ERROR "Local Musx C++ DOM not found at ${MUSX_LOCAL_PATH_ABS}")
    endif()
else()
    message(STATUS "Using GitHub for MUSX C++ DOM (${MUSXDOM_GIT_TAG_OR_BRANCH})")
endif()

# Temporary for reference and debugging. Pass a config-aware value into the
# musx subproject so it only enables node-name display for Debug builds.
set(MUSX_DISPLAY_NODE_NAMES "$<CONFIG:Debug>")
#set(MUSX_THROW_ON_UNKNOWN_XML ON CACHE BOOL "Enable throwing on unknown XML" FORCE)
#set(MUSX_THROW_ON_INTEGRITY_CHECK_FAIL ON CACHE BOOL "Enable throwing integrity check failures" FORCE)

# Disable building tests for musx
set(musx_BUILD_TESTING OFF CACHE BOOL "Do not build tests for musx")
# Fetch musx
FetchContent_Declare(
    musx
    GIT_REPOSITORY https://github.com/openmusx/musxdom.git
    GIT_TAG        ${MUSXDOM_GIT_TAG_OR_BRANCH}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(musx)

# The reader consumes Denigma's musx and zlib targets.
set(FINALE_MUS_READER_LOCAL_PATH "" CACHE PATH "Optional local finale-mus-reader checkout")
set(FINALE_MUS_READER_INSTRUMENTATION OFF CACHE STRING "" FORCE)
set(FINALE_MUS_READER_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(FINALE_MUS_READER_BUILD_REPORTING_TESTING OFF CACHE BOOL "" FORCE)
if(FINALE_MUS_READER_LOCAL_PATH)
    get_filename_component(_denigma_reader_source "${FINALE_MUS_READER_LOCAL_PATH}" ABSOLUTE BASE_DIR "${PROJECT_SOURCE_DIR}")
    set(finale_mus_reader_SOURCE_DIR "${_denigma_reader_source}")
    add_subdirectory("${_denigma_reader_source}" "${PROJECT_BINARY_DIR}/_deps/finale_mus_reader-build")
else()
    FetchContent_Declare(finale_mus_reader
        GIT_REPOSITORY https://github.com/openmusx/finale-mus-reader.git
        GIT_TAG ${FINALE_MUS_READER_GIT_TAG}
    )
    FetchContent_MakeAvailable(finale_mus_reader)
endif()

FetchContent_GetProperties(musx)
message(STATUS "Musx Source Directory: ${musx_SOURCE_DIR}")

# Define a cache variable for the local Smufl Mapping Library path relative to the source directory.
set(SMUFL_MAPPING_LOCAL_PATH "" CACHE STRING "Path to local Smufl Mapping Library checkout relative to the source directory (if provided)")

if(SMUFL_MAPPING_LOCAL_PATH)
    # Combine the source directory with the relative path to get an absolute path.
    get_filename_component(SMUFL_MAPPING_LOCAL_PATH_ABS "${PROJECT_SOURCE_DIR}/${SMUFL_MAPPING_LOCAL_PATH}" ABSOLUTE)
    if(EXISTS "${SMUFL_MAPPING_LOCAL_PATH_ABS}/CMakeLists.txt")
        message(STATUS "Local Smufl Mapping Library found at ${SMUFL_MAPPING_LOCAL_PATH_ABS}")
        # Set the FetchContent source directory to the computed absolute path.
        set(FETCHCONTENT_SOURCE_DIR_SMUFL_MAPPING "${SMUFL_MAPPING_LOCAL_PATH_ABS}" CACHE INTERNAL "")
    else()
        message(FATAL_ERROR "Local Smufl Mapping Library not found at ${SMUFL_MAPPING_LOCAL_PATH_ABS}")
    endif()
else()
    message(STATUS "Using GitHub for Smufl Mapping Library (${SMUFL_MAPPING_GIT_TAG_OR_BRANCH})")
endif()

# Disable building tests for smufl_mapping
set(smufl_mapping_BUILD_TESTING OFF CACHE BOOL "Do not build tests for smufl_mapping")
# Fetch musx
FetchContent_Declare(
    smufl_mapping
    GIT_REPOSITORY https://github.com/openmusx/smufl-mapping.git
    GIT_TAG        ${SMUFL_MAPPING_GIT_TAG_OR_BRANCH}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(smufl_mapping)

FetchContent_GetProperties(smufl_mapping)
message(STATUS "Smufl Mapping Source Directory: ${smufl_mapping_SOURCE_DIR}")

add_custom_target(PrintConfig ALL
    COMMAND ${CMAKE_COMMAND} -E echo "Active build configuration: $<CONFIG>"
)

add_library(denigma_conversion INTERFACE)
add_library(denigma::conversion ALIAS denigma_conversion)
target_include_directories(denigma_conversion INTERFACE
    ${PROJECT_SOURCE_DIR}/include
)
target_compile_features(denigma_conversion INTERFACE cxx_std_20)

# Define an interface library for internal include paths.
add_library(denigma_internal_deps INTERFACE)
target_include_directories(denigma_internal_deps INTERFACE
    ${GENERATED_DIR}
    ${PROJECT_SOURCE_DIR}/src
)

# Define a concrete precompiled-header host for targets that compile with musx.
# PCH reuse requires compatible compile definitions and include directories.
add_library(denigma_musx_pch STATIC
    ${PROJECT_SOURCE_DIR}/src/common_pch.cpp
)
target_link_libraries(denigma_musx_pch PRIVATE
    denigma_conversion
    musx
)
target_compile_options(denigma_musx_pch PRIVATE ${DENIGMA_WARNING_OPTIONS})
target_include_directories(denigma_musx_pch PRIVATE
    ${GENERATED_DIR}
    ${PROJECT_SOURCE_DIR}/src
)
target_precompile_headers(denigma_musx_pch PRIVATE
    "${PROJECT_SOURCE_DIR}/src/musx_pch.h"
)

# Internal library targets are still intended to become externally consumable
# conversion libraries. Keep dependencies on each target precise; avoid using
# this helper as a reason to hide broad dependency aggregates in every library.
function(add_denigma_internal_library target_name)
    cmake_parse_arguments(DENIGMA_INTERNAL_LIBRARY "MUSX_PCH" "" "" ${ARGN})
    add_library(${target_name} STATIC ${DENIGMA_INTERNAL_LIBRARY_UNPARSED_ARGUMENTS})
    target_compile_options(${target_name} PRIVATE ${DENIGMA_WARNING_OPTIONS})
    target_link_libraries(${target_name}
        PUBLIC
            denigma_conversion
        PRIVATE
            denigma_internal_deps
    )
    if(DENIGMA_INTERNAL_LIBRARY_MUSX_PCH)
        target_precompile_headers(${target_name} REUSE_FROM denigma_musx_pch)
    endif()
endfunction()

function(add_denigma_internal_test_library target_name)
    add_denigma_internal_library(${target_name} ${ARGN})
    target_compile_definitions(${target_name} PRIVATE DENIGMA_TEST)
endfunction()

add_subdirectory(src)

if(denigma_BUILD_CLI OR denigma_BUILD_TESTING)
    include("${PROJECT_SOURCE_DIR}/cmake/GenerateLicenseXxd.cmake")
endif()

if(denigma_BUILD_CLI)
    # Add executable target
    add_executable(denigma
        src/main.cpp
        src/about.cpp
    )
    target_compile_options(denigma PRIVATE ${DENIGMA_WARNING_OPTIONS})

    # For the denigma target specifically
    if (NOT CMAKE_CONFIGURATION_TYPES) # Only applies to single-config generators
        set_target_properties(denigma PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/build/${CMAKE_BUILD_TYPE}
        )
    endif()

    # Ensure the include directories are added
    add_dependencies(denigma GenerateLicenseXxd)
    target_link_libraries(denigma PRIVATE
        denigma_input
        denigma_export
        denigma_massage
        denigma_internal_deps
    )
    if(DENIGMA_HAS_FREETYPE_LICENSE)
        target_compile_definitions(denigma PRIVATE DENIGMA_HAS_FREETYPE_LICENSE=1)
    endif()

    set(DEPLOY_DIR ${CMAKE_CURRENT_SOURCE_DIR}/denigma)

    if(CMAKE_GENERATOR MATCHES "^Visual Studio")
        add_custom_command(
            TARGET denigma
            POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory ${DEPLOY_DIR}
            COMMAND cmd.exe /c if "$(Configuration)" == "Release" echo Copying Release build of denigma to deploy directory
            COMMAND cmd.exe /c if "$(Configuration)" == "Release" "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:denigma>" "${DEPLOY_DIR}"
        )
    elseif (CMAKE_BUILD_TYPE STREQUAL "Release")
        message(STATUS "Configuring POST_BUILD command for Release.")
        add_custom_command(
            TARGET denigma
            POST_BUILD
            COMMAND echo Copying Release build of denigma to deploy directory
            COMMAND ${CMAKE_COMMAND} -E make_directory ${DEPLOY_DIR}
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:denigma> ${DEPLOY_DIR}
            VERBATIM
        )
    endif()
endif()

if(denigma_BUILD_WASM)
    add_subdirectory(src/wasm)
endif()

if(denigma_BUILD_TESTING)
    message(STATUS "Configuring tests for denigma_BUILD_TESTING.")
    add_subdirectory(tests)
else()
    message(STATUS "Testing not enabled for denigma_BUILD_TESTING.")
endif()

option(denigma_BUILD_DOCS "Build the Denigma public API Doxygen site as part of the default build" OFF)
find_package(Doxygen QUIET)

if(DOXYGEN_FOUND)
    configure_file(
        ${PROJECT_SOURCE_DIR}/docs/Doxyfile.in
        ${PROJECT_BINARY_DIR}/Doxyfile
        @ONLY
    )

    set(_denigma_docs_all)
    if(denigma_BUILD_DOCS)
        set(_denigma_docs_all ALL)
    endif()

    add_custom_target(denigma_docs ${_denigma_docs_all}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${PROJECT_BINARY_DIR}/docs/api
        COMMAND ${DOXYGEN_EXECUTABLE} ${PROJECT_BINARY_DIR}/Doxyfile
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        COMMENT "Generating Denigma public API documentation"
        VERBATIM
    )
elseif(denigma_BUILD_DOCS)
    message(FATAL_ERROR "denigma_BUILD_DOCS is ON, but Doxygen was not found.")
endif()
