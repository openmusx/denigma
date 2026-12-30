# Only configure tests if denigma_BUILD_TESTING is ON
if(denigma_BUILD_TESTING)

    # Enable testing in this directory
    enable_testing()

    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.tar.gz
        URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(googletest)

    function(target_add_denigma_test_warnings target_name)
        if (CMAKE_CXX_COMPILER_ID MATCHES "AppleClang|Clang|GNU")
            # Extra warnings for Clang/AppleClang
            target_compile_options(${target_name} PRIVATE -Wno-c++20-extensions -Wall -Wextra -Werror -Wpedantic)
    elseif (CMAKE_CXX_COMPILER_ID MATCHES "MSVC")
        # Extra warnings for MSVC
        target_compile_options(${target_name} PRIVATE /W4 /WX)
    endif()
endfunction()

    # Finale 27's distributed tutorials and sample files, which some tests draw from when they are installed.
    # The defaults are the locations Finale's user manuals document; override them with -DDENIGMA_FINALE_MUSIC_FILES_DIR.
    if(APPLE)
        set(_denigma_default_finale_music_files_dir "/Library/Application Support/MakeMusic/Finale 27/Music Files")
    elseif(WIN32)
        set(_denigma_default_finale_music_files_dir "C:/Program Files/MakeMusic/Finale/27/Music Files")
    else()
        set(_denigma_default_finale_music_files_dir "")
    endif()
    set(DENIGMA_FINALE_MUSIC_FILES_DIR "${_denigma_default_finale_music_files_dir}" CACHE PATH
        "Finale 27 Music Files folder used by optional tests, which skip when it is absent")

    # Add an executable for the test suite
    add_executable(denigma_tests
        denigmatests.cpp
        test_articulations.cpp
        test_barlines.cpp
        test_chords.cpp
        test_clefs.cpp
        test_conversion_result.cpp
        test_dynamics.cpp
        test_element_ids.cpp
        test_enigmaxml_converter.cpp
        test_entries.cpp
        test_export.cpp
        test_expressions.cpp
        test_finale_samples.cpp
        test_font_names.cpp
        test_general_lines.cpp
        test_jumps.cpp
        test_logging.cpp
        test_lyrics.cpp
        test_massage.cpp
        test_mss_converter.cpp
        test_multimeasure_rests.cpp
        test_mus_input.cpp
        test_noteheads.cpp
        test_octave_lines.cpp
        test_options.cpp
        test_percussion.cpp
        test_positions.cpp
        test_smartshape_lines.cpp
        test_smartshapes.cpp
        test_staff_states.cpp
        test_svg_converter.cpp
        test_text_blocks.cpp
        test_typed_converter_options.cpp
        xml_compare.cpp
        mnx/test_beams.cpp
        mnx/test_converter.cpp
        mnx/test_dynamics.cpp
        mnx/test_formatted_text.cpp
        mnx/test_global.cpp
        mnx/test_layouts.cpp
        mnx/test_ottavas.cpp
        mnx/test_parts.cpp
        mnx/test_performers.cpp
        mnx/test_schema.cpp
        mnx/test_scores.cpp
        mnx/test_sequences.cpp
        musicxml/musicxml_test.cpp
        musicxml/test_alternate_notation.cpp
        musicxml/test_clefs.cpp
        musicxml/test_converter.cpp
        musicxml/test_defaults.cpp
        musicxml/test_expressions.cpp
        musicxml/test_jumps.cpp
        musicxml/test_lyrics.cpp
        musicxml/test_metadata.cpp
        musicxml/test_notes.cpp
        musicxml/test_parts.cpp
        musicxml/test_smartshapes.cpp
        musicxml/test_staff_lines.cpp
        musicxml/test_tablature.cpp
        musicxml/test_tuplets.cpp
        ${CMAKE_SOURCE_DIR}/src/about.cpp
        ${CMAKE_SOURCE_DIR}/src/main.cpp
    )
    if(denigma_BUILD_GAP_REPORT)
        target_sources(denigma_tests PRIVATE
            test_gap_report.cpp
            mnx/test_gaps.cpp
        )
    endif()

    target_add_denigma_test_warnings(denigma_tests)

    # Set the test app's output directory
    set_target_properties(denigma_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests
    )

    # Include the necessary directories
    target_include_directories(denigma_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/src       # Source files
        ${CMAKE_CURRENT_SOURCE_DIR}   # base test directory
        ${GENERATED_DIR}              # Generated files
        "${zlib_SOURCE_DIR}"          # zlib.h included by minizip headers
        "${zlib_BINARY_DIR}"          # generated zconf.h included by zlib.h
        "${zlib_SOURCE_DIR}/contrib/minizip"
        $<TARGET_PROPERTY:mnxdom,INTERFACE_INCLUDE_DIRECTORIES>
        $<TARGET_PROPERTY:mx,INTERFACE_INCLUDE_DIRECTORIES>
    )
    target_compile_definitions(denigma_tests PRIVATE
        $<TARGET_PROPERTY:mnxdom,INTERFACE_COMPILE_DEFINITIONS>
    )

    # Tests intentionally aggregate broad dependencies. Do not copy this
    # dependency shape into production converter libs.
    target_link_libraries(denigma_tests PRIVATE
        denigma_input
        denigma_export_test
        denigma_massage_test
        denigma_core_test
        denigma_utils
        denigma_internal_deps
        nlohmann_json::nlohmann_json
        pugixml
    )

    target_compile_definitions(denigma_tests PRIVATE
        MUSX_TEST_DATA_PATH="${musx_SOURCE_DIR}/tests/data"
        DENIGMA_FINALE_MUSIC_FILES_DIR="${DENIGMA_FINALE_MUSIC_FILES_DIR}"
    )
    if(DENIGMA_HAS_FREETYPE_LICENSE)
        target_compile_definitions(denigma_tests PRIVATE DENIGMA_HAS_FREETYPE_LICENSE=1)
    endif()

    # Define testing-specific preprocessor macro
    target_compile_definitions(denigma_tests PRIVATE DENIGMA_TEST)

    add_library(denigma_tests_pch STATIC
        ${CMAKE_SOURCE_DIR}/src/common_pch.cpp
    )
    target_add_denigma_test_warnings(denigma_tests_pch)
    target_include_directories(denigma_tests_pch PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${GENERATED_DIR}
        "${zlib_SOURCE_DIR}"
        "${zlib_BINARY_DIR}"
        "${zlib_SOURCE_DIR}/contrib/minizip"
        $<TARGET_PROPERTY:mnxdom,INTERFACE_INCLUDE_DIRECTORIES>
    )
    target_compile_definitions(denigma_tests_pch PRIVATE
        $<TARGET_PROPERTY:mnxdom,INTERFACE_COMPILE_DEFINITIONS>
    )
    target_link_libraries(denigma_tests_pch PRIVATE
        denigma_export_test
        denigma_massage_test
        denigma_core_test
        denigma_utils
        denigma_internal_deps
        nlohmann_json::nlohmann_json
        pugixml
    )
    target_compile_definitions(denigma_tests_pch PRIVATE
        MUSX_TEST_DATA_PATH="${musx_SOURCE_DIR}/tests/data"
        DENIGMA_FINALE_MUSIC_FILES_DIR="${DENIGMA_FINALE_MUSIC_FILES_DIR}"
        DENIGMA_TEST
    )
    target_precompile_headers(denigma_tests_pch PRIVATE
        "${CMAKE_SOURCE_DIR}/src/musx_pch.h"
    )
    target_precompile_headers(denigma_tests REUSE_FROM denigma_tests_pch)

    # Add test dependencies
    add_dependencies(denigma_tests GenerateLicenseXxd)

    # Link Google Test libraries
    target_link_libraries(denigma_tests PRIVATE gmock gtest_main)

    # Discover tests
    include(GoogleTest)
    gtest_discover_tests(denigma_tests
        DISCOVERY_TIMEOUT 60 # Set timeout to 60 seconds
        PROPERTIES
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/data
            ENVIRONMENT "GTEST_COLOR=1"
        EXTRA_ARGS --gtest_color=yes
    )

    add_executable(denigma_conversion_contract_tests
        test_conversion_result.cpp
        ${CMAKE_SOURCE_DIR}/src/io/random_access_reader.cpp
    )
    target_add_denigma_test_warnings(denigma_conversion_contract_tests)
    target_link_libraries(denigma_conversion_contract_tests PRIVATE denigma::conversion gtest_main)
    if(denigma_BUILD_GAP_REPORT)
        target_sources(denigma_conversion_contract_tests PRIVATE test_gap_report.cpp)
        target_link_libraries(denigma_conversion_contract_tests PRIVATE denigma::gap-report nlohmann_json::nlohmann_json)
    else()
        target_link_libraries(denigma_conversion_contract_tests PRIVATE denigma::classify)
    endif()

endif()
