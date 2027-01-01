add_library(echo_codec STATIC
    alac.c
    ogg_packet.c
    flac.c
    flac_bits.c
    qoa_header.c
    qoa_decode.c
)
target_include_directories(echo_codec PUBLIC include)
target_link_libraries(echo_codec
    PUBLIC echo_core
    PRIVATE echo_options
)
