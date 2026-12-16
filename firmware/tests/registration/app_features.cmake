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
    LIBRARIES echo_app echo_library_fixtures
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
    SOURCES app/test_portrait_settings_layout.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

if(UNIX AND NOT APPLE)
    target_link_libraries(test_equalizer PRIVATE m)
    target_link_libraries(test_equalizer_response PRIVATE m)
endif()

echo_add_unit_test(NAME test_clock_screen
    SOURCES app/test_clock_screen.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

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
        support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
        ${CMAKE_CURRENT_SOURCE_DIR}/playback
)

echo_add_unit_test(NAME test_recap_cards
    SOURCES app/test_recap_cards.c app/fake_hal.c playback/listening_fixture.c
        support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
        ${CMAKE_CURRENT_SOURCE_DIR}/playback
)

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

echo_add_unit_test(NAME test_theme_runtime
    SOURCES app/test_theme_runtime.c app/theme_fixture.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

add_executable(theme_pack_tool app/theme_pack_tool.c app/fake_hal.c)
target_link_libraries(theme_pack_tool PRIVATE echo_app echo_device_logic echo_library_fixtures echo_options)
target_include_directories(theme_pack_tool PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
