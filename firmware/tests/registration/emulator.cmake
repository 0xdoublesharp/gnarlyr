include(${PROJECT_SOURCE_DIR}/cmake/emulator_timeout.cmake)

function(player_add_image_test scenario name cost base_timeout)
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

function(player_add_image_batches scenario)
    list(LENGTH ARGN count)
    if(count EQUAL 0)
        return()
    endif()
    get_filename_component(scenario_name "${scenario}" NAME_WE)
    if(count EQUAL 1)
        player_add_image_test("${scenario}" device_image_boot_${ARGN} 100 900 ${ARGN})
        if(scenario_name STREQUAL "test_23_timing_kit")
            set_property(TEST device_image_boot_${ARGN} APPEND PROPERTY LABELS benchmark)
        endif()
        return()
    endif()
    set(batch_limit 10)
    if(scenario_name MATCHES "^test_(21_battery|21_gain_filter|36_theme_art_feed|28_usb_audio)$")
        set(batch_limit 2)
    elseif(scenario_name MATCHES "^test_(19_core_load|21_bluetooth|22_meter_styles|34_gestures|36_stage_module|13_modules|40_motion|44_high_rate_feed|35_small_block_feed|21_charger_start|04_usb|46_audio_scope)$")
        set(batch_limit 3)
    endif()
    math(EXPR batches "(${count} + ${batch_limit} - 1) / ${batch_limit}")
    foreach(batch RANGE 1 ${batches})
        math(EXPR offset "(${batch} - 1) * ${count} / ${batches}")
        math(EXPR length "${batch} * ${count} / ${batches} - ${offset}")
        list(SUBLIST ARGN ${offset} ${length} cases)
        math(EXPR timeout "900 * ${length}")
        math(EXPR cost "100 * ${length}")
        if(cost GREATER_EQUAL 1000)
            set(cost 900)
        endif()
        set(batch_test device_image_boot_${scenario_name}_batch_${batch})
        player_add_image_test("${scenario}" ${batch_test} ${cost} ${timeout} ${cases})
        if(scenario_name STREQUAL "test_23_timing_kit")
            set_property(TEST ${batch_test} APPEND PROPERTY LABELS benchmark)
        endif()
    endforeach()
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
    list(LENGTH charger_cases count)
    set(batches 4)
    foreach(batch RANGE 1 ${batches})
        math(EXPR offset "(${batch} - 1) * ${count} / ${batches}")
        math(EXPR length "${batch} * ${count} / ${batches} - ${offset}")
        list(SUBLIST charger_cases ${offset} ${length} cases)
        set(batch_test ${prefix}_charger_start_batch_${batch})
        player_add_image_test("${charger_scenario}" ${batch_test} 600 900 ${cases})
        set_tests_properties(${batch_test} PROPERTIES FIXTURES_REQUIRED ${fixture})
    endforeach()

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
set(usb_equalizer_scenario ${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_48_usb_equalizer.py)
player_image_cases(usb_equalizer_cases ${usb_equalizer_scenario})
set(equalizer_editing_scenario ${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_50_equalizer_editing.py)
player_image_cases(equalizer_editing_cases ${equalizer_editing_scenario})
set(live_equalizer_scenario ${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_50_usb_live_eq.py)
player_image_cases(live_equalizer_cases ${live_equalizer_scenario})

if(ECHO_BOARD STREQUAL "mini-512")
    add_test(NAME mini_8gb_emulator_build
        COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DPRESET=mini-8gb-device
            -P ${PROJECT_SOURCE_DIR}/cmake/check_device_build.cmake
    )
    set_tests_properties(mini_8gb_emulator_build PROPERTIES
        FIXTURES_SETUP mini_8gb_image
        RESOURCE_LOCK firmware_images
        LABELS device_image
    )
    player_add_boot_test(mini-512 device_image test_mini_boot.py --board mini-512)
    player_add_boot_test(mini-8gb mini_8gb_image test_mini_boot.py --board mini-8gb)
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_14_usb_prompt.py"
        mini_512_usb_prompt 200 900
        test_a_cable_plugged_in_while_the_player_runs_asks_before_it_connects
        test_a_cable_plugged_into_a_dark_player_on_trial_asks_and_connect_starts_the_session
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_01_boot.py"
        mini_512_flipped_landscape 20 900
        test_a_saved_flipped_landscape_turns_before_anything_is_lit
    )
    player_add_image_test("${settle_figure_scenario}" mini_512_settings_figure 300 900
        ${settle_figure_cases})
    player_add_image_test("${usb_equalizer_scenario}" mini_512_usb_equalizer 160 900
        ${usb_equalizer_cases})
    player_add_image_test("${equalizer_editing_scenario}" mini_512_equalizer_editing 160 900
        ${equalizer_editing_cases})
    player_add_image_test("${live_equalizer_scenario}" mini_512_usb_live_equalizer 160 900
        ${live_equalizer_cases})
elseif(ECHO_BOARD STREQUAL "fosi-neo")
    player_add_boot_test(fosi-neo device_image test_neo_boot.py)
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_01_boot.py"
        fosi_neo_flipped_landscape 20 900
        test_a_saved_flipped_landscape_turns_before_anything_is_lit
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_14_usb_prompt.py"
        fosi_neo_usb_prompt 100 900
        test_a_cable_plugged_into_a_dark_player_on_trial_asks_and_connect_starts_the_session
    )
    player_add_image_test("${settle_figure_scenario}" fosi_neo_settings_figure 300 900
        ${settle_figure_cases})
    player_add_image_test("${usb_equalizer_scenario}" fosi_neo_usb_equalizer 160 900
        ${usb_equalizer_cases})
    player_add_image_test("${equalizer_editing_scenario}" fosi_neo_equalizer_editing 160 900
        ${equalizer_editing_cases})
    player_add_image_test("${live_equalizer_scenario}" fosi_neo_usb_live_equalizer 160 900
        ${live_equalizer_cases})
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_30_usb_throughput.py"
        fosi_neo_usb_storage 300 900
        test_both_cards_use_the_pll_during_the_session_and_return_to_the_crystal
        test_hot_inserting_sd_card_during_usb_storage_keeps_polling_usb
        test_a_usb_reset_while_the_card_waits_for_data_leaves_both_drives_working
        test_a_usb_reset_while_the_card_is_busy_leaves_both_drives_working
        test_fast_card_keeps_its_rate_for_local_io_after_usb
        test_checking_music_on_sd_after_usb
        test_card_writes_stream_one_command_each_and_read_back_intact
        test_a_card_write_error_reaches_the_host_and_drops_the_card_to_the_crystal
        test_card_removed_during_unplug_warning_stays_on_the_crystal
        test_crystal_demoted_card_stays_on_the_crystal_across_usb
        test_a_card_read_error_at_speed_fails_that_read_and_the_repeat_reads_at_the_crystal
        test_at_full_speed_streamed_transfers_keep_to_the_cores_packet_limit
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_30_usb_space.py"
        fosi_neo_usb_storage_space 100 900
        test_usb_serves_a_large_exfat_card_before_counting_free_space
        test_a_bitmap_read_error_at_speed_is_retried_at_the_crystal
        test_an_unknown_filesystem_keeps_the_fast_card_clock
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_neo_dac.py"
        fosi_neo_usb_dac 160 900
        test_the_side_keys_change_the_volume_at_once_and_the_wheel_never_does
        test_center_plays_or_pauses_the_computer_from_every_page
        test_the_wheel_walks_the_pages_into_settings_and_back_closes_them
        test_holding_center_opens_and_closes_settings
        test_back_leaves_the_dac_for_the_usb_choices
        test_double_clicking_center_closes_settings_then_leaves_the_dac
        test_a_highlighted_back_lets_go_after_a_rest
        test_a_side_key_lights_the_dark_screen_and_still_changes_the_volume
        test_back_leaves_the_dac_from_the_vu_look
        test_back_leaves_the_dac_from_the_spectrum_look
        test_back_leaves_the_dac_from_the_scope_look
        test_back_leaves_the_dac_from_the_quiet_look
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/scenarios/test_47_dac_looks.py"
        fosi_neo_dac_looks 160 900
        test_the_header_leaves_four_seconds_after_a_key_and_the_next_key_brings_it_back
        test_every_look_streams_48000_without_a_gap
        test_every_look_streams_96000_without_a_gap
        test_every_look_streams_192000_without_a_gap
    )
    player_add_image_test("${CMAKE_CURRENT_SOURCE_DIR}/emulator/test_neo_controls.py"
        fosi_neo_controls 100 900
        test_double_clicking_center_goes_back_one_level
        test_the_wheel_scrubs_now_playing_and_rests_while_center_is_held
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
            elseif(case_name STREQUAL "test_normal_boot_reaches_the_home_screen_using_only_the_user_volume"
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
    player_add_decoder_test(m4a m4a_stream_tool 300)
endif()
