include(${PROJECT_SOURCE_DIR}/cmake/emulator_timeout.cmake)

set(recorded_times_file ${PROJECT_SOURCE_DIR}/../tools/ci_test_seconds.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${recorded_times_file})
file(READ ${recorded_times_file} recorded_times)
if(ECHO_BOARD STREQUAL "echo")
    string(JSON recorded_seconds GET "${recorded_times}" dev)
else()
    string(JSON recorded_seconds GET "${recorded_times}" ${ECHO_BOARD}-dev)
endif()

# CTest starts the costliest tests first, so the longest one is never left to run alone at the end.
function(player_test_cost output name untimed)
    string(JSON seconds ERROR_VARIABLE unknown GET "${recorded_seconds}" ${name})
    if(unknown)
        set(seconds ${untimed})
    endif()
    set(${output} ${seconds} PARENT_SCOPE)
endfunction()

function(player_add_image_test scenario name untimed_cost base_timeout)
    set(scenario_args)
    set(selectors)
    foreach(case_name IN LISTS ARGN)
        list(APPEND selectors PlayerImageTest.${case_name})
        if(case_name STREQUAL "test_integer_tempo_matches_native_pcm_in_the_processing_slot")
            list(APPEND scenario_args --tempo-tool $<TARGET_FILE:audio_tempo_tool>)
        endif()
    endforeach()
    list(LENGTH selectors count)
    if(count GREATER 1)
        list(APPEND scenario_args --reuse-boots)
    endif()
    player_emulator_timeout(timeout ${base_timeout})
    player_test_cost(cost ${name} ${untimed_cost})
    add_test(NAME ${name}
        COMMAND ${PROJECT_SOURCE_DIR}/.venv/bin/python ${scenario}
            --board ${ECHO_BOARD}
            --image ${PROJECT_SOURCE_DIR}/build/${image_preset}/${FIRMWARE_UPDATE_FILE}
            --elf ${PROJECT_SOURCE_DIR}/build/${image_preset}/platform/device/echo_device.elf
            --usb-overlay-elf
            ${PROJECT_SOURCE_DIR}/build/${image_preset}/platform/device/echo_usb_overlay.elf
            ${scenario_args} ${selectors}
    )
    set_tests_properties(${name} PROPERTIES
        FIXTURES_REQUIRED device_image
        SKIP_RETURN_CODE 77
        LABELS player_image
        PROCESSORS 1
        COST ${cost}
        TIMEOUT ${timeout}
    )
endfunction()

function(player_batch_limit output scenario_name)
    set(limit 10)
    if(scenario_name MATCHES "^test_(21_battery|21_gain_filter|36_theme_art_feed|28_usb_audio|47_dac_looks)$")
        set(limit 2)
    elseif(scenario_name MATCHES "^test_(19_core_load|21_bluetooth|22_meter_styles|34_gestures|36_stage_module|13_modules|40_motion|44_high_rate_feed|35_small_block_feed|21_charger_start|04_usb|46_audio_scope|51_books)$")
        set(limit 3)
    elseif(scenario_name MATCHES "^test_(14_usb_prompt|30_usb_throughput|neo_dac)$")
        set(limit 5)
    endif()
    set(${output} ${limit} PARENT_SCOPE)
endfunction()

function(player_add_batches output scenario name)
    get_filename_component(scenario_name "${scenario}" NAME_WE)
    player_batch_limit(limit ${scenario_name})
    list(LENGTH ARGN count)
    math(EXPR batches "(${count} + ${limit} - 1) / ${limit}")
    set(tests)
    foreach(batch RANGE 1 ${batches})
        math(EXPR offset "(${batch} - 1) * ${count} / ${batches}")
        math(EXPR length "${batch} * ${count} / ${batches} - ${offset}")
        list(SUBLIST ARGN ${offset} ${length} cases)
        math(EXPR timeout "900 * ${length}")
        math(EXPR cost "100 * ${length}")
        if(cost GREATER_EQUAL 1000)
            set(cost 900)
        endif()
        player_add_image_test("${scenario}" ${name}_batch_${batch} ${cost} ${timeout} ${cases})
        list(APPEND tests ${name}_batch_${batch})
    endforeach()
    set(${output} ${tests} PARENT_SCOPE)
endfunction()

function(player_add_image_batches scenario)
    list(LENGTH ARGN count)
    if(count EQUAL 0)
        return()
    endif()
    get_filename_component(scenario_name "${scenario}" NAME_WE)
    if(count EQUAL 1)
        set(tests device_image_boot_${ARGN})
        player_add_image_test("${scenario}" ${tests} 100 900 ${ARGN})
    else()
        player_add_batches(tests "${scenario}" device_image_boot_${scenario_name} ${ARGN})
    endif()
    if(scenario_name STREQUAL "test_23_timing_kit")
        set_property(TEST ${tests} APPEND PROPERTY LABELS benchmark)
    endif()
endfunction()

function(player_image_cases output scenario)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${scenario})
    file(STRINGS ${scenario} case_lines REGEX "^    def test_")
    list(TRANSFORM case_lines REPLACE "^    def (test_[A-Za-z0-9_]+).*" "\\1")
    set(${output} ${case_lines} PARENT_SCOPE)
endfunction()

function(player_add_boot_test board fixture script)
    string(REPLACE "-" "_" prefix "${board}")
    set(ECHO_BOARD ${board})
    set(image_preset ${board}-device)
    if(board STREQUAL "mini-8gb")
        string(JSON FIRMWARE_UPDATE_FILE GET "${FIRMWARE_IDENTITY}" mini_8gb update_file)
    endif()
    set(charger_scenario "${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_21_charger_start.py")
    player_image_cases(charger_cases ${charger_scenario})
    player_add_batches(charger_tests "${charger_scenario}" ${prefix}_charger_start ${charger_cases})
    set_tests_properties(${charger_tests} PROPERTIES FIXTURES_REQUIRED ${fixture})

    player_emulator_timeout(timeout 300)
    add_test(NAME ${prefix}_unicorn_boot
        COMMAND ${PROJECT_SOURCE_DIR}/.venv/bin/python ${CMAKE_CURRENT_SOURCE_DIR}/emulator/${script}
            ${ARGN} --build ${PROJECT_SOURCE_DIR}/build/${image_preset}
    )
    set_tests_properties(${prefix}_unicorn_boot PROPERTIES
        FIXTURES_REQUIRED ${fixture}
        LABELS player_image
        TIMEOUT ${timeout}
    )
endfunction()

function(player_add_decoder_test codec tool seconds)
    set(name core1_${codec}_decodes_in_emulator)
    player_emulator_timeout(timeout ${seconds})
    add_test(NAME ${name}
        COMMAND ${PROJECT_SOURCE_DIR}/.venv/bin/python
            ${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_core1_${codec}.py
            --program ${PROJECT_SOURCE_DIR}/build/device/platform/device/core1_${codec}.bin
            --tool $<TARGET_FILE:${tool}> ${ARGN}
    )
    set_tests_properties(${name} PROPERTIES
        FIXTURES_REQUIRED device_image
        SKIP_RETURN_CODE 77
        LABELS "player_image;core1"
        COST 300
        TIMEOUT ${timeout}
    )
endfunction()

set(settle_figure_cases
    test_saving_settings_after_an_update_keeps_its_figure_turning_until_the_backup_is_done
    test_restoring_a_backup_keeps_its_figure_turning_until_the_files_are_back
    test_the_turning_figure_adds_little_to_the_time_settings_take_to_save
)
set(settle_figure_scenario ${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_30_settings_continuity.py)
set(equalizer_editing_scenario ${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_50_equalizer_editing.py)
player_image_cases(equalizer_editing_cases ${equalizer_editing_scenario})
set(books_scenario ${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_51_books.py)
player_image_cases(books_cases ${books_scenario})

function(player_add_board_cases name file)
    set(script ${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_${file}.py)
    player_image_cases(cases ${script})
    if(file STREQUAL "39_boot_panic_usb_edge")
        list(FILTER cases INCLUDE REGEX "^test_usb_")
    elseif(file STREQUAL "46_audio_scope")
        list(FILTER cases INCLUDE REGEX "(bluetooth_headphones|usb_dac)$")
    elseif(file STREQUAL "04_usb")
        list(REMOVE_ITEM cases test_the_profiler_row_fills_a_histogram_the_host_tool_symbolises
            test_a_usb_session_starts_by_writing_a_debug_report)
    endif()
    if(ECHO_BOARD MATCHES "^mini-")
        list(FILTER cases EXCLUDE REGEX "^test_(dop_|dac_charging_|usb_audio_switches_both_dacs_|usb_audio_samples_charging_|usb_storage_samples_charging_)")
    else()
        list(REMOVE_ITEM cases
            test_holding_back_in_dac_mode_still_returns_to_the_mode_selector
            test_usb_audio_gain_change_redraws_the_menu_volume_row_while_streaming
            test_usb_audio_menu_detail_column_holds_every_volume_figure_while_streaming
            test_usb_audio_power_blanks_and_restores_the_dac_menu_during_playback
            test_usb_audio_brightness_previews_keeps_and_restores_while_streaming
            test_usb_audio_real_cs43198_i2c_gain_output_volume_and_rate_switch_while_streaming
            test_dac_charging_choices_drive_the_supply_and_survive_leaving)
    endif()
    player_add_batches(tests "${script}" ${prefix}_${name} ${cases})
    set_tests_properties(${tests} PROPERTIES FIXTURES_REQUIRED ${fixture})
endfunction()

function(player_add_board_audio board fixture)
    string(REPLACE "-" "_" prefix "${board}")
    set(ECHO_BOARD ${board})
    set(image_preset ${board}-device)
    if(board STREQUAL "mini-8gb")
        string(JSON FIRMWARE_UPDATE_FILE GET "${FIRMWARE_IDENTITY}" mini_8gb update_file)
    endif()
    player_add_board_cases(usb 04_usb)
    player_add_board_cases(usb_overlay 07_usb_overlay)
    player_add_board_cases(usb_prompt 14_usb_prompt)
    player_add_board_cases(usb_audio 28_usb_audio)
    player_add_board_cases(usb_storage 30_usb_throughput)
    player_add_board_cases(usb_storage_space 30_usb_space)
    player_add_board_cases(usb_fallback 31_usb_fallback)
    player_add_board_cases(usb_edge 39_boot_panic_usb_edge)
    player_add_board_cases(high_rate_feed 44_high_rate_feed)
    player_add_board_cases(audio_scope 46_audio_scope)
    player_add_board_cases(dac_looks 47_dac_looks)
    player_add_board_cases(usb_equalizer 48_usb_equalizer)
    player_add_board_cases(usb_live_equalizer 50_usb_live_eq)
endfunction()

# The 8 GB MINI has no host preset of its own, so build a checker with its updater settings here.
function(player_add_mini_8gb_updater_check)
    include(${PROJECT_SOURCE_DIR}/boards/mini-8gb/board.cmake)
    string(JSON image_id GET "${FIRMWARE_IDENTITY}" ${BOARD_IDENTITY_KEY} id)
    string(JSON image_file GET "${FIRMWARE_IDENTITY}" ${BOARD_IDENTITY_KEY} update_file)
    set(logic ${PROJECT_SOURCE_DIR}/platform/device/logic)
    add_executable(check_mini_8gb_image device/check_device_image.c ${logic}/updater.c ${logic}/image_crc.c)
    target_include_directories(check_mini_8gb_image PRIVATE
        $<TARGET_PROPERTY:echo_device_logic,INTERFACE_INCLUDE_DIRECTORIES>)
    target_compile_options(check_mini_8gb_image PRIVATE
        -UBOARD_UPDATER_PROFILE -DBOARD_UPDATER_PROFILE=${BOARD_UPDATER_PROFILE}
        -UFIRMWARE_IMAGE_ID "-DFIRMWARE_IMAGE_ID=\"${image_id}\"")
    target_link_libraries(check_mini_8gb_image PRIVATE echo_options)
    add_test(NAME mini_8gb_image_passes_the_updater_check
        COMMAND check_mini_8gb_image ${PROJECT_SOURCE_DIR}/build/mini-8gb-device/${image_file})
    set_tests_properties(mini_8gb_image_passes_the_updater_check PROPERTIES
        FIXTURES_REQUIRED mini_8gb_image
        SKIP_RETURN_CODE 77
        LABELS device_image
    )
endfunction()

if(ECHO_BOARD STREQUAL "mini-512")
    add_test(NAME mini_8gb_emulator_build
        COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DPRESET=mini-8gb-device
            -DLAUNCHER=${CMAKE_C_COMPILER_LAUNCHER} -P ${PROJECT_SOURCE_DIR}/cmake/check_device_build.cmake
    )
    set_tests_properties(mini_8gb_emulator_build PROPERTIES
        FIXTURES_SETUP mini_8gb_image
        RESOURCE_LOCK firmware_images
        LABELS device_image
    )
    player_add_mini_8gb_updater_check()
    player_add_boot_test(mini-512 device_image test_mini_boot.py --board mini-512)
    player_add_boot_test(mini-8gb mini_8gb_image test_mini_boot.py --board mini-8gb)
    player_add_board_audio(mini-512 device_image)
    player_add_board_audio(mini-8gb mini_8gb_image)
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_01_boot.py"
        mini_512_flipped_landscape 20 900
        test_a_saved_flipped_landscape_turns_before_anything_is_lit
    )
    player_add_image_test("${settle_figure_scenario}" mini_512_settings_figure 300 900
        ${settle_figure_cases})
    player_add_image_test("${equalizer_editing_scenario}" mini_512_equalizer_editing 160 900
        ${equalizer_editing_cases})
    player_add_batches(books_tests "${books_scenario}" mini_512_books ${books_cases})
elseif(ECHO_BOARD STREQUAL "fosi-neo")
    player_add_boot_test(fosi-neo device_image test_neo_boot.py)
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_01_boot.py"
        fosi_neo_flipped_landscape 20 900
        test_a_saved_flipped_landscape_turns_before_anything_is_lit
    )
    player_add_board_audio(fosi-neo device_image)
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_neo_bluetooth.py"
        fosi_neo_bluetooth 160 900
        test_failed_pairing_retries_and_reconnects_after_reboot
        test_streaming_routes_track_pause_link_loss_and_reconnect
        test_quick_settings_reconnects_after_a_pause_from_the_earbuds
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_neo_panel.py"
        fosi_neo_panel 240 900
        test_the_meter_and_motion_scripts_restore_normal_refresh
    )
    player_add_image_test("${settle_figure_scenario}" fosi_neo_settings_figure 300 900
        ${settle_figure_cases})
    player_add_image_test("${equalizer_editing_scenario}" fosi_neo_equalizer_editing 160 900
        ${equalizer_editing_cases})
    player_add_batches(books_tests "${books_scenario}" fosi_neo_books ${books_cases})
    set(neo_dac_scenario ${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_neo_dac.py)
    player_image_cases(neo_dac_cases ${neo_dac_scenario})
    player_add_batches(neo_dac_tests "${neo_dac_scenario}" fosi_neo_usb_dac ${neo_dac_cases})
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_neo_clock.py"
        fosi_neo_clock 100 900
        test_sync_stores_local_time_and_restores_utc_after_reboot
        test_corrupt_chip_readback_is_reported
        test_manual_set_clears_low_voltage_and_keeps_offset_on_reboot
        test_busy_dac_refuses_a_manual_write_without_interrupting_playback
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_neo_controls.py"
        fosi_neo_radio 80 900
        test_holding_a_radio_playlist_joins_the_current_track
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_neo_controls.py"
        fosi_neo_control_latency 80 900
        test_neo_control_to_output_latency
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_neo_controls.py"
        fosi_neo_hardware_probes 40 900
        test_clock_probe_reads_only_the_dac_bus
        test_startup_reads_local_clock_once_and_rejects_untrusted_time
        test_refresh_probe_uses_the_neo_frame_rate_register
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_neo_controls.py"
        fosi_neo_controls 100 900
        test_double_clicking_center_goes_back_one_level
        test_the_wheel_previews_seek_until_center_confirms_and_rests_while_held
        test_holding_a_side_key_skips_once_and_a_tap_does_not
        test_song_actions_skip_to_the_next_track
        test_a_button_lights_the_dark_screen_and_the_wheel_does_not
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_10_playback.py"
        fosi_neo_playback 300 900
        test_a_long_pause_rests_in_standby_and_play_resumes_at_the_same_sample_with_a_fade
        test_ape_player_runs_both_arm_cores_and_resumes_at_the_saved_sample
        test_opus_player_seeks_on_the_core1_opus_program_and_pauses_without_restarting
        test_ogg_player_switches_between_the_vorbis_and_opus_programs
        test_vorbis_player_runs_both_arm_cores_and_switches_audio_modules
        test_wma_player_runs_both_arm_cores_and_seeks_with_asf_pre_roll
        test_converted_stereo_matches_the_filter_and_leaves_core_0_mostly_idle
    )
elseif(ECHO_BOARD STREQUAL "echo")
    player_emulator_timeout(echo_scenario_timeout 900)
    file(GLOB echo_image_scenarios CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_*.py)
    list(SORT echo_image_scenarios)
    foreach(echo_image_tests IN LISTS echo_image_scenarios)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${echo_image_tests})
        file(STRINGS ${echo_image_tests} echo_image_cases REGEX "^    def test_")
        set(batch_cases)
        foreach(case_line IN LISTS echo_image_cases)
            string(REGEX REPLACE "^    def (test_[A-Za-z0-9_]+).*" "\\1" case_name "${case_line}")
            set(test_name device_image_boot_${case_name})
            if(case_name STREQUAL "test_parametric_slot_matches_graphic_core_load_and_switches_without_underruns")
                player_add_image_test("${echo_image_tests}" ${test_name} 1000 1500 ${case_name})
            elseif(case_name MATCHES "^test_(dsd128|opus_2_5ms)_resume_at_[0-9]+_ms_in_core_1s_load_window_stays_fed$"
                    OR case_name MATCHES "^test_(192|176)_khz_small_block_flac_stays_fed_at_start_phases_"
                    OR case_name STREQUAL "test_battery_playback_matrix_has_no_underruns")
                player_add_image_test("${echo_image_tests}" ${test_name} 1000 900 ${case_name})
                set_property(TEST ${test_name} APPEND PROPERTY LABELS sweep)
            elseif(case_name STREQUAL "test_playback_resumed_with_the_screen_off_after_a_pause_stays_fed"
                    OR case_name STREQUAL "test_opus_started_after_the_screen_timeout_stays_fed_after_the_screen_wakes"
                    OR case_name STREQUAL "test_usb_audio_streams_192000_asynchronous_bit_exact")
                player_add_image_test("${echo_image_tests}" ${test_name} 1000 900 ${case_name})
            elseif(case_name STREQUAL "test_the_key_wait_comparison_catches_a_wait_that_does_not_rest"
                    OR case_name STREQUAL "test_the_key_wait_comparison_catches_a_wait_that_ends_late")
                player_add_image_test("${echo_image_tests}" ${test_name} 100 900 ${case_name})
                set_property(TEST ${test_name} APPEND PROPERTY LABELS harness)
            elseif(case_name STREQUAL "test_wavpack_player_runs_both_arm_cores_and_resumes_at_the_saved_sample"
                    OR case_name STREQUAL "test_normal_boot_reaches_the_home_screen_using_only_the_user_volume"
                    OR case_name STREQUAL "test_a_damaged_module_in_slot_1_is_replaced_by_the_copy_in_slot_2")
                player_add_image_test("${echo_image_tests}" ${test_name} 100 900 ${case_name})
            else()
                list(APPEND batch_cases ${case_name})
            endif()
        endforeach()
        player_add_image_batches("${echo_image_tests}" ${batch_cases})
    endforeach()
    set(parity_script ${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_snapshot_parity.py)
    player_image_cases(parity_cases ${parity_script})
    foreach(mode IN ITEMS native python)
        if(mode STREQUAL "native")
            set(native_enabled 1)
            set(parity_labels player_image)
        else()
            set(native_enabled 0)
            set(parity_labels "player_image;harness")
        endif()
        set(parity_batch 0)
        foreach(case_name IN LISTS parity_cases)
            math(EXPR parity_batch "${parity_batch} + 1")
            set(test_name emulator_snapshot_parity_${mode}_${parity_batch})
            add_test(NAME ${test_name}
                COMMAND ${PROJECT_SOURCE_DIR}/.venv/bin/python ${parity_script}
                    --image ${PROJECT_SOURCE_DIR}/build/device/${FIRMWARE_UPDATE_FILE}
                    --elf ${PROJECT_SOURCE_DIR}/build/device/platform/device/echo_device.elf
                    --usb-overlay-elf
                    ${PROJECT_SOURCE_DIR}/build/device/platform/device/echo_usb_overlay.elf
                    PlayerImageTest.${case_name}
            )
            set_tests_properties(${test_name} PROPERTIES
                ENVIRONMENT "PLAYER_EMU_NATIVE=${native_enabled}"
                FIXTURES_REQUIRED device_image
                SKIP_RETURN_CODE 77
                LABELS "${parity_labels}"
                PROCESSORS 1
                COST 1000
                TIMEOUT ${echo_scenario_timeout}
            )
        endforeach()
    endforeach()
    player_emulator_timeout_hundredths(echo_timeout_hundredths)
    add_test(NAME emulator_timeouts_follow_the_scale
        COMMAND ${CMAKE_COMMAND} -DMODE=registered -DHUNDREDTHS=${echo_timeout_hundredths}
            -DBUILD_DIR=${CMAKE_BINARY_DIR} -DMODULE=${PROJECT_SOURCE_DIR}/cmake/emulator_timeout.cmake
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_emulator_timeouts.cmake
    )
    set_tests_properties(emulator_timeouts_follow_the_scale PROPERTIES LABELS device_image)
    player_add_decoder_test(mp3 mp3_decode_tool 180)
    player_add_decoder_test(vorbis ogg_packet_tool 180)
    player_add_decoder_test(opus ogg_packet_tool 600)
    player_add_decoder_test(dsd dsd_stream_tool 600)
    player_add_decoder_test(wma wma_decode_tool 600 --fixtures ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/wma)
    player_add_decoder_test(ape ape_stream_tool 600 --fixtures ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ape)
    player_emulator_timeout(wavpack_timeout 300)
    add_test(NAME core1_wavpack_decodes_in_emulator
        COMMAND ${PROJECT_SOURCE_DIR}/.venv/bin/python
            ${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_core1_wavpack.py
            ${PROJECT_SOURCE_DIR}/build/device/platform/device/core1_ape.bin
    )
    set_tests_properties(core1_wavpack_decodes_in_emulator PROPERTIES
        FIXTURES_REQUIRED device_image LABELS "player_image;core1" TIMEOUT ${wavpack_timeout}
    )
    player_add_decoder_test(m4a m4a_stream_tool 300)
endif()
