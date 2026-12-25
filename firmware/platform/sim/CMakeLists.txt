add_library(player_sim_options STATIC sim_options.c sim_script.c)
target_include_directories(player_sim_options PUBLIC .)
target_link_libraries(player_sim_options PUBLIC echo_core PRIVATE echo_options)

find_package(SDL2 CONFIG REQUIRED)

add_library(player_sim_codecs STATIC sim_codecs.c)
target_include_directories(player_sim_codecs SYSTEM PUBLIC ${PROJECT_SOURCE_DIR}/third_party/dr_libs)
target_compile_options(player_sim_codecs PRIVATE -w)

add_library(player_sim_decoder STATIC sim_decoder.c sim_ogg.c sim_qoa.c sim_wavpack.c)
target_include_directories(player_sim_decoder PUBLIC .)
target_link_libraries(player_sim_decoder PUBLIC echo_hal player_sim_codecs echo_device_logic echo_codec PRIVATE echo_core echo_options)

string(REPLACE ";" "|" ECHO_GLYPH_FACE_PATHS "${ECHO_GLYPH_FACE_FILES}")
add_library(player_sim_glyphs STATIC sim_glyphs.c)
target_include_directories(player_sim_glyphs PUBLIC .)
target_compile_definitions(player_sim_glyphs PRIVATE ECHO_GLYPH_FACE_PATHS="${ECHO_GLYPH_FACE_PATHS}")
target_link_libraries(player_sim_glyphs PUBLIC echo_gfx PRIVATE echo_options)

string(REPLACE ";" "|" ECHO_LANGUAGE_PACK_PATHS "${ECHO_LANGUAGE_PACK_FILES}")
add_library(player_sim_language STATIC sim_language.c)
target_compile_definitions(player_sim_language PRIVATE
    ECHO_LANGUAGE_PACK_PATHS="${ECHO_LANGUAGE_PACK_PATHS}")
target_link_libraries(player_sim_language PUBLIC echo_hal PRIVATE echo_options)
add_dependencies(player_sim_language echo_language_packs)

add_library(player_sim_storage STATIC sim_storage.c sim_user_state.c)
target_include_directories(player_sim_storage PUBLIC .)
target_link_libraries(player_sim_storage PUBLIC echo_hal PRIVATE echo_playback echo_settings echo_options)

add_library(player_sim_audio STATIC sim_audio.c)
target_include_directories(player_sim_audio PUBLIC .)
target_link_libraries(player_sim_audio PUBLIC player_sim_decoder player_sim_storage
    PRIVATE echo_device_logic echo_options SDL2::SDL2)
if(UNIX)
    target_link_libraries(player_sim_audio PRIVATE m)
endif()

add_executable(player_sim
    main.c
    sim_bluetooth.c
    sim_clock.c
    sim_display.c
    sim_input.c
    sim_power.c
    sim_system.c
)
target_compile_definitions(player_sim PRIVATE SDL_MAIN_HANDLED)
if(UNIX)
    add_custom_command(TARGET player_sim POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE_NAME:player_sim> $<TARGET_FILE_DIR:player_sim>/echo_sim
        VERBATIM)
endif()
add_custom_target(echo_sim DEPENDS player_sim)
target_link_libraries(player_sim PRIVATE player_sim_audio echo_app echo_device_logic player_sim_glyphs player_sim_language echo_library_scan player_sim_options player_sim_decoder player_sim_storage echo_options SDL2::SDL2)
