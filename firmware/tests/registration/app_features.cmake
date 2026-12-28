echo_add_unit_test(NAME test_theme_palette
    SOURCES app/test_theme_palette.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_theme_pack
    SOURCES app/test_theme_pack.c app/theme_fixture.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

foreach(feature_test cassette_ui moments_screen player_cassette player_disc mixtape_store mixtape_ui personal_tags discovery_preferences)
    echo_add_unit_test(NAME test_${feature_test}
        SOURCES app/test_${feature_test}.c app/fake_hal.c support/screen_snapshot.c
        LIBRARIES echo_app echo_library_fixtures echo_test_pack
        PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
    )
endforeach()

echo_add_unit_test(NAME test_discovery_screen
    SOURCES app/test_discovery_screen.c app/fake_hal.c app/tape_fixture.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_listening_store
    SOURCES app/test_listening_store.c playback/listening_fixture.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${CMAKE_CURRENT_SOURCE_DIR}/playback
)

echo_add_unit_test(NAME test_configured_controls
    SOURCES app/test_configured_controls.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_wheel_controls
    SOURCES app/test_wheel_controls.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_resume_comfort
    SOURCES app/test_resume_comfort.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_plug_modes
    SOURCES app/test_plug_modes.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_usb_chooser
    SOURCES app/test_usb_chooser.c app/fake_hal.c support/screen_snapshot.c support/text_spy.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
        ${CMAKE_CURRENT_SOURCE_DIR}/support
)
target_compile_definitions(test_usb_chooser PRIVATE ECHO_OFFICIAL_PACKS="${ECHO_OFFICIAL_PACKS}")
add_dependencies(test_usb_chooser echo_test_official_packs)

echo_add_unit_test(NAME test_portrait_settings_layout
    SOURCES app/test_portrait_settings_layout.c app/fake_hal.c support/text_spy.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

if(UNIX AND NOT APPLE)
    target_link_libraries(test_equalizer PRIVATE m)
    target_link_libraries(test_equalizer_response PRIVATE m)
endif()

echo_add_unit_test(NAME test_clock_screen
    SOURCES app/test_clock_screen.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

foreach(book_test book_store book_folder books_screen reader_screen)
    echo_add_unit_test(NAME test_${book_test}
        SOURCES app/test_${book_test}.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
        LIBRARIES echo_app echo_library_fixtures
        PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
    )
endforeach()

echo_add_unit_test(NAME test_lyrics_screen
    SOURCES app/test_lyrics_screen.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

echo_add_unit_test(NAME test_smart_list_screen
    SOURCES app/test_smart_list_screen.c app/fake_hal.c playback/listening_fixture.c
        support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
        ${CMAKE_CURRENT_SOURCE_DIR}/playback
)

echo_add_unit_test(NAME test_listening_screen
    SOURCES app/test_listening_screen.c app/fake_hal.c playback/listening_fixture.c
        support/text_spy.c support/screen_snapshot.c support/theme_sweep.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
        ${CMAKE_CURRENT_SOURCE_DIR}/playback
)

echo_add_unit_test(NAME test_recap_cards
    SOURCES app/test_recap_cards.c app/fake_hal.c playback/listening_fixture.c
        support/text_spy.c support/screen_snapshot.c support/theme_sweep.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
        ${CMAKE_CURRENT_SOURCE_DIR}/playback
)

set(echo_theme_roles background text text_secondary text_tertiary selection_background
    selection_top selection_shine selection_text header_background header_top header_text divider
    scrollbar_thumb danger success chevron accent accent_alt backdrop_top backdrop_bottom)
file(GLOB echo_example_themes CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/../examples/themes/*/theme.json)
set(echo_theme_palettes "")
foreach(manifest IN LISTS echo_example_themes)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${manifest})
    file(READ ${manifest} text)
    get_filename_component(folder ${manifest} DIRECTORY)
    get_filename_component(name ${folder} NAME)
    set(line ${name})
    foreach(flag IN ITEMS horizon header_rule)
        string(JSON value ERROR_VARIABLE missing GET ${text} ${flag})
        if(value AND NOT missing)
            string(APPEND line " 1")
        else()
            string(APPEND line " 0")
        endif()
    endforeach()
    foreach(role IN LISTS echo_theme_roles)
        string(JSON value GET ${text} palette ${role})
        string(SUBSTRING ${value} 1 6 value)
        string(APPEND line " ${value}")
    endforeach()
    string(APPEND echo_theme_palettes "${line}\n")
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/theme_palettes.txt CONTENT "${echo_theme_palettes}")
target_sources(test_player_disc PRIVATE support/text_spy.c support/theme_sweep.c)
target_include_directories(test_player_disc PRIVATE ${PROJECT_SOURCE_DIR}/src/gfx)
foreach(swept test_listening_screen test_recap_cards test_player_disc)
    if(UNIX)
        target_link_libraries(${swept} PRIVATE m)
    endif()
    set_tests_properties(${swept} PROPERTIES
        ENVIRONMENT ECHO_TEST_PALETTES=${CMAKE_CURRENT_BINARY_DIR}/theme_palettes.txt)
endforeach()

echo_add_unit_test(NAME test_working_motion
    SOURCES app/test_working_motion.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

echo_add_unit_test(NAME test_set_clock
    SOURCES app/test_set_clock.c app/fake_hal.c support/text_spy.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
echo_add_unit_test(NAME test_clock_write
    SOURCES app/test_clock_write.c ${PROJECT_SOURCE_DIR}/src/app/extension_calls.c
        ${PROJECT_SOURCE_DIR}/src/app/clock_set_call.c
    LIBRARIES echo_app
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_cassette_flip
    SOURCES app/test_cassette_flip.c app/fake_hal.c support/text_spy.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
set(ECHO_STATUS_PACK_OUTPUTS "")
foreach(language de es fr ja pt zh)
    if(language IN_LIST ECHO_LANGUAGES)
        set(pack ${CMAKE_BINARY_DIR}/lang/${language}.pack)
    else()
        echo_add_language_pack(${language} pack)
    endif()
    list(APPEND ECHO_STATUS_PACK_OUTPUTS ${pack})
endforeach()
add_custom_target(echo_status_packs DEPENDS ${ECHO_STATUS_PACK_OUTPUTS})
echo_add_unit_test(NAME test_status_bar_items
    SOURCES app/test_status_bar_items.c support/screen_snapshot.c
    LIBRARIES echo_app echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
target_compile_definitions(test_status_bar_items PRIVATE ECHO_STATUS_PACKS="${CMAKE_BINARY_DIR}/lang")
add_dependencies(test_status_bar_items echo_status_packs)

add_test(NAME theme_pack_tool
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/tests/test_theme_pack_tool.py --validator $<TARGET_FILE:theme_pack_tool>)

echo_add_unit_test(NAME test_cover_tint
    SOURCES app/test_cover_tint.c app/fake_hal.c support/text_spy.c support/theme_sweep.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

echo_add_unit_test(NAME test_sleeve_theme
    SOURCES app/test_sleeve_theme.c app/fake_hal.c support/text_spy.c support/theme_sweep.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

echo_add_unit_test(NAME test_theme_runtime
    SOURCES app/test_theme_runtime.c app/theme_fixture.c app/fake_hal.c support/text_spy.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

add_executable(theme_pack_tool app/theme_pack_tool.c app/fake_hal.c)
target_link_libraries(theme_pack_tool PRIVATE echo_app echo_device_logic echo_library_fixtures echo_options)
target_include_directories(theme_pack_tool PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
