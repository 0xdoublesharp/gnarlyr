foreach(state_test usb_audio_state dac_sequence_faults audio_engine_faults)
    echo_add_unit_test(NAME test_${state_test}
        SOURCES test_${state_test}.c
        LIBRARIES echo_device_logic
    )
endforeach()

set(BOARD ${PROJECT_SOURCE_DIR}/platform/device/board)
echo_add_unit_test(NAME test_language_descriptor
    SOURCES test_language_descriptor.c ${BOARD}/language_descriptor.c
    LIBRARIES echo_device_logic echo_settings echo_ui echo_playback echo_test_pack
    PRIVATE_INCLUDES ${BOARD} ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/app/include
)
echo_add_unit_test(NAME test_button_caps
    SOURCES test_button_caps.c ${BOARD}/button_caps.c
    LIBRARIES echo_settings
    PRIVATE_INCLUDES ${BOARD}
)
echo_add_unit_test(NAME test_trial_storage_faults
    SOURCES test_trial_storage_faults.c
        ${BOARD}/trial_boot_module.c
        ${BOARD}/trial_script.c
        ${BOARD}/user_state_module.c
    LIBRARIES echo_device_logic echo_settings echo_ui echo_playback
    PRIVATE_INCLUDES ${BOARD} ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/app/include
)
echo_add_unit_test(NAME test_user_state_fat
    SOURCES test_user_state_fat.c sparse_card.c ${BOARD}/user_state_fat.c
    LIBRARIES echo_device_logic echo_settings
    PRIVATE_INCLUDES ${BOARD}
)
target_compile_definitions(test_user_state_fat PRIVATE
    ECHO_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures"
)
echo_add_unit_test(NAME test_trial_module
    SOURCES test_trial_module.c ${BOARD}/trial_module.c
    LIBRARIES echo_device_logic echo_settings echo_ui echo_playback
    PRIVATE_INCLUDES ${BOARD} ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/app/include
)
echo_add_unit_test(NAME test_update_motion
    SOURCES test_update_motion.c ${BOARD}/update.c
    LIBRARIES echo_device_logic echo_settings echo_ui echo_playback
    PRIVATE_INCLUDES ${BOARD} ${PROJECT_SOURCE_DIR}/src/app ${PROJECT_SOURCE_DIR}/src/app/include
)
echo_add_unit_test(NAME test_clock_no_rtc
    SOURCES test_clock_no_rtc.c ${BOARD}/debug_rtc.c
    LIBRARIES echo_device_logic echo_gfx echo_settings
    PRIVATE_INCLUDES ${BOARD} ${PROJECT_SOURCE_DIR}/src/app/include
)
target_compile_definitions(test_clock_no_rtc PRIVATE BOARD_HAS_RTC=0)
