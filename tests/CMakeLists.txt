add_executable(autoschema_tests
    foundation_test.cpp
)

target_link_libraries(autoschema_tests PRIVATE
    GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(autoschema_tests)

# Smoke test: run the binary and verify it prints the version string
add_test(NAME smoke_test COMMAND $<TARGET_FILE:autoschema>)
set_tests_properties(smoke_test PROPERTIES
    PASS_REGULAR_EXPRESSION "autoschema version"
)
