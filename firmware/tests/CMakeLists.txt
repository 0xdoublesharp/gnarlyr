add_library(echo_check STATIC support/check.c)
target_include_directories(echo_check PUBLIC support)
target_link_libraries(echo_check PRIVATE echo_options)

add_library(echo_test_pack STATIC support/test_pack.c)
target_include_directories(echo_test_pack PUBLIC support)
target_link_libraries(echo_test_pack PUBLIC echo_core PRIVATE echo_options)

echo_add_language_pack(${ECHO_TEST_LANGUAGE} ECHO_PSEUDO_PACK)
list(GET ECHO_LANGUAGE_PACK_FILES 0 ECHO_ENGLISH_PACK)
add_custom_target(echo_test_language_packs DEPENDS ${ECHO_PSEUDO_PACK})
add_dependencies(echo_test_language_packs echo_language_packs)
set(ECHO_OFFICIAL_PACKS "")
set(echo_official_pack_files "")
foreach(code IN LISTS ECHO_OFFICIAL_LANGUAGES)
    if(code IN_LIST ECHO_LANGUAGES)
        set(pack ${CMAKE_BINARY_DIR}/lang/${code}.pack)
    else()
        echo_add_language_pack(${code} pack)
        list(APPEND echo_official_pack_files ${pack})
    endif()
    string(APPEND ECHO_OFFICIAL_PACKS "${code}=${pack}|")
endforeach()
add_custom_target(echo_test_official_packs DEPENDS ${echo_official_pack_files})
add_dependencies(echo_test_official_packs echo_language_packs)

add_custom_target(echo_host_tests)

function(echo_add_unit_test)
    cmake_parse_arguments(TEST "" "NAME" "SOURCES;LIBRARIES;PRIVATE_INCLUDES" ${ARGN})
    add_executable(${TEST_NAME} ${TEST_SOURCES})
    add_dependencies(echo_host_tests ${TEST_NAME})
    if(WIN32)
        target_sources(${TEST_NAME} PRIVATE ${PROJECT_SOURCE_DIR}/cmake/windows_utf8.rc)
    endif()
    target_link_libraries(${TEST_NAME} PRIVATE echo_check echo_options ${TEST_LIBRARIES})
    if(TEST_SOURCES MATCHES "fake_hal.c")
        target_link_libraries(${TEST_NAME} PRIVATE echo_device_logic)
    endif()
    target_include_directories(${TEST_NAME} PRIVATE ${TEST_PRIVATE_INCLUDES})
    add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
endfunction()

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/core.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/gfx.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/library_fixtures.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/playback.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/settings.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/library.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/ui.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/app.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/device.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/codec.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/audio.cmake)

echo_add_unit_test(NAME test_dac_eq
    SOURCES device/test_dac_eq.c
    LIBRARIES echo_device_logic
)
if(UNIX)
    target_link_libraries(test_dac_eq PRIVATE m)
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/image.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/storage.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/sim.cmake)

find_package(Python3 REQUIRED COMPONENTS Interpreter)

add_test(NAME card_format_table_up_to_date
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/card_format_tables.py
        --output ${PROJECT_SOURCE_DIR}/platform/device/logic/card_format_upcase.h --check
)

find_program(FSCK_MSDOS fsck_msdos)
find_program(FSCK_EXFAT fsck_exfat)
if(FSCK_MSDOS AND FSCK_EXFAT)
    add_test(NAME formatted_cards_pass_fsck
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/check_formatted_cards.py
            --tool $<TARGET_FILE:test_card_format>
            --directory ${CMAKE_CURRENT_BINARY_DIR}/formatted_cards
    )
    set_tests_properties(formatted_cards_pass_fsck PROPERTIES RESOURCE_LOCK disk_images TIMEOUT 180)
    add_test(NAME created_cards_pass_fsck
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/check_card_images.py
            ${ECHO_CREATED_CARDS} --expect 13
    )
    set_tests_properties(created_cards_pass_fsck PROPERTIES
        FIXTURES_REQUIRED created_cards
        RESOURCE_LOCK disk_images
        TIMEOUT 120
    )
else()
    message(STATUS "fsck_msdos or fsck_exfat not found: created_cards_pass_fsck is skipped")
endif()

add_test(NAME no_unserviced_delays
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/check_no_unserviced_delays.py
        ${PROJECT_SOURCE_DIR}
)
add_test(NAME no_text_literals
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/check_literals.py ${PROJECT_SOURCE_DIR}
)
add_test(NAME no_identity_literals
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/check_identity_literals.py
        ${PROJECT_SOURCE_DIR}
)

set(ECHO_CHECK_JOBS 3)

find_program(CLANG_FORMAT clang-format)
if(CLANG_FORMAT)
    file(GLOB_RECURSE FORMATTED_SOURCES CONFIGURE_DEPENDS
        ${PROJECT_SOURCE_DIR}/src/*.c ${PROJECT_SOURCE_DIR}/src/*.h
        ${PROJECT_SOURCE_DIR}/platform/*.c ${PROJECT_SOURCE_DIR}/platform/*.h
        ${PROJECT_SOURCE_DIR}/tests/*.c ${PROJECT_SOURCE_DIR}/tests/*.h
    )
    add_test(NAME format
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/check_format.py
            --clang-format ${CLANG_FORMAT} --jobs ${ECHO_CHECK_JOBS} ${FORMATTED_SOURCES}
    )
    set_tests_properties(format PROPERTIES PROCESSORS ${ECHO_CHECK_JOBS})
else()
    message(STATUS "clang-format not found: the format test is skipped")
endif()

set(ECHO_DEBUG_ONLY_APP_SOURCES
    diagnostics_menu.c debug_loop.c debug_runner.c debug_runner_begin.c
    debug_requests.c debug_screenshot.c debug_steps.c draw_profile.c frame_overlay.c
    modules/debug_module.c settings_choose.c screens/key_test_screen.c
)
set(ECHO_FONT_BOOT_BYTES 5564)
set(ECHO_FONT_BOOT_TABLE_BYTES 1080)

function(echo_add_target_audit name release)
    set(ECHO_RELEASE ${release})
    include(${PROJECT_SOURCE_DIR}/cmake/screen_modules.cmake)
    set(target_audit_definitions --define ECHO_FONTS_PACKED --define ECHO_DEVICE_OVERLAYS
        --absent-source library/cjk_tables.c ${ARGN})
    foreach(definition IN LISTS FIRMWARE_DEFINITIONS)
        list(APPEND target_audit_definitions --define ${definition})
    endforeach()
    foreach(module IN LISTS ECHO_SCREEN_MODULES)
        foreach(source IN LISTS ECHO_SCREEN_MODULE_SOURCES_${module})
            string(REGEX REPLACE "^src/" "" audit_source ${source})
            list(APPEND target_audit_definitions --module-source ${module}=${audit_source})
        endforeach()
    endforeach()
    foreach(source IN LISTS ECHO_RESCAN_OVERLAY_APP_SOURCES)
        string(REGEX REPLACE "^src/" "" audit_source ${source})
        list(APPEND target_audit_definitions --module-source rescan_overlay=${audit_source})
    endforeach()
    foreach(source IN LISTS ECHO_USB_OVERLAY_APP_SOURCES)
        string(REGEX REPLACE "^src/" "" audit_source ${source})
        list(APPEND target_audit_definitions --module-source usb_overlay=${audit_source})
    endforeach()
    add_test(NAME ${name}
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/target_audit.py
            --source-root ${PROJECT_SOURCE_DIR}/src
            --budget-bytes ${ECHO_APP_RAM_BUDGET_BYTES}
            --jobs ${ECHO_CHECK_JOBS} --launcher=${CMAKE_C_COMPILER_LAUNCHER}
            ${target_audit_definitions}
    )
    set_tests_properties(${name} PROPERTIES PROCESSORS ${ECHO_CHECK_JOBS})
endfunction()

find_program(ARM_GCC arm-none-eabi-gcc)
if(ARM_GCC)
    echo_add_target_audit(target_audit OFF
        --define ECHO_DEBUG_LOOP
        --region .glyph_ram=${ECHO_FONT_BOOT_BYTES}
    )
    set(target_audit_release_options "")
    foreach(source IN LISTS ECHO_DEBUG_ONLY_APP_SOURCES)
        list(APPEND target_audit_release_options --absent-source app/${source})
    endforeach()
    echo_add_target_audit(target_audit_release ON
        --region .glyph_ram=${ECHO_FONT_BOOT_TABLE_BYTES}
        ${target_audit_release_options}
    )
    set_tests_properties(target_audit target_audit_release PROPERTIES COST 900)
    set(image_preset device)
    if(NOT ECHO_BOARD STREQUAL "echo")
        set(image_preset ${ECHO_BOARD}-device)
    endif()
    add_test(NAME device_build
        COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DPRESET=${image_preset}
            -DLAUNCHER=${CMAKE_C_COMPILER_LAUNCHER} -P ${PROJECT_SOURCE_DIR}/cmake/check_device_build.cmake
    )
    set_tests_properties(device_build PROPERTIES
        FIXTURES_SETUP device_image
        RESOURCE_LOCK firmware_images
        LABELS device_image
    )
    add_executable(check_device_image device/check_device_image.c)
    target_link_libraries(check_device_image PRIVATE echo_device_logic echo_options)
    add_test(NAME device_image_passes_the_updater_check
        COMMAND check_device_image ${PROJECT_SOURCE_DIR}/build/${image_preset}/${FIRMWARE_UPDATE_FILE}
    )
    set_tests_properties(device_image_passes_the_updater_check PROPERTIES
        FIXTURES_REQUIRED device_image
        SKIP_RETURN_CODE 77
        LABELS device_image
    )
    if(EXISTS ${PROJECT_SOURCE_DIR}/.venv/bin/python)
        add_test(NAME emulator_thumb_execution
            COMMAND ${PROJECT_SOURCE_DIR}/.venv/bin/python
                ${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_unicorn.py
        )
        include(${CMAKE_CURRENT_SOURCE_DIR}/registration/emulator.cmake)
    endif()
else()
    message(STATUS "arm-none-eabi-gcc not found: the target_audit test is skipped")
endif()

add_test(NAME emulator_timeout_scale_arithmetic
    COMMAND ${CMAKE_COMMAND} -DMODE=arithmetic -DMODULE=${PROJECT_SOURCE_DIR}/cmake/emulator_timeout.cmake
        -P ${CMAKE_CURRENT_SOURCE_DIR}/check_emulator_timeouts.cmake
)

set(ECHO_TOOLS_PYTHON ${PROJECT_SOURCE_DIR}/.venv/bin/python)
if(EXISTS ${ECHO_TOOLS_PYTHON})
    file(GLOB echo_tool_test_files CONFIGURE_DEPENDS
        ${PROJECT_SOURCE_DIR}/tools/tests/test_*.py)
    list(SORT echo_tool_test_files)
    set(echo_tool_tests_fonts)
    set(echo_tool_tests_sync)
    set(echo_tool_tests_proofs)
    set(echo_tool_tests_packs)
    set(echo_tool_tests_emulator)
    set(echo_tool_tests_other)
    foreach(tool_test_file IN LISTS echo_tool_test_files)
        get_filename_component(tool_test_name "${tool_test_file}" NAME_WE)
        if(tool_test_name MATCHES "^test_prove_upgrade$")
            list(APPEND echo_tool_tests_proofs ${tool_test_name})
        elseif(tool_test_name MATCHES "(font|glyph|cjk|pinyin)")
            list(APPEND echo_tool_tests_fonts ${tool_test_name})
        elseif(tool_test_name MATCHES "^test_echo_sync")
            list(APPEND echo_tool_tests_sync ${tool_test_name})
        elseif(tool_test_name MATCHES "^test_(theme_pack_tool|lang_pack|art_codec)$")
            list(APPEND echo_tool_tests_packs ${tool_test_name})
        elseif(tool_test_name MATCHES "^test_(emulator_|decoder_load$|fat_volume$)")
            list(APPEND echo_tool_tests_emulator ${tool_test_name})
        else()
            list(APPEND echo_tool_tests_other ${tool_test_name})
        endif()
    endforeach()
    add_test(NAME tools_unit_tests_fonts
        COMMAND ${ECHO_TOOLS_PYTHON} -m unittest ${echo_tool_tests_fonts}
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/tools/tests
    )
    set_tests_properties(tools_unit_tests_fonts PROPERTIES COST 1000)
    add_test(NAME tools_unit_tests_sync
        COMMAND ${ECHO_TOOLS_PYTHON} -m unittest ${echo_tool_tests_sync}
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/tools/tests
    )
    set_tests_properties(tools_unit_tests_sync PROPERTIES COST 1000)
    foreach(group IN ITEMS packs emulator)
        add_test(NAME tools_unit_tests_${group}
            COMMAND ${ECHO_TOOLS_PYTHON} -m unittest ${echo_tool_tests_${group}}
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/tools/tests
        )
        set_tests_properties(tools_unit_tests_${group} PROPERTIES COST 1000)
    endforeach()
    add_test(NAME tools_image_proofs
        COMMAND ${ECHO_TOOLS_PYTHON} -m unittest ${echo_tool_tests_proofs}
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/tools/tests
    )
    set_tests_properties(tools_image_proofs PROPERTIES
        COST 1000
        RESOURCE_LOCK firmware_images
        LABELS device_image
    )
    if(ARM_GCC)
        set_tests_properties(tools_image_proofs PROPERTIES FIXTURES_REQUIRED device_image)
    endif()
    add_test(NAME tools_unit_tests
        COMMAND ${ECHO_TOOLS_PYTHON} -m unittest ${echo_tool_tests_other}
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/tools/tests
    )
    set_tests_properties(tools_unit_tests PROPERTIES COST 1000)
    add_test(NAME cover_decode_matches_pillow
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/check_cover_decode.py
            --tool $<TARGET_FILE:cover_decode_tool>
            --work ${CMAKE_CURRENT_BINARY_DIR}/cover_decode
    )
    set_tests_properties(cover_decode_matches_pillow PROPERTIES COST 1000 TIMEOUT 1200)
    add_test(NAME fonts_up_to_date
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/font_build.py
            --config ${PROJECT_SOURCE_DIR}/assets/fonts/fonts.json
            --output ${PROJECT_SOURCE_DIR}/src/fonts
            --style ${PROJECT_SOURCE_DIR}/.clang-format
            --check
    )
    add_test(NAME strings_up_to_date
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/lang_pack.py
            --languages ${PROJECT_SOURCE_DIR}/assets/lang
            --sources ${PROJECT_SOURCE_DIR}/src/core
            --style ${PROJECT_SOURCE_DIR}/.clang-format
            --check
    )
    add_test(NAME glyph_packs_up_to_date
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/glyph_pack.py
            --config ${PROJECT_SOURCE_DIR}/assets/fonts/glyph_pack.json
            --output ${PROJECT_SOURCE_DIR}/src/fonts/packs
            --check
    )
    if(APPLE AND EXISTS /opt/local/lib/libfribidi.0.dylib)
        set_tests_properties(fonts_up_to_date glyph_packs_up_to_date tools_unit_tests_fonts PROPERTIES
            ENVIRONMENT DYLD_FALLBACK_LIBRARY_PATH=/opt/local/lib)
    endif()
    add_test(NAME cover_fixture_up_to_date
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/cover_fixture.py
            --output ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/small_covers.bin
            --check
    )
    add_test(NAME tags_library_up_to_date
        COMMAND ${CMAKE_COMMAND}
            -DPYTHON=${ECHO_TOOLS_PYTHON}
            -DINDEXER=${PROJECT_SOURCE_DIR}/tools/library_index.py
            -DMUSIC=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tags
            -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tags_library.db
            -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/tags_library.db
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_library_index.cmake
    )
    add_test(NAME scan_music_up_to_date
        COMMAND ${CMAKE_COMMAND}
            -DPYTHON=${ECHO_TOOLS_PYTHON}
            -DINDEXER=${PROJECT_SOURCE_DIR}/tools/library_index.py
            -DMUSIC=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/scan_music
            -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/scan_music.db
            -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/scan_music.db
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_library_index.cmake
    )
    add_test(NAME combined_music_up_to_date
        COMMAND ${CMAKE_COMMAND}
            -DPYTHON=${ECHO_TOOLS_PYTHON}
            -DINDEXER=${PROJECT_SOURCE_DIR}/tools/library_index.py
            -DMUSIC=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/combined_music/card
            -DINTERNAL=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/combined_music/internal
            -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/combined_music.db
            -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/combined_music.db
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_library_index.cmake
    )
    add_test(NAME cue_music_up_to_date
        COMMAND ${CMAKE_COMMAND}
            -DPYTHON=${ECHO_TOOLS_PYTHON}
            -DINDEXER=${PROJECT_SOURCE_DIR}/tools/library_index.py
            -DMUSIC=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/cue_music
            -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/cue_music.db
            -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/cue_music.db
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_library_index.cmake
    )
    add_test(NAME m4a_music_up_to_date
        COMMAND ${CMAKE_COMMAND}
            -DPYTHON=${ECHO_TOOLS_PYTHON}
            -DINDEXER=${PROJECT_SOURCE_DIR}/tools/library_index.py
            -DMUSIC=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/m4a_music
            -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/m4a_music.db
            -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/m4a_music.db
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_library_index.cmake
    )
    foreach(book_fixture m4b_music m4b_real)
        add_test(NAME ${book_fixture}_up_to_date
            COMMAND ${CMAKE_COMMAND}
                -DPYTHON=${ECHO_TOOLS_PYTHON}
                -DINDEXER=${PROJECT_SOURCE_DIR}/tools/library_index.py
                -DMUSIC=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/${book_fixture}
                -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/${book_fixture}.db
                -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/${book_fixture}.db
                -P ${CMAKE_CURRENT_SOURCE_DIR}/check_library_index.cmake
        )
    endforeach()
    add_test(NAME replay_gain_table_up_to_date
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/replay_gain_table.py
            --output ${PROJECT_SOURCE_DIR}/src/library/replay_gain_table.h
            --style ${PROJECT_SOURCE_DIR}/.clang-format
            --check
    )
    add_test(NAME audio_resample_table_up_to_date
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/audio_resample_table.py
            --output ${PROJECT_SOURCE_DIR}/platform/device/logic/audio_resample_table.h
            --style ${PROJECT_SOURCE_DIR}/.clang-format
            --check
    )
    add_test(NAME m4b_fixture_up_to_date
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/m4b_fixture.py
            --output ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/m4b_music
            --check
    )
    add_test(NAME builder_fixture_up_to_date
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/builder_fixture.py
            --output ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/builder_random
            --check
    )
    add_test(NAME sort_fold_up_to_date
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/fold_table.py
            --output ${PROJECT_SOURCE_DIR}/src/library
            --style ${PROJECT_SOURCE_DIR}/.clang-format
            --check
    )
    add_test(NAME alac_fixture_up_to_date
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/alac_fixture.py
            --output ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/alac
            --check
    )
    add_test(NAME library_fixture_up_to_date
        COMMAND ${ECHO_TOOLS_PYTHON} ${PROJECT_SOURCE_DIR}/tools/library_fixture.py
            --output ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/small_library.db
            --tracks-only-output ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/small_library_tracks.db
            --check
    )
else()
    message(STATUS "tools venv not found: run python3 -m venv .venv && .venv/bin/pip install -r tools/requirements.txt")
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/registration/app_features.cmake)

add_dependencies(echo_host_tests test_language_titles cover_decode_tool)
get_target_property(host_test_targets echo_host_tests MANUALLY_ADDED_DEPENDENCIES)
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/echo_host_tests.txt"
    CONTENT "$<JOIN:${host_test_targets},\n>")
