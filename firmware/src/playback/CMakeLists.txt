add_library(echo_playback STATIC
    bookmarks.c
    bookmarks_decode.c
    cassette_budget.c
    listening_export.c
    listening_clear.c
    listening_cursor.c
    listening_log.c
    listening_log_open.c
    listening_log_reload.c
    listening_log_write.c
    listening_recap.c
    listening_stats.c
    listening_track.c
    moments.c
    mix_catalog.c
    mix_catalog_path.c
    mix_identity.c
    mix_identity_record.c
    mix_resolve.c
    mix_tape.c
    play_queue.c
    play_queue_build.c
    play_queue_stream.c
    resume_rewind.c
    resume_state.c
    session_journal.c
    smart_list.c
    spoken.c
    spoken_chapter.c
    spoken_folder.c
    spoken_shelf.c
    store.c
    store_job.c
    store_progress.c
    track_keys.c
    track_keys_path.c
    track_order.c
    track_transition.c
    up_next.c
    up_next_state.c
)
target_include_directories(echo_playback PUBLIC include)
target_link_libraries(echo_playback
    PUBLIC echo_core echo_library
    PRIVATE echo_options echo_compact echo_lto
)
