cmake_minimum_required(VERSION 3.20)
project(autoschema VERSION 0.1.0 LANGUAGES CXX)

configure_file(src/version.h.in src/version.h)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compiler warnings
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Dependencies via FetchContent
include(FetchContent)

FetchContent_Declare(
    json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
)

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0
)

FetchContent_Declare(
    cli11
    GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
    GIT_TAG v2.4.1
)

FetchContent_Declare(
    simdjson
    GIT_REPOSITORY https://github.com/simdjson/simdjson.git
    GIT_TAG v3.12.2
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(json googletest cli11 simdjson)

# Parser library (shared between executable and tests)
add_library(autoschema_lib STATIC
    src/parser/input_reader.cpp
    src/parser/format_detector.cpp
    src/parser/json_parser.cpp
    src/parser/simdjson_parser.cpp
    src/analysis/context_path.cpp
    src/analysis/scalar_accumulator.cpp
    src/analysis/collection_node.cpp
    src/analysis/collector.cpp
    src/analysis/type_cluster.cpp
    src/analysis/jaccard_cluster.cpp
    src/analysis/discriminator.cpp
    src/analysis/value_refinement.cpp
    src/analysis/variant_detector.cpp
    src/analysis/type_equivalence.cpp
    src/analysis/type_registry.cpp
    src/analysis/refiner.cpp
    src/analysis/string_format_detector.cpp
    src/analysis/cardinality_classifier.cpp
    src/analysis/numeric_format_detector.cpp
    src/analysis/field_role_detector.cpp
    src/analysis/statistics.cpp
    src/output/serializer.cpp
    src/output/json_schema_serializer.cpp
)
target_include_directories(autoschema_lib PUBLIC src)
target_link_libraries(autoschema_lib PUBLIC nlohmann_json::nlohmann_json)
target_link_libraries(autoschema_lib PUBLIC simdjson)

# Main executable
add_executable(autoschema src/main.cpp)
target_include_directories(autoschema PRIVATE include src ${CMAKE_BINARY_DIR}/src)
target_link_libraries(autoschema PRIVATE autoschema_lib CLI11::CLI11)

# Tests
enable_testing()
add_subdirectory(tests)
