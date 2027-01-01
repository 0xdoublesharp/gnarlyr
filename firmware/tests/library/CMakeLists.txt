echo_add_unit_test(NAME test_flac_tag_faults
    SOURCES test_flac_tag_faults.c
    LIBRARIES echo_library_scan
)
echo_add_unit_test(NAME test_builder_sort
    SOURCES test_builder_sort.c
    LIBRARIES echo_library_scan
    PRIVATE_INCLUDES ${PROJECT_SOURCE_DIR}/src/library
)
