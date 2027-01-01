echo_add_unit_test(NAME test_library_store
    SOURCES app/test_library_store.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_library_names
    SOURCES app/test_library_names.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures echo_library_scan echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_library_rescan
    SOURCES app/test_library_rescan.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_language
    SOURCES app/test_language.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_app_language
    SOURCES app/test_app_language.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_language_picker
    SOURCES app/test_language_picker.c app/fake_hal.c support/test_glyph_face.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_missing_fonts
    SOURCES app/test_missing_fonts.c app/fake_hal.c support/test_glyph_face.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
set(echo_other_languages ar he id it ko nl pl ru sw th tr uk vi zh-TW)
set(echo_other_packs "")
foreach(code IN LISTS echo_other_languages)
    echo_add_language_pack(${code} pack)
    list(APPEND echo_other_packs ${pack})
endforeach()
add_custom_target(echo_test_layout_packs DEPENDS ${echo_other_packs})
add_dependencies(echo_test_layout_packs echo_test_official_packs)
if(TARGET player_sim_glyphs)
    echo_add_unit_test(NAME test_about_layout
        SOURCES app/test_about_layout.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
        LIBRARIES echo_app echo_library_fixtures echo_test_pack player_sim_glyphs
        PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
    )
    target_compile_definitions(test_about_layout PRIVATE ECHO_LAYOUT_PACKS="${CMAKE_BINARY_DIR}/lang")
    add_dependencies(test_about_layout echo_test_layout_packs)
    echo_add_unit_test(NAME test_equalizer_layout
        SOURCES app/test_equalizer_layout.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
        LIBRARIES echo_app echo_library_scan echo_test_pack player_sim_glyphs
        PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
    )
    target_compile_definitions(test_equalizer_layout PRIVATE ECHO_LAYOUT_PACKS="${CMAKE_BINARY_DIR}/lang")
    add_dependencies(test_equalizer_layout echo_test_layout_packs)
    add_executable(test_language_layout app/test_language_layout.c app/fake_hal.c
        support/text_spy.c support/screen_snapshot.c support/test_glyph_face.c
        support/test_language_glyphs.c)
    target_link_libraries(test_language_layout PRIVATE echo_check echo_options echo_app
        echo_library_fixtures echo_test_pack echo_device_logic player_sim_glyphs)
    target_include_directories(test_language_layout PRIVATE ${PROJECT_SOURCE_DIR}/src/app
        ${PROJECT_SOURCE_DIR}/src/gfx)
    target_compile_definitions(test_language_layout PRIVATE ECHO_LAYOUT_PACKS="${CMAKE_BINARY_DIR}/lang")
    add_dependencies(test_language_layout echo_test_layout_packs)
    add_dependencies(echo_host_tests test_language_layout)
    foreach(code IN LISTS ECHO_OFFICIAL_LANGUAGES echo_other_languages)
        add_test(NAME test_language_layout_${code} COMMAND test_language_layout ${code})
    endforeach()
endif()

echo_add_unit_test(NAME test_app_modules
    SOURCES app/test_app_modules.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_app_books
    SOURCES app/test_app_books.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_card_format_ui
    SOURCES app/test_card_format_ui.c app/fake_hal.c support/text_spy.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
target_compile_definitions(test_card_format_ui PRIVATE ECHO_OFFICIAL_PACKS="${ECHO_OFFICIAL_PACKS}")
add_dependencies(test_card_format_ui echo_test_official_packs)
echo_add_unit_test(NAME test_settings_backup
    SOURCES app/test_settings_backup.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/card_format_captures)
add_test(NAME card_format_layout_captures
    COMMAND test_card_format_ui --captures ${CMAKE_CURRENT_BINARY_DIR}/card_format_captures
)
echo_add_unit_test(NAME test_home_screen
    SOURCES app/test_home_screen.c app/fake_hal.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_screen_modules
    SOURCES app/test_screen_modules.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_module_guard
    SOURCES app/test_module_guard.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_app_lifecycle
    SOURCES app/test_app_lifecycle.c fuzz/fuzz_app_lifecycle.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/tests/app
)
set_target_properties(test_app_lifecycle PROPERTIES ENABLE_EXPORTS ON)

echo_add_unit_test(NAME test_pseudo_language
    SOURCES app/test_pseudo_language.c app/fake_hal.c support/text_spy.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
target_compile_definitions(test_pseudo_language PRIVATE ECHO_PSEUDO_PACK="${ECHO_PSEUDO_PACK}")
add_dependencies(test_pseudo_language echo_test_language_packs)
set_tests_properties(test_pseudo_language PROPERTIES COST 1000)
add_executable(test_language_titles app/test_pseudo_language.c app/fake_hal.c support/text_spy.c)
target_link_libraries(test_language_titles PRIVATE echo_check echo_options echo_app
    echo_library_fixtures echo_test_pack echo_device_logic)
target_include_directories(test_language_titles PRIVATE ${PROJECT_SOURCE_DIR}/src/app
    ${PROJECT_SOURCE_DIR}/src/gfx)
target_compile_definitions(test_language_titles PRIVATE ECHO_PSEUDO_PACK="${ECHO_PSEUDO_PACK}"
    ECHO_OFFICIAL_PACKS="${ECHO_OFFICIAL_PACKS}")
add_dependencies(test_language_titles echo_test_official_packs)
foreach(code IN LISTS ECHO_OFFICIAL_LANGUAGES)
    add_test(NAME test_language_titles_${code} COMMAND test_language_titles ${code})
    set_tests_properties(test_language_titles_${code} PROPERTIES COST 200)
endforeach()

echo_add_unit_test(NAME test_equalizer_browser
    SOURCES app/test_equalizer_browser.c app/fake_hal.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/settings
)

echo_add_unit_test(NAME test_equalizer_screen
    SOURCES app/test_equalizer_screen.c support/screen_snapshot.c
    LIBRARIES echo_app
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_usb_screen
    SOURCES app/test_usb_screen.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
        support/test_glyph_face.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
target_compile_definitions(test_usb_screen PRIVATE ECHO_OFFICIAL_PACKS="${ECHO_OFFICIAL_PACKS}")
add_dependencies(test_usb_screen echo_test_official_packs)
echo_add_unit_test(NAME test_usb_dac_looks
    SOURCES app/test_usb_dac_looks.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack m
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
target_compile_definitions(test_usb_dac_looks PRIVATE ECHO_OFFICIAL_PACKS="${ECHO_OFFICIAL_PACKS}")
add_dependencies(test_usb_dac_looks echo_test_official_packs)
echo_add_unit_test(NAME test_wire_boot
    SOURCES app/test_wire_boot.c app/fake_hal.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_usb_meter
    SOURCES app/test_usb_meter.c
    LIBRARIES echo_app
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_usb_dac_menu
    SOURCES app/test_usb_dac_menu.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_charge_screen
    SOURCES app/test_charge_screen.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
        ${CMAKE_CURRENT_SOURCE_DIR}/support
)
target_compile_definitions(test_charge_screen PRIVATE ECHO_OFFICIAL_PACKS="${ECHO_OFFICIAL_PACKS}")
add_dependencies(test_charge_screen echo_test_official_packs)

echo_add_unit_test(NAME test_english_layout
    SOURCES app/test_english_layout.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_app
    SOURCES app/test_app.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
set_tests_properties(test_app PROPERTIES COST 1000)
echo_add_unit_test(NAME test_release_diagnostics
    SOURCES app/test_release_diagnostics.c ${PROJECT_SOURCE_DIR}/src/app/diagnostics_menu_release.c
        app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_draw_profile
    SOURCES app/test_draw_profile.c
    LIBRARIES echo_app
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_track_removal
    SOURCES app/test_track_removal.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
echo_add_unit_test(NAME test_folder_view
    SOURCES app/test_folder_view.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_player
    SOURCES app/test_player.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_player_cue
    SOURCES app/test_player_cue.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_player_transitions
    SOURCES app/test_player_transitions.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_spoken_word
    SOURCES app/test_spoken_word.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_cover_cache
    SOURCES app/test_cover_cache.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_cover_sharpen
    SOURCES app/test_cover_sharpen.c app/large_covers.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_scan_guard
    SOURCES app/test_scan_guard.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_battery_model
    SOURCES app/test_battery_model.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_stores
    SOURCES app/test_stores.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_headphone_store
    SOURCES app/test_headphone_store.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_headphone_editor
    SOURCES app/test_headphone_editor.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
echo_add_unit_test(NAME test_browse_screen
    SOURCES app/test_browse_screen.c app/fake_hal.c app/tape_fixture.c support/text_spy.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
target_compile_definitions(test_browse_screen PRIVATE ECHO_OFFICIAL_PACKS="${ECHO_OFFICIAL_PACKS}")
add_dependencies(test_browse_screen echo_test_official_packs)
echo_add_unit_test(NAME test_up_next_screen
    SOURCES app/test_up_next_screen.c app/fake_hal.c app/tape_fixture.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_cover_placeholders
    SOURCES app/test_cover_placeholders.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_cover_flow_order
    SOURCES app/test_cover_flow_order.c app/large_covers.c app/fake_hal.c support/text_spy.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
        ${PROJECT_SOURCE_DIR}/src/gfx
)
target_compile_definitions(test_cover_flow_order PRIVATE ECHO_OFFICIAL_PACKS="${ECHO_OFFICIAL_PACKS}")
add_dependencies(test_cover_flow_order echo_test_official_packs)
echo_add_unit_test(NAME test_icons
    SOURCES ui/test_icons.c
    LIBRARIES echo_app
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
add_executable(icon_sheet ui/icon_sheet.c)
target_link_libraries(icon_sheet PRIVATE echo_ui echo_options)
add_test(NAME icon_sheet_renders COMMAND icon_sheet ${CMAKE_BINARY_DIR}/icon_sheet.png)
echo_add_unit_test(NAME test_board_layout
    SOURCES app/test_board_layout.c
    LIBRARIES echo_app
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_now_playing_screen
    SOURCES app/test_now_playing_screen.c app/fake_hal.c support/screen_snapshot.c support/text_spy.c
    LIBRARIES echo_app echo_library_scan
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)
echo_add_unit_test(NAME test_key_test_screen
    SOURCES app/test_key_test_screen.c app/fake_hal.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_scan
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_diagnostics_values
    SOURCES app/test_diagnostics_values.c app/fake_hal.c
    LIBRARIES echo_app echo_library_scan
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_bluetooth_link
    SOURCES app/test_bluetooth_link.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_unit_test(NAME test_bluetooth_screen
    SOURCES app/test_bluetooth_screen.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_quick_settings
    SOURCES app/test_quick_settings.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_quick_settings_screen
    SOURCES app/test_quick_settings_screen.c app/fake_hal.c support/text_spy.c
            support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

echo_add_unit_test(NAME test_value_entry
    SOURCES app/test_value_entry.c
    LIBRARIES echo_app
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_parametric_screen
    SOURCES app/test_parametric_screen.c app/fake_hal.c support/screen_snapshot.c support/text_spy.c
    LIBRARIES echo_app echo_library_scan echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

echo_add_unit_test(NAME test_charge_lifecycle
    SOURCES app/test_charge_lifecycle.c app/fake_hal.c support/text_spy.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

echo_add_unit_test(NAME test_check_progress
    SOURCES app/test_check_progress.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_music_walk_progress
    SOURCES app/test_music_walk_progress.c ${PROJECT_SOURCE_DIR}/src/app/music_walk.c
    LIBRARIES echo_core echo_library_scan echo_hal echo_gfx echo_settings
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/app/include
)

echo_add_unit_test(NAME test_cassette_now_playing
    SOURCES app/test_cassette_now_playing.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

echo_add_unit_test(NAME test_cassette_album
    SOURCES app/test_cassette_album.c app/fake_hal.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_cassette_cover
    SOURCES app/test_cassette_cover.c app/fake_hal.c support/screen_snapshot.c
        support/text_spy.c support/theme_sweep.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

echo_add_unit_test(NAME test_tape_deck
    SOURCES app/test_tape_deck.c app/fake_hal.c support/text_spy.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/gfx
)

echo_add_unit_test(NAME test_meter_now_playing
    SOURCES app/test_meter_now_playing.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

echo_add_unit_test(NAME test_scope_now_playing
    SOURCES app/test_scope_now_playing.c app/fake_hal.c support/screen_snapshot.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)

if(TARGET player_sim_glyphs)
    add_executable(meter_style_captures app/meter_style_captures.c app/fake_hal.c)
    target_link_libraries(meter_style_captures PRIVATE echo_app echo_library_fixtures echo_device_logic
        player_sim_glyphs echo_check echo_options m)
    target_include_directories(meter_style_captures PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/meter_style_frames)
    add_test(NAME meter_style_captures
        COMMAND meter_style_captures ${CMAKE_CURRENT_BINARY_DIR}/meter_style_frames
    )
    add_executable(tape_deck_captures app/tape_deck_captures.c app/fake_hal.c)
    target_link_libraries(tape_deck_captures PRIVATE echo_app echo_library_fixtures echo_device_logic
        player_sim_glyphs echo_check echo_options)
    target_include_directories(tape_deck_captures PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/tape_deck_frames)
    add_test(NAME tape_deck_captures
        COMMAND tape_deck_captures ${CMAKE_CURRENT_BINARY_DIR}/tape_deck_frames
    )
    add_executable(sunset_disc_captures app/sunset_disc_captures.c app/fake_hal.c)
    target_link_libraries(sunset_disc_captures PRIVATE echo_app echo_library_fixtures echo_device_logic
        player_sim_glyphs echo_check echo_options m)
    target_include_directories(sunset_disc_captures PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
    add_executable(bluetooth_screen_captures app/bluetooth_screen_captures.c app/fake_hal.c)
    target_link_libraries(bluetooth_screen_captures PRIVATE echo_app echo_library_fixtures
        echo_device_logic player_sim_glyphs echo_check echo_options)
    target_include_directories(bluetooth_screen_captures PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
endif()

echo_add_unit_test(NAME test_sunset_scene
    SOURCES app/test_sunset_scene.c app/fake_hal.c
    LIBRARIES echo_app echo_library_fixtures
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
echo_add_language_pack(ar ECHO_ARABIC_PACK)
echo_add_language_pack(he ECHO_HEBREW_PACK)
add_custom_target(echo_test_rtl_packs DEPENDS ${ECHO_ARABIC_PACK} ${ECHO_HEBREW_PACK})

echo_add_unit_test(NAME test_extra_font
    SOURCES app/test_extra_font.c app/fake_hal.c support/test_glyph_face.c
    LIBRARIES echo_app echo_library_fixtures echo_test_pack
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/app
)
target_compile_definitions(test_extra_font PRIVATE
    ECHO_ARABIC_PACK="${ECHO_ARABIC_PACK}"
    ECHO_HEBREW_PACK="${ECHO_HEBREW_PACK}"
)
add_dependencies(test_extra_font echo_test_rtl_packs)
