add_library(echo_app STATIC
    ab_repeat.c
    app.c
    app_input.c
    app_power.c
    app_render.c
    standby.c
    cassette_art.c
    modules/listening_module.c
    screens/listening_screen.c
    screens/moments_screen.c
    screens/lyrics_screen.c
    screens/listening_work.c
    screens/recap_cards.c
    ink_contrast.c
    screens/smart_list_screen.c
    discovery_screen.c
    discovery_draw.c
    discovery_text.c
    discovery_preferences.c
    discovery_playback.c
    order_publish.c
    order_adopt.c
    disc_playback_view.c
    path_file.c
    store_file.c
    personal_tags.c
    player_jump.c
    player_disc_time.c
    player_policy.c
    player_storage.c
    player_queue.c
    queue_edits.c
    queue_actions.c
    track_removal.c
    hidden_tracks.c
    hidden_choice.c
    settings_backup.c
    mixtape_store.c
    mixtape_export.c
    mixtape_ui.c
    cassette_ui.c
    mixtape_screen.c
    button_settings.c
    button_store.c
    home_editor.c
    theme_palette.c
    theme_pack.c
    theme_runtime.c
    theme_render.c
    theme_art.c
    theme_catalog.c
    theme_picker.c
    theme_signature.c
    theme_crypto_curve.c
    theme_crypto_sha512.c
    listening_effects.c
    listening_store.c
    listening_store_view.c
    listening_clear.c
    card_files.c
    app_screens.c
    app_screens_home.c
    bluetooth_link.c
    bluetooth_link_ui.c
    bluetooth_link_choose.c
    bluetooth_store.c
    bluetooth_store_read.c
    board_layout.c
    board_cover_layout.c
    browse_screen.c
    browse_view.c
    song_actions.c
    song_folder.c
    browse_sections.c
    cover_cache.c
    extra_font.c
    extra_font_usb.c
    cover_cache_half.c
    cover_sharpen.c
    cover_placeholders.c
    default_theme.c
    default_theme_metrics.c
    favorite_playlist.c
    favorite_playlist_add.c
    favorite_playlist_attach.c
    favorites_store.c
    diagnostics_values.c
    diagnostics_rows.c
    about_layout.c
    draw_profile.c
    equalizer_presets.c
    equalizer_ui.c
    frame_overlay.c
    home_art.c
    home_art_init.c
    cover_tint_theme.c
    home_art_backdrop.c
    language.c
    language_attach.c
    language_list.c
    language_picker.c
    missing_fonts.c
    notice_band.c
    language_module.c
    library_rescan.c
    library_rescan_support.c
    library_rescan_text.c
    music_check.c
    music_check_boot.c
    music_check_change.c
    music_check_version.c
    music_walk.c
    music_record.c
    library_store.c
    library_store_open.c
    modules/extension_module.c
    menu_hold.c
    wheel_control.c
    modules/library_module.c
    modules/settings_module.c
    modules/equalizer_module.c
    modules/views_module.c
    modules/playing_module.c
    modules/stage_module.c
    screens/discman_now_playing.c
    modules/format_module.c
    artist_album.c
    player.c
    player_restore.c
    plug_modes.c
    screen_modules.c
    settings_preview.c
    settings_screens.c
    screens/set_clock_screen.c
    screens/set_clock_summary.c
    settings_actions.c
    screens/quick_settings_screen.c
    settings_store.c
    battery_model.c
    battery_model_read.c
    battery_follow.c
    settings_store_read.c
    audio_settings.c
    parametric_calls.c
    parametric_store.c
    parametric_store_save.c
    headphone_store.c
    headphone_store_file.c
    headphone_parameters.c
    headphone_store_path.c
    headphone_store_edit.c
    headphone_editor.c
    spoken_store.c
    spoken_store_view.c
    store_copies.c
    start_stores.c
    wall_time.c
    screens/bluetooth_screen.c
    screens/card_format_screen.c
    screens/calendar_screen.c
    screens/cassette_flip_screen.c
    screens/clock_screen.c
    screens/charge_screen.c
    screens/charge_rate.c
    screens/charge_art.c
    screens/cover_flow_screen.c
    screens/equalizer_screen.c
    screens/parametric_screen.c
    screens/sound_shaping_screen.c
    screens/equalizer_browser.c
    screens/equalizer_plot.c
    screens/neon_art.c
    screens/playing_work.c
    screens/meter_now_playing.c
    screens/meter_ballistics.c
    screens/scope_now_playing.c
    screens/scope_trace.c
    screens/sunset_scene.c
    screens/sunset_art.c
    screens/cassette_now_playing.c
    screens/now_playing_screen.c
    screens/now_playing_transport.c
    screens/now_playing_cover.c
    cover_tint.c
    screens/now_playing_keys.c
    screens/now_playing_fallback.c
    screens/plug_chooser.c
    screens/plug_art.c
    screens/up_next_screen.c
    screens/wire_boot.c
)
if(ECHO_RELEASE)
    target_sources(echo_app PRIVATE diagnostics_menu_release.c)
else()
    target_sources(echo_app PRIVATE diagnostics_menu.c debug_loop.c debug_runner.c debug_runner_begin.c
        debug_requests.c debug_screenshot.c debug_steps.c modules/debug_module.c settings_choose.c
        screens/key_test_screen.c)
endif()
if(ECHO_BUILD_DEVICE)
    target_sources(echo_app PRIVATE extension_calls.c clock_set_call.c screens/charge_level_text.c)
    target_compile_definitions(echo_app PRIVATE ECHO_USB_OVERLAY_RENDERER)
    if(NOT ECHO_RELEASE)
        target_sources(echo_app PRIVATE debug_frames.c)
    endif()
else()
    list(TRANSFORM ECHO_RESCAN_OVERLAY_APP_SOURCES PREPEND ${PROJECT_SOURCE_DIR}/ OUTPUT_VARIABLE
        echo_rescan_overlay_app_sources)
    list(TRANSFORM ECHO_USB_OVERLAY_APP_SOURCES PREPEND ${PROJECT_SOURCE_DIR}/ OUTPUT_VARIABLE
        echo_usb_overlay_app_sources)
    target_sources(echo_app PRIVATE modules/linked_modules.c ${echo_rescan_overlay_app_sources}
        ${echo_usb_overlay_app_sources})
endif()
target_include_directories(echo_app PUBLIC include PRIVATE .)
if(CMAKE_CROSSCOMPILING AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    if(NOT ECHO_RELEASE)
        set_source_files_properties(debug_loop.c debug_requests.c debug_runner.c debug_screenshot.c
            debug_steps.c draw_profile.c frame_overlay.c PROPERTIES COMPILE_OPTIONS -Oz)
    endif()
endif()
target_link_libraries(echo_app
    PUBLIC echo_core echo_gfx echo_ui echo_fonts echo_library echo_playback echo_settings echo_hal
    PRIVATE echo_options echo_compact echo_lto
)

target_include_directories(echo_app PRIVATE ${PROJECT_SOURCE_DIR}/third_party/monocypher)

set_source_files_properties(theme_crypto_curve.c theme_crypto_sha512.c PROPERTIES COMPILE_OPTIONS -w)
