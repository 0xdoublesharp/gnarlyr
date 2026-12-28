add_library(echo_ui STATIC
    brand_mark.c
    choice_screen.c
    confirm_screen.c
    cover_flow.c
    fade.c
    footer_hints.c
    slide.c
    header.c
    icons.c
    label.c
    list_navigation.c
    list_view.c
    marquee.c
    menu_screen.c
    message_panel.c
    message_screen.c
    navigation.c
    placeholder_art.c
    record_art.c
    screen.c
    screen_stack.c
    status_bar.c
    theme.c
    toast.c
    wheel_header.c
    wire_figure.c
    wire_motion.c
)
target_include_directories(echo_ui PUBLIC include)
if(CMAKE_CROSSCOMPILING AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(status_bar.c PROPERTIES COMPILE_OPTIONS -Oz)
endif()
target_link_libraries(echo_ui
    PUBLIC echo_core echo_gfx
    PRIVATE echo_options echo_compact echo_lto
)
