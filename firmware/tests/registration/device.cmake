foreach(device_test audio_math backlight board_pins clock_governor core1_pace loader_request update_names update_trial slot_copy updater_profiles vop battery_gauge charge_trace watchdog wheel_encoder panic_text stall_watch bt_module card_write core1_control start_record dac_sequence dma_loop flac_accel headset_dips headset_monitor headset_remote jack_sense key_ladder key_ladder_model key_scanner module_retry restart_press msc panel pll sd_card stream_drift tick_clock updater usb_audio usb_audio_hid usb_audio_sink usb_activity usb_leave usb_level usb_live_eq usb_device usb_fallback usb_fifo usb_forced usb_plug usb_stall wav_source pc_profile debug_report power_history register_watch rtc_registers time_file wall_clock)
    echo_add_unit_test(NAME test_${device_test}
        SOURCES device/test_${device_test}.c
        LIBRARIES echo_device_logic
    )
endforeach()
target_sources(test_dac_sequence PRIVATE ${PROJECT_SOURCE_DIR}/platform/device/board/dac_live.c)
target_include_directories(test_dac_sequence PRIVATE ${PROJECT_SOURCE_DIR}/platform/device/board)
target_compile_definitions(test_updater_profiles PRIVATE FIRMWARE_MINI_IMAGE_ID="${FIRMWARE_MINI_IMAGE_ID}")

echo_add_unit_test(NAME test_alac_accel
    SOURCES device/test_alac_accel.c
    LIBRARIES echo_device_logic
)

echo_add_unit_test(NAME test_ape_accel
    SOURCES device/test_ape_accel.c
    LIBRARIES echo_device_logic
)

echo_add_unit_test(NAME test_emmc_layout
    SOURCES device/test_emmc_layout.c device/fake_disk.c
    LIBRARIES echo_device_logic
)
echo_add_unit_test(NAME test_storage_mount
    SOURCES device/test_storage_mount.c device/sparse_card.c
    LIBRARIES echo_device_logic
)
target_compile_definitions(test_storage_mount PRIVATE ECHO_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
echo_add_unit_test(NAME test_dsd_track
    SOURCES device/test_dsd_track.c
    LIBRARIES echo_device_logic
)
echo_add_unit_test(NAME test_board_libc
    SOURCES device/test_board_libc.c ${PROJECT_SOURCE_DIR}/platform/device/board/libc.c
)
target_compile_definitions(test_board_libc PRIVATE
    memcpy=board_memcpy memmove=board_memmove memset=board_memset memcmp=board_memcmp)
target_compile_options(test_board_libc PRIVATE -fno-builtin)

echo_add_unit_test(NAME test_wide_divide
    SOURCES device/test_wide_divide.c
    LIBRARIES echo_device_logic
)
add_subdirectory(device)
