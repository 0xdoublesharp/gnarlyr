add_library(echo_gfx STATIC
    art_codec.c
    canvas.c
    color.c
    font.c
    font_pack.c
    font_pack_extra.c
    frame_diff.c
    gradient.c
    image.c
    image_blocks.c
    image_quad.c
    image_tile.c
    rect.c
    strip_renderer.c
    text.c
    text_bidi.c
    text_style.c
    wireframe.c
)
target_include_directories(echo_gfx PUBLIC include)
if(CMAKE_CROSSCOMPILING)
    set_source_files_properties(canvas.c font_pack.c gradient.c image.c image_blocks.c image_quad.c image_tile.c text.c text_bidi.c
        text_style.c PROPERTIES COMPILE_OPTIONS -Os)
    set_source_files_properties(color.c font.c frame_diff.c rect.c strip_renderer.c wireframe.c
        PROPERTIES COMPILE_OPTIONS "-Os;-flto;-ffat-lto-objects")
endif()
target_link_libraries(echo_gfx
    PUBLIC echo_core
    PRIVATE echo_options echo_lto
)
