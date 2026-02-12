add_executable(autoschema_tests
    config_test.cpp
    foundation_test.cpp
    parser/parse_result_test.cpp
    parser/input_reader_test.cpp
    parser/format_detector_test.cpp
    parser/json_parser_test.cpp
    analysis/context_path_test.cpp
    analysis/scalar_accumulator_test.cpp
    analysis/collection_node_test.cpp
    analysis/collector_test.cpp
    analysis/collector_integration_test.cpp
    analysis/type_cluster_test.cpp
    analysis/jaccard_cluster_test.cpp
    analysis/discriminator_test.cpp
    analysis/value_refinement_test.cpp
    analysis/variant_detector_test.cpp
    analysis/variant_detector_integration_test.cpp
    analysis/type_equivalence_test.cpp
    analysis/type_registry_test.cpp
    analysis/refiner_test.cpp
    analysis/refiner_integration_test.cpp
    analysis/field_descriptor_test.cpp
    analysis/string_format_detector_test.cpp
    analysis/cardinality_classifier_test.cpp
    analysis/statistics_test.cpp
    analysis/statistics_integration_test.cpp
    output/serializer_test.cpp
    output/serializer_integration_test.cpp
)

target_link_libraries(autoschema_tests PRIVATE
    autoschema_lib
    GTest::gtest_main
)

target_compile_definitions(autoschema_tests PRIVATE
    TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/test_data"
)

include(GoogleTest)
gtest_discover_tests(autoschema_tests)

# Smoke test: run the binary and verify it prints the version string
add_test(NAME smoke_test COMMAND $<TARGET_FILE:autoschema>)
set_tests_properties(smoke_test PROPERTIES
    PASS_REGULAR_EXPRESSION "autoschema version"
)

# Smoke test: run binary on NDJSON file and verify JSON output
add_test(NAME smoke_parse_ndjson
    COMMAND $<TARGET_FILE:autoschema> "${CMAKE_SOURCE_DIR}/test_data/simple.ndjson")
set_tests_properties(smoke_parse_ndjson PROPERTIES
    PASS_REGULAR_EXPRESSION "\"input_format\": \"ndjson\""
)

# Smoke test: run binary on JSON array file and verify JSON output
add_test(NAME smoke_parse_array
    COMMAND $<TARGET_FILE:autoschema> "${CMAKE_SOURCE_DIR}/test_data/simple_array.json")
set_tests_properties(smoke_parse_array PROPERTIES
    PASS_REGULAR_EXPRESSION "\"input_format\": \"json_array\""
)

# Smoke test: run binary on design doc example and verify JSON output
add_test(NAME smoke_design_doc_output
    COMMAND $<TARGET_FILE:autoschema> "${CMAKE_SOURCE_DIR}/test_data/design_doc_example.ndjson")
set_tests_properties(smoke_design_doc_output PROPERTIES
    PASS_REGULAR_EXPRESSION "\"total_records\": 4"
)
