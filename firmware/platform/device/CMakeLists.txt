set(ECHO_PANEL_SOURCE board/panel_${BOARD_PANEL_DRIVER}.c)
set(ECHO_BLUETOOTH_SOURCE board/bluetooth.c board/audio_bluetooth.c)
if(BOARD_BLUETOOTH_MODULE_BYTES)
    set(ECHO_BLUETOOTH_SOURCE board/bluetooth_loader.c)
endif()
if(DEFINED BOARD_BLUETOOTH_ROUTE_PIN)
    set_property(SOURCE board/bluetooth.c board/bluetooth_loader.c APPEND PROPERTY
        COMPILE_DEFINITIONS BOARD_BLUETOOTH_ROUTE_PIN=${BOARD_BLUETOOTH_ROUTE_PIN})
endif()
set_property(SOURCE board/debug_rtc.c board/wall_time.c APPEND PROPERTY
    COMPILE_DEFINITIONS BOARD_HAS_RTC=${BOARD_HAS_RTC})

if(BOARD_SHARED_CLOCK)
    set_property(SOURCE board/wall_time.c board/ledger_module.c APPEND PROPERTY
        COMPILE_DEFINITIONS BOARD_SHARED_CLOCK=1)
endif()

add_executable(echo_device
    board/audio.c
    board/audio_dsp.c
    board/audio_effects.c
    board/audio_process.c
    board/audio_source.c
    ${ECHO_BLUETOOTH_SOURCE}
    board/clock.c
    board/clock_switch.c
    board/core1.c
    board/cru.c
    board/dac.c
    board/dac_live.c
    board/dac_i2c.c
    board/dmac.c
    board/display.c
    board/emmc.c
    board/extension.c
    board/extension2_calls.c
    board/fifo_words.c
    board/glyphs.c
    board/gpio.c
    board/jack.c
    board/language.c
    board/loader_reboot.c
    board/input.c
    board/libc.c
    board/internal_volume.c
    board/main.c
    board/mmc.c
    board/overlay.c
    board/panic.c
    board/power.c
    board/scratch.c
    board/sd.c
    board/start_info.c
    board/watchdog.c
    board/startup.c
    board/storage.c
    board/storage_reserve.c
    board/persist_module.c
    board/system.c
    board/trial.c
    board/update_request.c
    board/usb.c
    board/usb_listen.c
    board/usb_report.c
    board/wall_time.c
    board/wide_divide.c
)
target_sources(echo_device PRIVATE ${ECHO_PANEL_SOURCE})
if(BOARD_SHARED_CLOCK)
    target_sources(echo_device PRIVATE board/ledger_module.c)
endif()
target_include_directories(echo_device PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
if(NOT ECHO_RELEASE)
    target_sources(echo_device PRIVATE board/debug_probes.c board/debug_session.c board/profiler.c
        board/trial_script.c)
    set(ECHO_PROFILE_BUCKET_SHIFT 7)
endif()
set(ECHO_CORE1_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/core1/core1.ld)
add_executable(echo_core1
    core1/main.c
    core1/startup.c
    board/libc.c
)
set_target_properties(echo_core1 PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS ${ECHO_CORE1_LINKER_SCRIPT}
)
target_include_directories(echo_core1 PRIVATE board)
target_link_libraries(echo_core1 PRIVATE echo_codec echo_device_logic echo_options)
target_compile_options(echo_core1 PRIVATE -flto)
target_link_options(echo_core1 PRIVATE
    -flto -O2
    -T${ECHO_CORE1_LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/echo_core1.map
)
function(echo_add_core1_codec name)
    cmake_parse_arguments(ARG "" "LINKER_SCRIPT;OUTPUT_VAR" "SOURCES;LIBRARIES" ${ARGN})
    set(target echo_core1_${name})
    set(script ${CMAKE_CURRENT_SOURCE_DIR}/core1/${ARG_LINKER_SCRIPT})
    set(binary ${CMAKE_CURRENT_BINARY_DIR}/core1_${name}.bin)
    add_executable(${target}
        ${ARG_SOURCES}
        core1/startup.c
        board/libc.c
    )
    set_target_properties(${target} PROPERTIES
        SUFFIX .elf
        LINK_DEPENDS ${script}
    )
    target_include_directories(${target} PRIVATE board)
    target_compile_options(${target} PRIVATE -flto)
    target_link_libraries(${target} PRIVATE echo_device_logic ${ARG_LIBRARIES} echo_options gcc)
    target_link_options(${target} PRIVATE
        -flto -O2
        -T${script}
        -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${target}.map
    )
    add_custom_command(
        OUTPUT ${binary}
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${target}> core1_${name}.bin
        DEPENDS ${target}
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        VERBATIM
    )
    set(${ARG_OUTPUT_VAR} ${binary} PARENT_SCOPE)
endfunction()
echo_add_core1_codec(mp3
    SOURCES core1/mp3_main.c core1/no_heap.c
    LINKER_SCRIPT core1_mp3.ld
    LIBRARIES echo_libmad
    OUTPUT_VAR ECHO_CORE1_MP3_BINARY
)
echo_add_core1_codec(m4a
    SOURCES core1/m4a_main.c core1/heap.c
    LINKER_SCRIPT core1_m4a.ld
    LIBRARIES echo_faad echo_codec
    OUTPUT_VAR ECHO_CORE1_M4A_BINARY
)
echo_add_core1_codec(vorbis
    SOURCES core1/vorbis_main.c
    LINKER_SCRIPT core1_vorbis.ld
    LIBRARIES echo_tremor
    OUTPUT_VAR ECHO_CORE1_VORBIS_BINARY
)
echo_add_core1_codec(opus
    SOURCES core1/opus_main.c
    LINKER_SCRIPT core1_opus.ld
    LIBRARIES echo_opus
    OUTPUT_VAR ECHO_CORE1_OPUS_BINARY
)
echo_add_core1_codec(dsd
    SOURCES core1/dsd_main.c core1/eq_pipe_main.c core1/usb_eq_main.c
        logic/equalizer.c logic/equalizer_design.c
        ${PROJECT_SOURCE_DIR}/src/core/parametric.c
        ${PROJECT_SOURCE_DIR}/src/core/parametric_curve.c
        ${PROJECT_SOURCE_DIR}/src/core/parametric_bound.c
    LINKER_SCRIPT core1_dsd.ld
    OUTPUT_VAR ECHO_CORE1_DSD_BINARY
)
target_compile_definitions(echo_core1_dsd PRIVATE CORE1_TICK_HANDLER=core1_dsd_tick)
echo_add_core1_codec(ape
    SOURCES core1/ape_main.c logic/wavpack_header.c
    LINKER_SCRIPT core1_ape.ld
    OUTPUT_VAR ECHO_CORE1_APE_BINARY
)
echo_add_core1_codec(wma
    SOURCES core1/wma_main.c
    LINKER_SCRIPT core1_wma.ld
    LIBRARIES echo_wma
    OUTPUT_VAR ECHO_CORE1_WMA_BINARY
)
set(ECHO_CORE1_BINARY ${CMAKE_CURRENT_BINARY_DIR}/core1.bin)
add_custom_command(
    OUTPUT ${ECHO_CORE1_BINARY}
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:echo_core1> core1.bin
    DEPENDS echo_core1
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    VERBATIM
)

set(ECHO_OVERLAY_IMPORTS
    hal_bluetooth_status
    app_standby
    app_release_audio
    hal_display_set_brightness
    hal_display_set_power
    COVER_CACHE_PATH
    LIBRARY_SCRATCH_PATH
    LIBRARY_STORE_PATH
    MUSIC_CHECK_PATH
    hal_clock_wall
    hal_system_extension_code
    hal_system_extension2_code
    sort_key_make
    sort_path_key_compare
    case_fold_make
    wireframe_line
    mix_identity_decode
    mix_identity_equal
    USB_AUDIO_RATES
    app_animate_notice
    app_show_notice
    app_show_progress
    app
    app_render_state
    app_notice
    app_power_state
    app_jobs
    app_settings
    app_headphones
    app_player
    app_capture_settings
    app_board_theme
    app_render
    app_render_area
    app_set_display
    app_light_after_first_frame
    frame_diff_mask
    usb_screen_draw_fallback
    player_set_wired_steps
    player_save
    settings_store_save
    board_overlay_dsp_module
    app_theme_pack_active
    app_theme
    charge_screen_text
    charge_screen_usb_title
    brand_mark_draw
    brand_mark_disc
    canvas_fill_rect
    canvas_outline_rect
    canvas_fill_gradient
    canvas_clipped
    font_find_glyph
    font_pack_hold
    font_pack_extra_attached
    fat_reserve
    hal_file_grow
    fat_mountable
    fat_delete
    fat_long_name
    hal_file_reserve
    hal_file_publish
    hal_file_stage
    footer_hints_height
    footer_hints_draw
    label_draw
    label_draw_serviced
    label_draw_wrapped
    label_draw_wrapped_serviced
    label_centered_area
    label_wrap_count
    label_wrap_line
    text_width
    text_digit_width
    status_bar_draw
    text_draw_glyph_scaled
    utf8_next
    app_usb_battery_changed
    board_audio_set_attenuation
    board_audio_set_stream_service
    AUDIO_PORT
    board_core1_start_stream
    board_core1_stop
    board_audio_stream_buffer
    board_audio_stream_close
    board_audio_stream_consumed
    board_audio_stream_open
    board_audio_stream_pause
    board_audio_stream_play
    board_audio_stream_ring
    board_display_service
    board_extension_start
    board_wait_for_key
    board_wait_for_power_hold
    board_wall_time_set
    emmc_read
    emmc_start
    emmc_volume_read
    emmc_volume_write
    emmc_write
    EMMC_HOST
    fifo_words_read
    fifo_words_write
    mmc_command
    mmc_set_clock
    SD_MMC_HOST
    sd_card_info
    sd_card_ready
    hal_audio_service
    hal_audio_headphones
    headphone_audio_limit
    headphone_audio_follow_steps_anchored
    headphone_audio_defaults
    headphone_audio_sample
    hal_audio_set_volume
    hal_clock_milliseconds
    hal_clock_microseconds
    fat_open_directory
    hal_file_volume
    hal_storage_usb_busy
    drive_path_internal
    hal_file_combined
    MUSIC_CHECK_PATH
    hal_system_version
    storage_listing
    board_route_volume
    fat_collect_long_name
    fat_entry_file
    fat_long_name_applies
    fat_next_utf16
    fat_read_entry
    fat_short_name_text
    fat_trimmed_length
    exfat_file_from_set
    exfat_find_entry
    exfat_read_names
    exfat_read_set
    hal_file_close
    hal_file_open
    hal_file_read
    hal_file_write
    hal_file_write_at
    hal_file_write_open
    hal_system_borrow_listing
    hal_system_borrow_scratch
    hal_system_clock_mhz
    hal_system_keep_alive
    hal_system_set_clock_mhz
    hal_input_next_event
    hal_input_waiting
    hal_power_cable
    hal_power_battery
    hal_power_usb_host
    hal_power_off
    i18n_format
    i18n_format_counts
    i18n_format_text
    i18n_text
    image_crc_update
    internal_volume_remount
    sd_eject
    sd_present
    sd_read
    sd_sector_count
    sd_start
    sd_start_log
    sd_write
    usb_connect
    usb_flush_fifos
    usb_power_down
    usb_report_append_hex
    usb_power_up
    usb_session_stop_listening
    usb_silence_audio
    usb_vbus_present
    text_set_service
    canvas_blend_pixel
    color_between
    font_line_height
    hal_audio_jack
    hal_audio_set_gain
    hal_audio_set_output
    hal_audio_stats
    hal_system_request_usb_mode
    record_art_draw
    label_draw_paragraph
    list_view_draw
    list_view_fit_rows
    list_view_init
    list_view_move
    list_view_row_area
    rect_is_empty
    theme_is_portrait
    hal_audio_set_headphones
    board_audio_dsp_load
    board_audio_dsp_borrow
    board_audio_dsp_return
    string_builder_append
    string_builder_append_char
    string_builder_append_unsigned
    string_builder_make
    wire_motion_end
    wire_motion_progress
    wire_motion_run
)
if(BOARD_OPEN_REEL)
    list(APPEND ECHO_OVERLAY_IMPORTS home_art_draw_progress)
endif()
if(BOARD_SHARED_CLOCK)
    list(APPEND ECHO_OVERLAY_IMPORTS board_shared_clock)
endif()
if(BOARD_POWER_HAS_DAC_CHARGE)
    list(APPEND ECHO_OVERLAY_IMPORTS hal_power_battery_care hal_power_use_battery_care)
endif()
if(BOARD_DITHERED_GRADIENTS)
    list(APPEND ECHO_OVERLAY_IMPORTS gradient_fill)
endif()
if(BOARD_COMPACT_DISPLAY)
    list(APPEND ECHO_OVERLAY_IMPORTS footer_hints_draw_inline footer_hints_key_name)
endif()
if(ECHO_BOARD MATCHES "^mini-")
    list(APPEND ECHO_OVERLAY_IMPORTS footer_hints_draw_compact)
endif()
if(NOT ECHO_RELEASE)
    list(APPEND ECHO_OVERLAY_IMPORTS
        app_battery_estimate
        app_debug_frame_sources
        draw_profile_average_us
        frame_stats_average_us
        board_battery_gauge
        board_debug_audio
        board_dac_diagnostics
        dac_path_is_up
        board_debug_battery
        board_debug_interrupted_line
        board_debug_loop
        board_debug_usb_forced
        board_debug_history
        board_display_lit
        board_usb_core_powered
        board_debug_usb_kept_on
        board_idle_microseconds
        board_power_charge_pin
        board_power_display
        board_pc_profile
        board_profile_held
        board_profile_wait
        board_restart
        debug_loop_event
        debug_loop_log
        debug_loop_refusals
        debug_loop_boot_times
        debug_runner
        debug_runner_note_state
        debug_runner_script
        hal_internal_file_read
        hal_internal_file_reserve
        hal_internal_file_write
        hal_internal_file_write_at
        hal_system_core1_load
        hal_system_idle_microseconds
        hal_system_restart_pending
        board_start_info
        hal_system_version
    )
    if(ECHO_USB_SCREEN_CAPTURES)
        list(APPEND ECHO_OVERLAY_IMPORTS strip_renderer_render)
    endif()
endif()
set(ECHO_DEVICE_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/board/rknanod.ld)
set_target_properties(echo_device PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS ${ECHO_DEVICE_LINKER_SCRIPT}
)
set_source_files_properties(board/libc.c board/startup.c board/wide_divide.c PROPERTIES
    COMPILE_OPTIONS "-fno-builtin;-fno-tree-loop-distribute-patterns;-fno-lto"
)
if(CMAKE_CROSSCOMPILING)
    set_property(SOURCE board/libc.c APPEND PROPERTY COMPILE_OPTIONS
        "$<$<STREQUAL:$<TARGET_PROPERTY:NAME>,echo_device>:-Os>")
    set_source_files_properties(
        board/audio.c
        board/audio_bluetooth.c
        board/audio_dsp.c
        board/audio_effects.c
        board/audio_process.c
        board/audio_source.c
        board/bluetooth.c
        board/bluetooth_loader.c
        board/clock.c
        board/clock_switch.c
        board/cru.c
        board/core1.c
        board/dac.c
        board/dac_live.c
        board/dac_i2c.c
        board/display.c
        board/dmac.c
        board/emmc.c
        board/sd.c
        board/storage.c
        board/storage_reserve.c
        board/persist_module.c
        board/usb.c
        board/debug_battery_trace.c
        board/debug_report_file.c
        board/debug_rtc.c
        board/debug_rtc_calls.c
        board/debug_script_file.c
        board/debug_session.c
        board/debug_usb_power.c
        board/extension.c
        board/glyphs.c
        board/gpio.c
        board/input.c
        board/internal_volume.c
        board/jack.c
        board/language.c
        board/language_descriptor.c
        board/loader_reboot.c
        board/main.c
        board/mmc.c
        board/overlay.c
        ${ECHO_PANEL_SOURCE}
        board/panic.c
        board/power.c
        board/profiler.c
        board/scratch.c
        board/start_info.c
        board/system.c
        board/trial.c
        board/update.c
        board/update_request.c
        board/wall_time.c
        board/watchdog.c
        logic/rtc_registers.c
        board/usb_dac_session.c
        board/usb_listen.c
        board/usb_report.c
        board/usb_session.c
        ${PROJECT_SOURCE_DIR}/src/app/library_rescan_job.c
        ${PROJECT_SOURCE_DIR}/src/app/hidden_scan.c
        ${PROJECT_SOURCE_DIR}/src/app/scan_guard.c
        ${PROJECT_SOURCE_DIR}/src/app/missing_fonts.c
        ${PROJECT_SOURCE_DIR}/src/app/missing_fonts_record.c
        PROPERTIES COMPILE_OPTIONS -Os
    )
    set_source_files_properties(board/extension2_calls.c PROPERTIES COMPILE_OPTIONS -Oz)
    set_property(SOURCE ${PROJECT_SOURCE_DIR}/src/library/library_browse.c
        TARGET_DIRECTORY echo_library APPEND PROPERTY COMPILE_OPTIONS -Oz)
    set_property(SOURCE ${PROJECT_SOURCE_DIR}/src/playback/play_queue.c
        TARGET_DIRECTORY echo_playback APPEND PROPERTY COMPILE_OPTIONS -Oz)
    if(NOT ECHO_RELEASE)
        set_source_files_properties(board/debug_battery_trace.c board/debug_poke.c
            board/debug_probes.c board/debug_report_file.c board/debug_rtc.c
            board/debug_rtc_calls.c board/debug_script_file.c board/debug_session.c
            board/debug_usb_power.c board/panic.c board/persist_module.c board/profiler.c
            board/trial.c board/trial_script.c board/usb_report.c
            PROPERTIES COMPILE_OPTIONS -Oz)
        # Keep the boot zeroing loop, FIFO transfers and division on their normal -O2 path.
        get_target_property(compact_sources echo_device SOURCES)
        list(REMOVE_ITEM compact_sources board/startup.c board/fifo_words.c board/wide_divide.c)
        get_target_property(compact_flags echo_compact INTERFACE_COMPILE_OPTIONS)
        list(REMOVE_ITEM compact_flags -Os)
        set_property(SOURCE ${compact_sources} APPEND PROPERTY COMPILE_OPTIONS
            "$<$<STREQUAL:$<TARGET_PROPERTY:NAME>,echo_device>:${compact_flags}>")
        set_property(SOURCE
            ${PROJECT_SOURCE_DIR}/src/app/debug_loop.c
            ${PROJECT_SOURCE_DIR}/src/app/debug_runner.c
            ${PROJECT_SOURCE_DIR}/src/app/frame_overlay.c
            TARGET_DIRECTORY echo_app APPEND PROPERTY COMPILE_OPTIONS -Oz)
    endif()
endif()
target_link_libraries(echo_device PRIVATE echo_app echo_device_logic echo_options echo_lto)
list(TRANSFORM ECHO_OVERLAY_IMPORTS PREPEND "-Wl,--require-defined=" OUTPUT_VARIABLE
    ECHO_OVERLAY_IMPORT_OPTIONS)
if(NOT ECHO_RELEASE)
    target_link_options(echo_device PRIVATE
        -Wl,--defsym=device_profile_bucket_shift=${ECHO_PROFILE_BUCKET_SHIFT})
endif()
target_link_options(echo_device PRIVATE
    -Os -flto -flto-partition=one
    $<$<BOOL:${BOARD_BLUETOOTH_MODULE_BYTES}>:-Wl,--defsym=device_bluetooth_bytes=${BOARD_BLUETOOTH_MODULE_BYTES}>
    $<$<NOT:$<BOOL:${ECHO_RELEASE}>>:-Oz;-fipa-pta>
    ${ECHO_OVERLAY_IMPORT_OPTIONS}
    -T${ECHO_DEVICE_LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/echo_device.map
)

set(ECHO_OVERLAY_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/overlay/rescan_overlay.ld)
add_executable(echo_rescan_overlay
    overlay/rescan_overlay.c
    ${PROJECT_SOURCE_DIR}/src/app/library_rescan_job.c
    ${PROJECT_SOURCE_DIR}/src/app/music_check_file.c
    ${PROJECT_SOURCE_DIR}/src/app/library_rescan_text.c
    ${PROJECT_SOURCE_DIR}/src/app/hidden_scan.c
    ${PROJECT_SOURCE_DIR}/src/app/scan_guard.c
    ${PROJECT_SOURCE_DIR}/src/app/missing_fonts.c
    ${PROJECT_SOURCE_DIR}/src/app/missing_fonts_record.c
    ${PROJECT_SOURCE_DIR}/src/library/lyrics.c
    ${PROJECT_SOURCE_DIR}/src/library/lyrics_embed.c
    board/storage_list.c
    logic/fat_list.c
    logic/exfat_list.c
    logic/fat_utf8.c
)
target_compile_options(echo_rescan_overlay PRIVATE -Os)
target_include_directories(echo_rescan_overlay PRIVATE
    board
    logic
    ${PROJECT_SOURCE_DIR}/src/app
    $<TARGET_PROPERTY:echo_device_logic,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:echo_app,INTERFACE_INCLUDE_DIRECTORIES>
)
set_target_properties(echo_rescan_overlay PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS "${ECHO_OVERLAY_LINKER_SCRIPT};$<TARGET_FILE:echo_device>"
)
add_dependencies(echo_rescan_overlay echo_device)
target_link_libraries(echo_rescan_overlay PRIVATE echo_library_scan echo_options echo_compact gcc)
target_link_options(echo_rescan_overlay PRIVATE
    -fno-lto
    -T${ECHO_OVERLAY_LINKER_SCRIPT}
    -Wl,--just-symbols=$<TARGET_FILE:echo_device>
    -Wl,--allow-multiple-definition
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/echo_rescan_overlay.map
)

set(ECHO_USB_OVERLAY_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/overlay/usb_overlay.ld)
set(ECHO_USB_SMALL_OPTIONS
    -Os
    -flto
    -ffat-lto-objects
    -fno-schedule-insns2
    -fno-move-loop-invariants
    -fno-inline-small-functions
    -fno-caller-saves
    -fno-forward-propagate
    -fno-reorder-blocks
    -fno-tree-dominator-opts
    -fno-tree-loop-im
    -fno-tree-reassoc
    -fno-tree-tail-merge
)
add_library(echo_usb_looks OBJECT
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_dac_dial.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_dac_looks.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_dac_motion.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_dac_plan.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_figures.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/meter_ballistics.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/neon_art.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/scope_trace.c
    ${PROJECT_SOURCE_DIR}/src/core/audio_visual.c
)
target_include_directories(echo_usb_looks PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app
    $<TARGET_PROPERTY:echo_app,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:echo_settings,INTERFACE_INCLUDE_DIRECTORIES>
)
target_link_libraries(echo_usb_looks PRIVATE echo_options)
target_compile_definitions(echo_usb_looks PRIVATE ECHO_VISUAL_SERVICE)
target_compile_options(echo_usb_looks PRIVATE
    -Os -flto -ffat-lto-objects)
add_executable(echo_usb_overlay
    $<TARGET_OBJECTS:echo_usb_looks>
    overlay/usb_overlay.c
    ${PROJECT_SOURCE_DIR}/src/app/app_usb.c
    ${PROJECT_SOURCE_DIR}/src/app/extra_font_usb.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/charge_level_text.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_screen.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_meter.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_dac_menu.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_screen_dac.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_screen_stats.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_screen_traffic.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_screen_terrain.c
    ${PROJECT_SOURCE_DIR}/src/gfx/text_style.c
    ${PROJECT_SOURCE_DIR}/src/core/headphone_audio_switch.c
    ${PROJECT_SOURCE_DIR}/src/app/headphone_parameters.c
    ${PROJECT_SOURCE_DIR}/src/settings/headphone_profile.c
    board/update.c
    board/time_file_take.c
    board/trial_module.c
    board/trial_record.c
    logic/slot_copy.c
    logic/updater.c
    logic/updater_install.c
    board/usb_dac_session.c
    board/usb_dac_stage.c
    board/time_file_take.c
    board/usb_figure.c
    logic/fat_delete.c
    board/usb_card.c
    board/usb_port.c
    board/usb_port_control.c
    board/usb_session.c
    board/volume_space_call.c
)
set_source_files_properties(${PROJECT_SOURCE_DIR}/src/gfx/text_style.c
    PROPERTIES COMPILE_OPTIONS -Os)
set_source_files_properties(
    ${PROJECT_SOURCE_DIR}/src/core/debug_span.c
    board/profiler_prepare.c
    PROPERTIES COMPILE_OPTIONS "-Os;-flto;-ffat-lto-objects")
set_source_files_properties(board/usb_card.c board/usb_port.c board/usb_port_control.c board/usb_session.c
    PROPERTIES COMPILE_OPTIONS
    "-Os;-flto;-ffat-lto-objects;-fno-caller-saves;-fno-tree-dominator-opts;-fno-reorder-blocks")
set_source_files_properties(
    ${PROJECT_SOURCE_DIR}/src/app/app_usb.c
    ${PROJECT_SOURCE_DIR}/src/app/extra_font_usb.c
    ${PROJECT_SOURCE_DIR}/src/app/headphone_parameters.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/meter_ballistics.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/neon_art.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/scope_trace.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_dac_dial.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_dac_looks.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_dac_menu.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_dac_motion.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_dac_plan.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_figures.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_meter.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_screen.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_screen_dac.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_screen_stats.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_screen_terrain.c
    ${PROJECT_SOURCE_DIR}/src/app/screens/usb_screen_traffic.c
    ${PROJECT_SOURCE_DIR}/src/core/audio_visual.c
    ${PROJECT_SOURCE_DIR}/src/core/headphone_audio_switch.c
    ${PROJECT_SOURCE_DIR}/src/settings/headphone_profile.c
    board/time_file_take.c
    board/trial_module.c
    board/trial_record.c
    board/update.c
    board/usb_dac_session.c
    board/usb_dac_stage.c
    board/usb_figure.c
    board/volume_space_call.c
    logic/fat_delete.c
    logic/slot_copy.c
    logic/updater.c
    logic/updater_install.c
    PROPERTIES COMPILE_OPTIONS
        "${ECHO_USB_SMALL_OPTIONS}")
if(NOT ECHO_RELEASE)
    target_sources(echo_usb_overlay PRIVATE board/debug_report_file.c board/debug_script_file.c)
    set_source_files_properties(
        ${PROJECT_SOURCE_DIR}/src/app/debug_frames.c
        ${PROJECT_SOURCE_DIR}/src/core/debug_script_parse.c
        board/debug_report_file.c
        board/debug_report_reads.c
        board/debug_script_file.c
        PROPERTIES COMPILE_OPTIONS "-Oz;-flto;-ffat-lto-objects")
    set_source_files_properties(
        ${PROJECT_SOURCE_DIR}/src/app/screens/charge_level_text.c
        PROPERTIES COMPILE_OPTIONS -Os)
    if(ECHO_USB_SCREEN_CAPTURES)
        target_sources(echo_usb_overlay PRIVATE board/usb_screen_capture.c)
    endif()
endif()
if(ECHO_BOARD STREQUAL "echo")
    target_sources(echo_usb_overlay PRIVATE logic/fat_list.c logic/exfat_list.c logic/fat_utf8.c)
    set_source_files_properties(logic/fat_list.c logic/exfat_list.c logic/fat_utf8.c
        PROPERTIES COMPILE_OPTIONS -Os)
endif()
if(BOARD_INPUT_HAS_WHEEL)
    target_sources(echo_usb_overlay PRIVATE ${PROJECT_SOURCE_DIR}/src/core/wheel_turn.c)
    set_source_files_properties(${PROJECT_SOURCE_DIR}/src/core/wheel_turn.c
        PROPERTIES COMPILE_OPTIONS -Oz)
endif()
set_target_properties(echo_usb_overlay PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS "${ECHO_USB_OVERLAY_LINKER_SCRIPT};$<TARGET_FILE:echo_device>"
)
add_dependencies(echo_usb_overlay echo_device)
target_include_directories(echo_usb_overlay PRIVATE
    board
    logic
    ${PROJECT_SOURCE_DIR}/src/app
    $<TARGET_PROPERTY:echo_app,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:echo_settings,INTERFACE_INCLUDE_DIRECTORIES>
)
target_link_libraries(echo_usb_overlay PRIVATE echo_device_logic echo_options gcc)
set_source_files_properties(board/usb_dac_session.c PROPERTIES
    COMPILE_DEFINITIONS ECHO_VISUAL_SERVICE)
target_link_options(echo_usb_overlay PRIVATE
    -Oz -flto -flto-partition=one -fipa-pta
    -T${ECHO_USB_OVERLAY_LINKER_SCRIPT}
    -Wl,--just-symbols=$<TARGET_FILE:echo_device>
    -Wl,--allow-multiple-definition
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/echo_usb_overlay.map
)

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(ECHO_MODULE_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/overlay/screen_module.ld)
set(ECHO_MODULE_IMPORTS ${CMAKE_CURRENT_BINARY_DIR}/module_imports.rsp)
set(ECHO_MODULE_TARGETS "")
set(ECHO_MODULE_OBJECT_TARGETS "")
set(ECHO_MODULE_IMPORT_ARGUMENTS "")
set(ECHO_MODULE_IMAGE_ARGUMENTS "")
set(ECHO_MODULE_MAP_ARGUMENTS "")
set(ECHO_SCREEN_MODULE_FAST_OPTIONS
    -O2
    -fmove-loop-invariants
    -fschedule-insns2
    -fcaller-saves
    -ftree-dominator-opts
    -freorder-blocks
)
if(CMAKE_CROSSCOMPILING)
    set_property(SOURCE ${PROJECT_SOURCE_DIR}/src/gfx/frame_diff.c
        TARGET_DIRECTORY echo_gfx APPEND PROPERTY COMPILE_OPTIONS
        ${ECHO_SCREEN_MODULE_FAST_OPTIONS})
endif()
set_source_files_properties(${PROJECT_SOURCE_DIR}/platform/device/logic/equalizer.c
    PROPERTIES COMPILE_OPTIONS -O2)
foreach(source IN LISTS ECHO_SCREEN_MODULE_FAST_SOURCES)
    set_source_files_properties(${PROJECT_SOURCE_DIR}/${source}
        PROPERTIES COMPILE_OPTIONS "${ECHO_SCREEN_MODULE_FAST_OPTIONS}")
endforeach()
foreach(source IN LISTS ECHO_SCREEN_MODULE_FAST_STAGE_SOURCES)
    foreach(option IN LISTS ECHO_SCREEN_MODULE_FAST_OPTIONS)
        set_property(SOURCE ${PROJECT_SOURCE_DIR}/${source} APPEND PROPERTY COMPILE_OPTIONS
            "$<$<STREQUAL:$<TARGET_PROPERTY:NAME>,echo_module_stage_objects>:${option}>")
    endforeach()
endforeach()
set_property(SOURCE ${PROJECT_SOURCE_DIR}/src/library/sort_key.c APPEND PROPERTY COMPILE_OPTIONS
    "$<$<STREQUAL:$<TARGET_PROPERTY:NAME>,echo_module_extension2_objects>:-Os>")
set_source_files_properties(
    ${PROJECT_SOURCE_DIR}/src/core/parametric.c
    ${PROJECT_SOURCE_DIR}/src/core/parametric_curve.c
    ${PROJECT_SOURCE_DIR}/src/core/parametric_bound.c
    ${CMAKE_CURRENT_SOURCE_DIR}/logic/audio_engine_stage.c
    ${CMAKE_CURRENT_SOURCE_DIR}/logic/audio_shape.c
    ${CMAKE_CURRENT_SOURCE_DIR}/logic/equalizer_design.c
    ${PROJECT_SOURCE_DIR}/src/app/debug_requests.c
    ${PROJECT_SOURCE_DIR}/src/app/debug_steps.c
    ${PROJECT_SOURCE_DIR}/src/app/debug_screenshot.c
    PROPERTIES COMPILE_OPTIONS -Os
)
set_source_files_properties(
    ${PROJECT_SOURCE_DIR}/src/app/battery_follow.c
    ${PROJECT_SOURCE_DIR}/src/app/menu_hold.c
    ${PROJECT_SOURCE_DIR}/src/app/standby.c
    ${PROJECT_SOURCE_DIR}/src/core/battery_estimate.c
    board/debug_rtc.c
    board/file_remove.c
    logic/rtc_registers.c
    logic/rtc_time.c
    PROPERTIES COMPILE_OPTIONS -fno-tree-forwprop
)
foreach(module IN LISTS ECHO_SCREEN_MODULES)
    if(module STREQUAL "process")
        set(ECHO_MODULE_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/overlay/audio_process.ld)
    elseif(module STREQUAL "effects")
        set(ECHO_MODULE_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/overlay/audio_effects.ld)
    elseif(module STREQUAL "dsp" OR module STREQUAL "ogg" OR module STREQUAL "source" OR module STREQUAL "dsd" OR module STREQUAL "ape_wma" OR module STREQUAL "reserve" OR module STREQUAL "reserve_exfat" OR module STREQUAL "m4a_fragment" OR module STREQUAL "persist" OR module STREQUAL "ledger" OR module MATCHES "^debug_re(port|cords)$")
        set(ECHO_MODULE_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/overlay/audio_dsp.ld)
    elseif(module STREQUAL "extension")
        set(ECHO_MODULE_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/overlay/extension_module.ld)
    elseif(module STREQUAL "extension2")
        set(ECHO_MODULE_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/overlay/extension2_module.ld)
    else()
        set(ECHO_MODULE_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/overlay/screen_module.ld)
    endif()
    set(module_target echo_module_${module})
    set(module_sources "")
    set(module_includes "")
    foreach(source IN LISTS ECHO_SCREEN_MODULE_SOURCES_${module})
        echo_screen_module_owner(${source} owner name)
        get_target_property(owner_directory ${owner} SOURCE_DIR)
        list(APPEND module_sources ${PROJECT_SOURCE_DIR}/${source})
        list(APPEND module_includes ${owner_directory} ${owner_directory}/include)
    endforeach()
    if(ECHO_MODULE_LINKER_SCRIPT STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/overlay/screen_module.ld"
       AND NOT module STREQUAL "bluetooth"
       AND NOT module STREQUAL "trial")
        foreach(source IN LISTS ECHO_SCREEN_MODULE_UI_SOURCES)
            list(APPEND module_sources ${PROJECT_SOURCE_DIR}/${source})
        endforeach()
        list(REMOVE_DUPLICATES module_sources)
    endif()
    list(REMOVE_DUPLICATES module_includes)
    foreach(crypto_source theme_crypto_curve.c theme_crypto_sha512.c)
        set_source_files_properties(${PROJECT_SOURCE_DIR}/src/app/${crypto_source} PROPERTIES COMPILE_OPTIONS -w)
    endforeach()
    add_library(${module_target}_objects OBJECT ${module_sources})
    target_compile_definitions(${module_target}_objects PRIVATE ECHO_DEVICE_MODULE)
    if(module STREQUAL "bluetooth")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic)
        target_include_directories(${module_target}_objects PRIVATE board)
        foreach(symbol board_bluetooth_routed board_bluetooth_settling board_bluetooth_powered
                board_bluetooth_drain hal_bluetooth_set_power hal_bluetooth_scan hal_bluetooth_stop_scan
                hal_bluetooth_connect hal_bluetooth_disconnect hal_bluetooth_service
                hal_bluetooth_forget_found hal_bluetooth_set_stream hal_bluetooth_status)
            target_compile_definitions(${module_target}_objects PRIVATE ${symbol}=radio_${symbol})
        endforeach()
    endif()
    if(module STREQUAL "stage")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic)
        target_compile_definitions(${module_target}_objects PRIVATE ECHO_STAGE_MODULE)
    endif()
    if(module STREQUAL "tape")
        target_compile_definitions(${module_target}_objects PRIVATE ECHO_STAGE_MODULE ECHO_TAPE_MODULE)
    endif()
    if(module STREQUAL "format")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic echo_codec)
    endif()
    if(module STREQUAL "dsp")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic echo_codec)
        target_compile_definitions(${module_target}_objects PRIVATE
            core1_open_m4a=audio_dsp_open_m4a
            m4a_stream_read=audio_dsp_read_m4a
            ECHO_MP4_FLAT_ONLY
        )
    endif()
    if(module STREQUAL "m4a_fragment")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic echo_codec)
        target_compile_definitions(${module_target}_objects PRIVATE
            ECHO_MP4_FRAGMENT_ONLY
            core1_open_m4a=audio_fragment_open_m4a
            m4a_stream_read=audio_fragment_read_m4a
        )
    endif()
    if(module STREQUAL "process")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic)
        target_include_directories(${module_target}_objects PRIVATE board)
        target_compile_definitions(${module_target}_objects PRIVATE
            equalizer_design=audio_process_equalizer_design
            equalizer_retune=audio_process_equalizer_retune
            equalizer_run=audio_process_equalizer_run
            audio_engine_stage_shape=audio_process_shape
            audio_engine_stage_stretch=audio_process_stretch
            audio_tempo_stage_start=audio_process_tempo_start
            audio_tempo_stage_push=audio_process_tempo_push
            audio_tempo_stage_pull=audio_process_tempo_pull
            audio_tempo_stage_finish=audio_process_tempo_finish
            audio_tempo_stage_pending=audio_process_tempo_pending
            audio_engine_set_sleep_remaining=audio_process_set_sleep_remaining
            audio_engine_repeat_mark=audio_process_repeat_mark
        )
    endif()
    if(module STREQUAL "settings")
        target_compile_definitions(${module_target}_objects PRIVATE
            language_attach=settings_language_attach)
    endif()
    if(module STREQUAL "trial")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic)
        target_include_directories(${module_target}_objects PRIVATE board
            ${PROJECT_SOURCE_DIR}/src/app)
        target_compile_definitions(${module_target}_objects PRIVATE
            headphone_store_load=trial_headphone_store_load
            settings_store_read=trial_settings_store_read
            settings_store_restore_playback=trial_settings_store_restore_playback
            player_restore=trial_player_restore
            favorites_store_read=trial_favorites_store_read
            favorite_playlist_read=trial_favorite_playlist_read
            spoken_store_read=trial_spoken_store_read
            listening_log_open=trial_listening_log_open
            library_store_open=trial_library_store_open
            bluetooth_store_load=trial_bluetooth_store_load
            card_files_prepare_step=trial_card_files_prepare_step
            card_files_report=trial_card_files_report
            language_attach=trial_language_attach
            library_rescan_prepare=trial_library_rescan_prepare
            library_rescan_format=trial_library_rescan_format
            font_pack_decode_extra=trial_font_pack_decode_extra
            music_walk_start=trial_music_walk_start)
    endif()
    if(BOARD_SHARED_CLOCK)
        if(module STREQUAL "ledger")
            target_compile_definitions(${module_target}_objects PRIVATE RTC_DAC_BUS=1)
        elseif(module STREQUAL "extension")
            target_compile_definitions(${module_target}_objects PRIVATE RTC_SHARED_CLIENT=1)
        endif()
    endif()
    if(module STREQUAL "extension")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic)
        target_compile_options(${module_target}_objects PRIVATE -Oz -flto -ffat-lto-objects)
        target_include_directories(${module_target}_objects PRIVATE board)
        target_compile_definitions(${module_target}_objects PRIVATE
            hal_clock_set_wall=extension_hal_clock_set_wall
            hal_clock_restore_wall=extension_hal_clock_restore_wall
            hal_file_remove=extension_hal_file_remove
            library_names_translate=extension_library_names_translate
            message_draw_panel=extension_message_draw_panel
            battery_follow=extension_battery_follow
            theme_art_module_draw=extension_theme_art_module_draw
            standby_follow=extension_standby_follow
            standby_frame=extension_standby_frame
            wheel_control_after=extension_wheel_control_after
            wheel_control_before=extension_wheel_control_before
            wheel_control_event=extension_wheel_control_event
            wheel_control_header=extension_wheel_control_header
            wheel_header_draw=extension_wheel_header_draw
            wire_motion_draw=extension_wire_motion_draw
            wire_motion_due=extension_wire_motion_due
            wire_motion_end=extension_wire_motion_end
            wire_motion_fit=extension_wire_motion_fit
            wire_motion_progress=extension_wire_motion_progress
            wire_motion_run=extension_wire_motion_run
            wire_motion_shown=extension_wire_motion_shown
            wire_motion_tick=extension_wire_motion_tick
        )
    endif()
    if(module STREQUAL "ape_wma")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic echo_codec)
        target_compile_definitions(${module_target}_objects PRIVATE
            core1_open_ape=audio_files_open_ape
            core1_open_wma=audio_files_open_wma
            ape_stream_read=audio_files_read_ape
            asf_stream_read=audio_files_read_wma
        )
    endif()
    if(module STREQUAL "effects")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic)
        target_compile_options(${module_target}_objects PRIVATE -flto -ffat-lto-objects)
        target_include_directories(${module_target}_objects PRIVATE board)
        target_compile_definitions(${module_target}_objects PRIVATE
            audio_fade_in=audio_effects_fade_in
            audio_fade_out=audio_effects_fade_out
            audio_engine_begin_effects=audio_effects_module_begin
            audio_effects_run=audio_effects_module_run
            audio_engine_settle=audio_effects_module_settle
            audio_engine_keep_repeat=audio_effects_module_keep_repeat
            audio_engine_rebase_ring=audio_effects_module_rebase_ring
            equalizer_retune=audio_effects_equalizer_retune
            hal_system_rtc_read=audio_effects_rtc_read
            hal_system_rtc_set=audio_effects_rtc_set
        )
    endif()
    if(module STREQUAL "source")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic echo_codec)
        target_compile_definitions(${module_target}_objects PRIVATE
            core1_open_flac=audio_source_open_flac
            core1_open_mp3=audio_source_open_mp3
            wav_open=audio_source_open_wav
            audio_sniff=audio_source_sniff
        )
    endif()
    if(module STREQUAL "ogg")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic echo_codec)
        target_compile_definitions(${module_target}_objects PRIVATE
            core1_open_ogg=audio_ogg_open
            ogg_stream_read=audio_ogg_read
        )
    endif()
    if(module STREQUAL "dsd")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic echo_codec)
        target_compile_definitions(${module_target}_objects PRIVATE
            core1_open_dsd=audio_dsd_open
            core1_open_wavpack=audio_dsd_open_wavpack
            dsd_stream_read=audio_dsd_read
        )
    endif()
    if(module STREQUAL "reserve" OR module STREQUAL "reserve_exfat")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic)
        target_compile_options(${module_target}_objects PRIVATE -Oz -flto -ffat-lto-objects)
        if(module STREQUAL "reserve")
            target_compile_definitions(${module_target}_objects PRIVATE
                FAT_RESERVE_FAT_ONLY=1
                fat_reserve=storage_reserve_empty_run
                fat_reserve_request=storage_reserve_run
                fat_delete=storage_delete_run
            )
        else()
            target_compile_definitions(${module_target}_objects PRIVATE
                FAT_RESERVE_EXFAT_ONLY=1
                fat_reserve=storage_reserve_exfat_empty_run
                fat_reserve_request=storage_reserve_exfat_run
                fat_delete=storage_delete_exfat_run
            )
        endif()
    endif()
    if(module MATCHES "^debug_re(port|cords)$")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic)
        target_include_directories(${module_target}_objects PRIVATE board ${PROJECT_SOURCE_DIR}/src/app)
        target_compile_options(${module_target}_objects PRIVATE
            -Os -fno-reorder-blocks -flto -ffat-lto-objects)
        target_compile_definitions(${module_target}_objects PRIVATE
            battery_percent_for=report_percent_for)
    endif()
    if(module STREQUAL "extension2")
        target_link_libraries(${module_target}_objects PRIVATE echo_device_logic)
        target_include_directories(${module_target}_objects PRIVATE board ${PROJECT_SOURCE_DIR}/src/app)
        target_compile_options(${module_target}_objects PRIVATE -Oz -flto -ffat-lto-objects)
        target_compile_definitions(${module_target}_objects PRIVATE
            listening_log_open=extension2_listening_log_open
            listening_log_publish=extension2_listening_log_publish
            listening_log_reload=extension2_listening_log_reload
            listening_store_note_boot=extension2_listening_store_note_boot
            listening_store_save=extension2_listening_store_save
            spoken_store_begin=extension2_spoken_store_begin
            volume_space_free_sectors=extension2_volume_space_free_sectors
            sort_key_make=extension2_sort_key_make
            sort_key_initial=extension2_sort_key_initial
            sort_key_compare=extension2_sort_key_compare
            sort_path_key_compare=extension2_sort_path_key_compare
            case_fold_make=extension2_case_fold_make
            bluetooth_link_same_address=extension2_bluetooth_link_same_address
            bluetooth_link_find_known=extension2_bluetooth_link_find_known
            bluetooth_link_reset_session=extension2_bluetooth_link_reset_session
            bluetooth_link_wake=extension2_bluetooth_link_wake
            bluetooth_link_start=extension2_bluetooth_link_start
            bluetooth_link_resume=extension2_bluetooth_link_resume
            bluetooth_link_sleep=extension2_bluetooth_link_sleep
            bluetooth_link_power_off=extension2_bluetooth_link_power_off
            bluetooth_link_save=extension2_bluetooth_link_save
            bluetooth_link_step=extension2_bluetooth_link_step
            hal_system_high_ram_test=extension2_hal_system_high_ram_test
        )
        if(NOT ECHO_RELEASE)
            target_compile_definitions(${module_target}_objects PRIVATE
                hal_system_power_levels=extension2_hal_system_power_levels
                hal_system_probe=extension2_hal_system_probe
                frame_overlay_draw=extension2_frame_overlay_draw
            )
        endif()
    endif()
    if(module STREQUAL "persist")
        target_include_directories(${module_target}_objects PRIVATE board ${PROJECT_SOURCE_DIR}/src/library)
        target_compile_options(${module_target}_objects PRIVATE -flto -ffat-lto-objects)
        target_compile_definitions(${module_target}_objects PRIVATE
            settings_encode_preserving=persist_settings_encode_preserving
            fat_mount=persist_fat_mount
            fat_mountable_with=persist_fat_mountable_with
            library_read_replay_gain=persist_library_read_replay_gain
            library_replay_gain_for=persist_library_replay_gain_for
            session_journal_open=persist_session_journal_open
            session_journal_previous=persist_session_journal_previous
            session_journal_save=persist_session_journal_save
            play_queue_build=persist_play_queue_build
            play_queue_use_order=persist_play_queue_use_order
            play_queue_stream_init=persist_play_queue_stream_init
            play_queue_stream_prepare=persist_play_queue_stream_prepare
            play_queue_stream_read=persist_play_queue_stream_read
            play_queue_stream_source=persist_play_queue_stream_source
            track_order_open=persist_track_order_open
            track_order_open_at=persist_track_order_open_at
            track_order_read=persist_track_order_read
            track_order_source=persist_track_order_source
            track_order_job_begin=persist_track_order_job_begin
            track_order_job_step=persist_track_order_job_step
            track_order_job_abort=persist_track_order_job_abort
        )
    endif()
    target_include_directories(${module_target}_objects PRIVATE ${module_includes})
    target_link_libraries(${module_target}_objects PRIVATE echo_app echo_options)
    if(module MATCHES "^(dsp|ogg|source|dsd|ape_wma)$")
        target_compile_options(${module_target}_objects PRIVATE -Os)
    elseif(module STREQUAL "listening")
        target_compile_options(${module_target}_objects PRIVATE
            -Oz -fno-schedule-insns2 -fno-move-loop-invariants
            -fno-caller-saves -fno-tree-dominator-opts -fno-reorder-blocks)
    elseif(NOT module STREQUAL "process" AND NOT module STREQUAL "effects")
        target_link_libraries(${module_target}_objects PRIVATE echo_compact)
    endif()
    if(module STREQUAL "playing" OR module STREQUAL "stage" OR module STREQUAL "tape" OR module STREQUAL "equalizer"
       OR module STREQUAL "clock" OR module STREQUAL "listening" OR module STREQUAL "views" OR module STREQUAL "m4a_fragment"
       OR module STREQUAL "reserve" OR module STREQUAL "reserve_exfat")
        target_compile_options(${module_target}_objects PRIVATE -flto -ffat-lto-objects)
    endif()
    add_executable(${module_target} $<TARGET_OBJECTS:${module_target}_objects>)
    set_target_properties(${module_target} PROPERTIES
        SUFFIX .elf
        LINKER_LANGUAGE C
        LINK_DEPENDS "${ECHO_MODULE_LINKER_SCRIPT};$<TARGET_FILE:echo_device>"
    )
    add_dependencies(${module_target} echo_device)
    target_link_libraries(${module_target} PRIVATE gcc)
    target_link_options(${module_target} PRIVATE
        -fno-lto
        $<$<STREQUAL:${module},bluetooth>:-Wl,--defsym=radio_bytes=${BOARD_BLUETOOTH_MODULE_BYTES}>
        -T${ECHO_MODULE_LINKER_SCRIPT}
        -Wl,--just-symbols=$<TARGET_FILE:echo_device>
        -Wl,--allow-multiple-definition
        -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${module_target}.map
    )
    if(module STREQUAL "reserve")
        target_link_options(${module_target} PRIVATE
            -Oz -flto -flto-partition=one -fipa-pta -Wl,--require-defined=RESERVE_MODULE_ENTRY)
    elseif(module STREQUAL "reserve_exfat")
        target_link_options(${module_target} PRIVATE
            -Oz -flto -flto-partition=one -fipa-pta
            -Wl,--require-defined=RESERVE_EXFAT_MODULE_ENTRY)
    elseif(module STREQUAL "persist")
        target_link_options(${module_target} PRIVATE
            -Oz -flto -flto-partition=one -fipa-pta -Wl,--require-defined=PERSIST_MODULE_ENTRY)
    elseif(module STREQUAL "extension2")
        target_link_options(${module_target} PRIVATE
            -Oz -flto -flto-partition=one -fipa-pta
            -Wl,--require-defined=EXTENSION2_MODULE_ENTRY)
    elseif(module MATCHES "^debug_re(port|cords)$")
        string(TOUPPER ${module} module_name)
        target_link_options(${module_target} PRIVATE
            -Oz -flto -flto-partition=one -Wl,--require-defined=${module_name}_MODULE_ENTRY)
    elseif(module STREQUAL "playing")
        target_link_options(${module_target} PRIVATE
            -Oz -flto -flto-partition=one -fipa-pta -Wl,--require-defined=PLAYING_MODULE_ENTRY)
    elseif(module STREQUAL "equalizer")
        target_link_options(${module_target} PRIVATE
            -Os -flto -flto-partition=one -Wl,--require-defined=EQUALIZER_MODULE_ENTRY)
    elseif(module STREQUAL "m4a_fragment")
        target_link_options(${module_target} PRIVATE
            -Oz -flto -flto-partition=one -Wl,--require-defined=M4A_FRAGMENT_MODULE_ENTRY)
    elseif(module STREQUAL "listening")
        target_link_options(${module_target} PRIVATE
            -Oz -flto -flto-partition=one -fipa-pta
            -Wl,--require-defined=LISTENING_MODULE_ENTRY)
    elseif(module MATCHES "^(views|stage|tape|clock)$")
        string(TOUPPER ${module} module_name)
        target_link_options(${module_target} PRIVATE
            -Os -flto -flto-partition=one -Wl,--require-defined=${module_name}_MODULE_ENTRY)
    elseif(module STREQUAL "extension")
        target_link_options(${module_target} PRIVATE
            -Oz -flto -flto-partition=one -fipa-pta
            -Wl,--require-defined=EXTENSION_MODULE_ENTRY)
    elseif(module STREQUAL "effects")
        target_link_options(${module_target} PRIVATE
            -Os -flto -flto-partition=one -Wl,--require-defined=AUDIO_EFFECTS_MODULE_ENTRY)
    endif()
    list(APPEND ECHO_MODULE_TARGETS ${module_target})
    list(APPEND ECHO_MODULE_OBJECT_TARGETS ${module_target}_objects)
    list(APPEND ECHO_MODULE_IMPORT_ARGUMENTS
        --module ${module} $<TARGET_OBJECTS:${module_target}_objects>)
    list(APPEND ECHO_MODULE_IMAGE_ARGUMENTS --module $<TARGET_FILE:${module_target}>)
    list(APPEND ECHO_MODULE_MAP_ARGUMENTS
        --module-map ${module}=${CMAKE_CURRENT_BINARY_DIR}/${module_target}.map)
endforeach()
add_custom_target(echo_module_imports
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/module_imports.py
        --nm ${CMAKE_NM}
        --output ${ECHO_MODULE_IMPORTS}
        ${ECHO_MODULE_IMPORT_ARGUMENTS}
    BYPRODUCTS ${ECHO_MODULE_IMPORTS}
    COMMAND_EXPAND_LISTS
    VERBATIM
)
add_dependencies(echo_module_imports ${ECHO_MODULE_OBJECT_TARGETS})
add_dependencies(echo_device echo_module_imports)
target_link_options(echo_device PRIVATE -Wl,@${ECHO_MODULE_IMPORTS})
set_property(TARGET echo_device APPEND PROPERTY LINK_DEPENDS ${ECHO_MODULE_IMPORTS})

set(ECHO_DEVICE_IMAGE ${CMAKE_BINARY_DIR}/${FIRMWARE_UPDATE_FILE})
set(ECHO_GLYPH_FACE_ARGUMENTS "")
foreach(face_file ${ECHO_GLYPH_FACE_FILES})
    list(APPEND ECHO_GLYPH_FACE_ARGUMENTS --glyph-face ${face_file})
endforeach()
set(ECHO_LANGUAGE_PACK_ARGUMENTS "")
foreach(pack_file ${ECHO_LANGUAGE_PACK_FILES})
    list(APPEND ECHO_LANGUAGE_PACK_ARGUMENTS --language-pack ${pack_file})
endforeach()

set(ECHO_DEVICE_LOGIC_OBJECTS ${CMAKE_CURRENT_BINARY_DIR}/device_logic_objects.txt)
file(GENERATE OUTPUT ${ECHO_DEVICE_LOGIC_OBJECTS}
    CONTENT "$<JOIN:$<TARGET_OBJECTS:echo_device_logic>,\n>\n")
set(ECHO_OVERLAY_IMPORT_LIST ${CMAKE_CURRENT_BINARY_DIR}/overlay_imports.txt)
list(JOIN ECHO_OVERLAY_IMPORTS "\n" ECHO_OVERLAY_IMPORT_TEXT)
file(GENERATE OUTPUT ${ECHO_OVERLAY_IMPORT_LIST} CONTENT "${ECHO_OVERLAY_IMPORT_TEXT}\n")
set(ECHO_LTO_LOGIC_ARGUMENTS --imports ${ECHO_OVERLAY_IMPORT_LIST} --imports ${ECHO_MODULE_IMPORTS})
foreach(source IN LISTS ECHO_DEVICE_LOGIC_LTO_SOURCES)
    list(APPEND ECHO_LTO_LOGIC_ARGUMENTS --lto-source ${source})
endforeach()
foreach(program core1 core1_mp3 core1_m4a core1_vorbis core1_opus core1_dsd core1_ape core1_wma)
    list(APPEND ECHO_LTO_LOGIC_ARGUMENTS --core1-map ${CMAKE_CURRENT_BINARY_DIR}/echo_${program}.map)
endforeach()

add_custom_target(echo_device_image ALL
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/check_lto_logic.py
        --main $<TARGET_FILE:echo_device>
        --objects ${ECHO_DEVICE_LOGIC_OBJECTS}
        --overlay $<TARGET_FILE:echo_rescan_overlay>
        --overlay $<TARGET_FILE:echo_usb_overlay>
        ${ECHO_LTO_LOGIC_ARGUMENTS}
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/image_artifacts.py
        --build ${CMAKE_BINARY_DIR}
        --elf $<TARGET_FILE:echo_device>
        --elf $<TARGET_FILE:echo_rescan_overlay>
        --elf $<TARGET_FILE:echo_usb_overlay>
        --elf $<TARGET_FILE:echo_core1>
        --elf $<TARGET_FILE:echo_core1_mp3>
        --elf $<TARGET_FILE:echo_core1_m4a>
        --elf $<TARGET_FILE:echo_core1_vorbis>
        --elf $<TARGET_FILE:echo_core1_opus>
        --elf $<TARGET_FILE:echo_core1_dsd>
        --elf $<TARGET_FILE:echo_core1_ape>
        --elf $<TARGET_FILE:echo_core1_wma>
        ${ECHO_MODULE_IMAGE_ARGUMENTS}
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/make_image.py
        --image-id ${FIRMWARE_IMAGE_ID}
        --elf $<TARGET_FILE:echo_device>
        --overlay $<TARGET_FILE:echo_rescan_overlay>
        --usb-overlay $<TARGET_FILE:echo_usb_overlay>
        --core1-mp3 ${ECHO_CORE1_MP3_BINARY}
        --core1-flac ${ECHO_CORE1_BINARY}
        --core1-m4a ${ECHO_CORE1_M4A_BINARY}
        --core1-vorbis ${ECHO_CORE1_VORBIS_BINARY}
        --core1-opus ${ECHO_CORE1_OPUS_BINARY}
        --core1-dsd ${ECHO_CORE1_DSD_BINARY}
        --core1-ape ${ECHO_CORE1_APE_BINARY}
        --core1-wma ${ECHO_CORE1_WMA_BINARY}
        ${ECHO_GLYPH_FACE_ARGUMENTS}
        ${ECHO_LANGUAGE_PACK_ARGUMENTS}
        ${ECHO_MODULE_IMAGE_ARGUMENTS}
        --output ${ECHO_DEVICE_IMAGE}
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/size_report.py
        --build ${CMAKE_BINARY_DIR} --summary --preset $<IF:$<BOOL:${ECHO_RELEASE}>,release,device>
        --output ${CMAKE_BINARY_DIR}/size-summary.txt
        ${ECHO_LANGUAGE_PACK_ARGUMENTS}
        ${ECHO_MODULE_MAP_ARGUMENTS}
    BYPRODUCTS ${ECHO_DEVICE_IMAGE} ${CMAKE_BINARY_DIR}/size-summary.txt
        ${CMAKE_BINARY_DIR}/image-artifacts.json
    DEPENDS echo_device echo_rescan_overlay echo_usb_overlay ${ECHO_MODULE_TARGETS}
        ${ECHO_CORE1_MP3_BINARY}
        ${ECHO_CORE1_BINARY}
        ${ECHO_CORE1_M4A_BINARY}
        ${ECHO_CORE1_VORBIS_BINARY}
        ${ECHO_CORE1_OPUS_BINARY}
        ${ECHO_CORE1_DSD_BINARY}
        ${ECHO_CORE1_APE_BINARY}
        ${ECHO_CORE1_WMA_BINARY}
        ${ECHO_LANGUAGE_PACK_FILES}
        ${PROJECT_SOURCE_DIR}/tools/make_image.py
        ${PROJECT_SOURCE_DIR}/tools/image_artifacts.py
        ${PROJECT_SOURCE_DIR}/tools/check_lto_logic.py
        ${ECHO_DEVICE_LOGIC_OBJECTS}
        ${ECHO_OVERLAY_IMPORT_LIST}
        ${ECHO_MODULE_IMPORTS}
        ${PROJECT_SOURCE_DIR}/tools/identity.py
        ${FIRMWARE_IDENTITY_FILE}
    VERBATIM
)

add_dependencies(echo_device_image echo_language_packs)
if(ECHO_BOARD STREQUAL "mini-512")
    add_custom_target(echo_mini_stock_image
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ECHO_DEVICE_IMAGE}
            ${CMAKE_BINARY_DIR}/${FIRMWARE_STOCK_INSTALL_FILE}
        DEPENDS echo_device_image
        BYPRODUCTS ${CMAKE_BINARY_DIR}/${FIRMWARE_STOCK_INSTALL_FILE}
        VERBATIM
    )
endif()

add_custom_target(echo_size_report
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/size_report.py
        --build ${CMAKE_BINARY_DIR} ${ECHO_LANGUAGE_PACK_ARGUMENTS} ${ECHO_MODULE_MAP_ARGUMENTS}
    DEPENDS echo_device echo_rescan_overlay echo_usb_overlay ${ECHO_MODULE_TARGETS}
        echo_language_packs
    VERBATIM
    USES_TERMINAL
)
