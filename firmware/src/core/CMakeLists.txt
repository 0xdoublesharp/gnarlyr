add_library(echo_core STATIC
    battery_estimate.c
    audio_visual.c
    calendar.c
    calendar_view.c
    clock_face.c
    debug_log.c
    debug_script.c
    debug_script_parse.c
    debug_span.c
    drive_path.c
    format.c
    format_bitrate.c
    format_chain.c
    frame_pacer.c
    frame_stats.c
    hash.c
    headphone_audio.c
    headphone_word.c
    headphone_audio_switch.c
    i18n.c
    key_chord.c
    key_crossing.c
    key_lock.c
    key_script.c
    key_tracker.c
    low_battery.c
    permutation.c
    parametric_model.c
    parametric.c
    parametric_curve.c
    parametric_bound.c
    power_policy.c
    random.c
    random_below.c
    record.c
    string_builder.c
    utf8.c
    wheel_turn.c
)
target_include_directories(echo_core PUBLIC include)
target_link_libraries(echo_core PRIVATE echo_options echo_compact)
if(CMAKE_CROSSCOMPILING AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(
        battery_estimate.c
        clock_face.c
        drive_path.c
        format.c
        frame_pacer.c
        frame_stats.c
        headphone_audio.c
        i18n.c
        key_chord.c
        key_crossing.c
        key_lock.c
        key_tracker.c
        low_battery.c
        parametric_model.c
        permutation.c
        power_policy.c
        record.c
        wheel_turn.c
        PROPERTIES COMPILE_OPTIONS "-Os;-flto;-ffat-lto-objects"
    )
    if(NOT ECHO_RELEASE)
        set_source_files_properties(debug_log.c PROPERTIES COMPILE_OPTIONS "-Oz;-flto;-ffat-lto-objects")
    endif()
endif()
if(NOT CMAKE_CROSSCOMPILING)
    target_compile_definitions(echo_core PRIVATE ECHO_BUILTIN_ENGLISH)
endif()
