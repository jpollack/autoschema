// tests/e2e/e2e_test.cpp
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <array>
#include <string>

using json = nlohmann::json;

#ifndef TEST_DATA_DIR
#define TEST_DATA_DIR "test_data"
#endif

#ifndef AUTOSCHEMA_BIN
#define AUTOSCHEMA_BIN "./build/autoschema"
#endif

namespace {

// Run autoschema on a file and capture stdout.
// Returns exit code. Output in out_stdout.
int run_autoschema(const std::string& args, std::string& out_stdout) {
    std::string cmd = std::string(AUTOSCHEMA_BIN) + " " + args + " 2>/dev/null";
    std::array<char, 4096> buffer;
    std::string result;

    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return -1;

    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result += buffer.data();
    }

    int status = pclose(pipe);
    out_stdout = result;
    return WEXITSTATUS(status);
}

// Read a file into a string.
std::string read_file(const std::string& path) {
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Compare two JSON values, ignoring key order (nlohmann::json handles this).
void expect_json_eq(const json& actual, const json& expected, const std::string& context = "") {
    EXPECT_EQ(actual, expected) << "JSON mismatch" << (context.empty() ? "" : " at " + context);
}

} // namespace

// --- Golden-file E2E tests ---

TEST(E2ETest, DesignDocExample) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/design_doc_example.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

TEST(E2ETest, NestedOrders) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/nested_orders.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/nested_orders.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

TEST(E2ETest, MixedTypesNested) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/mixed_types_nested.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/mixed_types_nested.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

TEST(E2ETest, SingleObject) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/single_object.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/single_object.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

TEST(E2ETest, SimpleArrayJson) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/simple_array.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/simple_array.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

TEST(E2ETest, WithComments) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/with_comments.jsonc", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/with_comments.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

// --- CLI option E2E tests ---

TEST(E2ETest, CompactOutput) {
    std::string output;
    int rc = run_autoschema("--compact " + std::string(TEST_DATA_DIR) + "/single_object.json", output);
    ASSERT_EQ(rc, 0);

    // Compact output should have no newlines within the JSON (it's all on one line)
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Compact output is not valid JSON";

    // Verify it's actually compact: no indentation
    std::string trimmed = output;
    while (!trimmed.empty() && (trimmed.back() == '\n' || trimmed.back() == '\r')) {
        trimmed.pop_back();
    }
    EXPECT_EQ(trimmed.find('\n'), std::string::npos) << "Compact output should be a single line";
}

TEST(E2ETest, SampleCountOption) {
    std::string output;
    int rc = run_autoschema("--sample-count 1 " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    // Check that sample_values arrays have at most 1 element
    for (const auto& type : actual["types"]) {
        for (const auto& [fname, fdesc] : type["fields"].items()) {
            if (fdesc.contains("sample_values")) {
                EXPECT_LE(fdesc["sample_values"].size(), 1u)
                    << "Field " << fname << " should have at most 1 sample value";
            }
        }
    }
}

TEST(E2ETest, ErrorOnBadFile) {
    std::string output;
    int rc = run_autoschema("nonexistent_file_that_does_not_exist.json", output);
    EXPECT_NE(rc, 0) << "Should exit with non-zero on bad file";
}

TEST(E2ETest, ApiEnvelope) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/api_envelope.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/api_envelope.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    // Structural assertions: single_object input, nested results array
    EXPECT_EQ(actual["meta"]["input_format"], "single_object");
    EXPECT_EQ(actual["meta"]["total_records"], 1);
}

TEST(E2ETest, StringFormats) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/string_formats.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/string_formats.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    // Verify format detection on known fields
    bool found = false;
    for (const auto& type : actual["types"]) {
        if (!type["fields"].contains("uuid_field")) continue;
        found = true;
        EXPECT_EQ(type["fields"]["uuid_field"]["format"], "uuid");
        EXPECT_EQ(type["fields"]["email_field"]["format"], "email");
        EXPECT_EQ(type["fields"]["ipv4_field"]["format"], "ipv4");
        EXPECT_EQ(type["fields"]["datetime_field"]["format"], "date-time");
        EXPECT_EQ(type["fields"]["date_field"]["format"], "date");
        EXPECT_EQ(type["fields"]["uri_field"]["format"], "uri");
        break;
    }
    EXPECT_TRUE(found) << "Should find a type with format fields";
}

TEST(E2ETest, LogData) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/log_data.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/log_data.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    // Structural assertions
    EXPECT_EQ(actual["meta"]["input_format"], "ndjson");
    EXPECT_EQ(actual["meta"]["total_records"], 10);
}

TEST(E2ETest, DeepNested) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/deep_nested.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/deep_nested.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    // Structural assertions
    EXPECT_EQ(actual["meta"]["input_format"], "json_array");
    EXPECT_EQ(actual["meta"]["total_records"], 2);
    // Should have discovered types at multiple nesting levels
    EXPECT_GE(actual["types"].size(), 3u);
}

TEST(E2ETest, EmptyInput) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/empty.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/empty.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    EXPECT_EQ(actual["meta"]["total_records"], 0);
}

TEST(E2ETest, EmptyObjects) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/empty_objects.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    EXPECT_EQ(actual["meta"]["total_records"], 3);
    EXPECT_EQ(actual["meta"]["input_format"], "ndjson");
    // Should have discovered at least one type
    EXPECT_GE(actual["types"].size(), 1u);
}

TEST(E2ETest, AlwaysEmptyArrays) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/always_empty_arrays.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/always_empty_arrays.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    // Verify the tags field has element_type "unknown"
    bool found_tags = false;
    for (const auto& type : actual["types"]) {
        if (type["fields"].contains("tags")) {
            found_tags = true;
            EXPECT_EQ(type["fields"]["tags"]["element_type"], "unknown");
            break;
        }
    }
    EXPECT_TRUE(found_tags) << "Should find a type with tags field";
}

TEST(E2ETest, AlwaysNullField) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/always_null_field.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    EXPECT_EQ(actual["meta"]["total_records"], 3);

    // Verify the deleted_at field has type "null"
    bool found = false;
    for (const auto& type : actual["types"]) {
        if (type["fields"].contains("deleted_at")) {
            found = true;
            EXPECT_EQ(type["fields"]["deleted_at"]["type"], "null");
            EXPECT_EQ(type["fields"]["deleted_at"]["count"], 0);
            EXPECT_DOUBLE_EQ(type["fields"]["deleted_at"]["presence"].get<double>(), 1.0);
            break;
        }
    }
    EXPECT_TRUE(found) << "Should find a type with deleted_at field";
}

TEST(E2ETest, SingleRecordStatsMinimal) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/single_object.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    EXPECT_EQ(actual["meta"]["total_records"], 1);
    // Should have exactly one type
    ASSERT_EQ(actual["types"].size(), 1u);
    EXPECT_EQ(actual["types"][0]["count"], 1);

    // All fields should have presence 1.0
    for (const auto& [fname, fdesc] : actual["types"][0]["fields"].items()) {
        EXPECT_DOUBLE_EQ(fdesc["presence"].get<double>(), 1.0)
            << "Field " << fname << " should have presence 1.0 in single-record input";
    }
}

TEST(E2ETest, DeepRecursiveStructure) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/deep_recursive.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    EXPECT_EQ(actual["meta"]["total_records"], 1);
    // Should discover types at multiple depths without crashing
    EXPECT_GE(actual["types"].size(), 1u);

    // Verify valid JSON output (round-trip)
    std::string re_serialized = actual.dump();
    json re_parsed = json::parse(re_serialized, nullptr, false);
    EXPECT_FALSE(re_parsed.is_discarded());
}

TEST(E2ETest, MessyJsonWithCommentsAndTrailingCommas) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/messy_json.jsonc", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    EXPECT_EQ(actual["meta"]["total_records"], 2);
    // Should have parsed both records despite comments and trailing commas
    EXPECT_GE(actual["types"].size(), 1u);
}

TEST(E2ETest, VersionFlag) {
    std::string cmd = std::string(AUTOSCHEMA_BIN) + " --version 2>&1";
    std::array<char, 4096> buffer;
    std::string result;
    FILE* pipe = popen(cmd.c_str(), "r");
    ASSERT_NE(pipe, nullptr);
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result += buffer.data();
    }
    pclose(pipe);
    EXPECT_NE(result.find("autoschema version"), std::string::npos);
}
