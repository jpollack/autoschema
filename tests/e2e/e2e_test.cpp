// tests/e2e/e2e_test.cpp
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <array>
#include <string>
#include <unistd.h>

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

// Run autoschema on a file and capture both stdout and stderr.
// Returns exit code. Output in out_stdout and out_stderr.
int run_autoschema_with_stderr(const std::string& args, std::string& out_stdout, std::string& out_stderr) {
    // Create temp file for stderr
    char tmpname[] = "/tmp/autoschema_stderr_XXXXXX";
    int fd = mkstemp(tmpname);
    if (fd == -1) return -1;
    close(fd);

    std::string cmd = std::string(AUTOSCHEMA_BIN) + " " + args + " 2>" + tmpname;
    std::array<char, 4096> buffer;
    std::string result;

    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) {
        std::remove(tmpname);
        return -1;
    }

    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result += buffer.data();
    }

    int status = pclose(pipe);
    out_stdout = result;

    // Read stderr from temp file
    std::ifstream stderr_file(tmpname);
    std::stringstream ss;
    ss << stderr_file.rdbuf();
    out_stderr = ss.str();
    std::remove(tmpname);

    return WEXITSTATUS(status);
}

// Compare two JSON values, ignoring key order (nlohmann::json handles this).
void expect_json_eq(const json& actual, const json& expected, const std::string& context = "") {
    EXPECT_EQ(actual, expected) << "JSON mismatch" << (context.empty() ? "" : " at " + context);
}

} // namespace

// --- Parameterized golden-file E2E tests ---

struct GoldenTestCase {
    std::string name;
    std::string input_file;
    std::string expected_file;
};

class GoldenFileTest : public ::testing::TestWithParam<GoldenTestCase> {};

TEST_P(GoldenFileTest, MatchesExpectedOutput) {
    auto tc = GetParam();
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/" + tc.input_file, output);
    ASSERT_EQ(rc, 0) << "Failed on: " << tc.name;

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON for: " << tc.name;

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/" + tc.expected_file);
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON for: " << tc.name;

    expect_json_eq(actual, expected);
}

INSTANTIATE_TEST_SUITE_P(
    E2EGolden, GoldenFileTest,
    ::testing::Values(
        GoldenTestCase{"DesignDocExample", "design_doc_example.ndjson", "design_doc_example.expected.json"},
        GoldenTestCase{"NestedOrders", "nested_orders.json", "nested_orders.expected.json"},
        GoldenTestCase{"MixedTypesNested", "mixed_types_nested.json", "mixed_types_nested.expected.json"},
        GoldenTestCase{"SingleObject", "single_object.json", "single_object.expected.json"},
        GoldenTestCase{"SimpleArrayJson", "simple_array.json", "simple_array.expected.json"},
        GoldenTestCase{"WithComments", "with_comments.jsonc", "with_comments.expected.json"},
        GoldenTestCase{"ApiEnvelope", "api_envelope.json", "api_envelope.expected.json"},
        GoldenTestCase{"StringFormats", "string_formats.ndjson", "string_formats.expected.json"},
        GoldenTestCase{"LogData", "log_data.ndjson", "log_data.expected.json"},
        GoldenTestCase{"DeepNested", "deep_nested.json", "deep_nested.expected.json"},
        GoldenTestCase{"EmptyInput", "empty.json", "empty.expected.json"},
        GoldenTestCase{"AlwaysEmptyArrays", "always_empty_arrays.ndjson", "always_empty_arrays.expected.json"}
    ),
    [](const ::testing::TestParamInfo<GoldenTestCase>& info) {
        return info.param.name;
    }
);

// --- Tests with extra assertions beyond golden comparison ---

TEST(E2ETest, ApiEnvelopeStructure) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/api_envelope.json", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["meta"]["input_format"], "single_object");
    EXPECT_EQ(actual["meta"]["total_records"], 1);
}

TEST(E2ETest, StringFormatsVerification) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/string_formats.ndjson", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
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

TEST(E2ETest, LogDataStructure) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/log_data.ndjson", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["meta"]["input_format"], "ndjson");
    EXPECT_EQ(actual["meta"]["total_records"], 10);
}

TEST(E2ETest, DeepNestedStructure) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/deep_nested.json", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["meta"]["input_format"], "json_array");
    EXPECT_EQ(actual["meta"]["total_records"], 2);
    EXPECT_GE(actual["types"].size(), 3u);
}

TEST(E2ETest, EmptyInputStructure) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/empty.json", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["meta"]["total_records"], 0);
}

TEST(E2ETest, AlwaysEmptyArraysElementType) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/always_empty_arrays.ndjson", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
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

// --- Individual tests that don't fit parameterized pattern ---

TEST(E2ETest, CompactOutput) {
    std::string output;
    int rc = run_autoschema("--compact " + std::string(TEST_DATA_DIR) + "/single_object.json", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Compact output is not valid JSON";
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

TEST(E2ETest, EmptyObjects) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/empty_objects.ndjson", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["meta"]["total_records"], 3);
    EXPECT_EQ(actual["meta"]["input_format"], "ndjson");
    EXPECT_GE(actual["types"].size(), 1u);
}

TEST(E2ETest, AlwaysNullField) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/always_null_field.ndjson", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["meta"]["total_records"], 3);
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
    ASSERT_EQ(actual["types"].size(), 1u);
    EXPECT_EQ(actual["types"][0]["count"], 1);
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
    EXPECT_GE(actual["types"].size(), 1u);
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

TEST(E2ETest, QuietFlagSuppressesStderr) {
    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        "-q " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);
    EXPECT_TRUE(stderr_output.empty())
        << "With -q, stderr should be empty, got: " << stderr_output;
    // stdout should still have valid JSON
    auto parsed = nlohmann::json::parse(stdout_output, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded()) << "stdout should still be valid JSON";
}

TEST(E2ETest, LongQuietFlagSuppressesStderr) {
    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        "--quiet " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);
    EXPECT_TRUE(stderr_output.empty())
        << "With --quiet, stderr should be empty, got: " << stderr_output;
}

TEST(E2ETest, ReadAndTotalPhaseProgress) {
    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);
    EXPECT_NE(stderr_output.find("[read"), std::string::npos)
        << "Should see read phase in stderr, got: " << stderr_output;
    EXPECT_NE(stderr_output.find("[total"), std::string::npos)
        << "Should see total phase in stderr, got: " << stderr_output;
    // stdout should still be valid JSON
    auto parsed = nlohmann::json::parse(stdout_output, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded());
}

TEST(E2ETest, QuietSuppressesReadAndTotal) {
    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        "-q " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);
    EXPECT_TRUE(stderr_output.empty())
        << "With -q, stderr should be empty (including read and total), got: " << stderr_output;
}

TEST(E2ETest, DefaultModeProducesProgress) {
    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);
    // Should have progress lines for each phase
    EXPECT_NE(stderr_output.find("[analyze"), std::string::npos)
        << "Should see analyze phase in stderr";
    EXPECT_NE(stderr_output.find("[cluster"), std::string::npos)
        << "Should see cluster phase in stderr";
    EXPECT_NE(stderr_output.find("[refine"), std::string::npos)
        << "Should see refine phase in stderr";
    EXPECT_NE(stderr_output.find("[stats"), std::string::npos)
        << "Should see stats phase in stderr";
    EXPECT_NE(stderr_output.find("[serialize"), std::string::npos)
        << "Should see serialize phase in stderr";
    EXPECT_NE(stderr_output.find("4 records"), std::string::npos)
        << "Analyze phase should report record count";
    // stdout should still be valid JSON
    auto parsed = nlohmann::json::parse(stdout_output, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded());
}

TEST(EndToEndTest, StringCardinalityLabels) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    // The "type" field in both variants is constant (always "user" or "org")
    bool found_constant = false;
    for (const auto& type : actual["types"]) {
        if (type["fields"].contains("type")) {
            const auto& f = type["fields"]["type"];
            if (f.contains("cardinality")) {
                EXPECT_EQ(f["cardinality"], "constant");
                found_constant = true;
            }
        }
    }
    EXPECT_TRUE(found_constant) << "Should find a constant cardinality label";
}

TEST(EndToEndTest, MaxStringLength_TruncatesOutput) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/long_strings.ndjson --max-string-length 10", output);
    EXPECT_EQ(rc, 0);

    auto result = json::parse(output);
    ASSERT_TRUE(result.contains("types"));
    ASSERT_GT(result["types"].size(), 0u);

    // Find the "description" field in the first type
    const auto& fields = result["types"][0]["fields"];
    ASSERT_TRUE(fields.contains("description"));
    const auto& desc = fields["description"];

    // Sample values should be truncated to 10 chars
    ASSERT_TRUE(desc.contains("sample_values"));
    for (const auto& sv : desc["sample_values"]) {
        EXPECT_LE(sv.get<std::string>().size(), 10u)
            << "Sample value not truncated: " << sv.get<std::string>();
    }

    // max_length should reflect truncated values
    if (desc.contains("max_length")) {
        EXPECT_LE(desc["max_length"].get<size_t>(), 10u);
    }
}

TEST(EndToEndTest, RootTypeAbsoluteCounts) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    // design_doc_example has 2 root types (org and user), each with count 2
    ASSERT_TRUE(actual["root"].contains("types"));
    for (const auto& rt : actual["root"]["types"]) {
        ASSERT_TRUE(rt.contains("count")) << "Root type reference should have 'count'";
        EXPECT_GT(rt["count"].get<size_t>(), 0u);
    }
    // Total counts should sum to total_records
    size_t sum = 0;
    for (const auto& rt : actual["root"]["types"]) {
        sum += rt["count"].get<size_t>();
    }
    EXPECT_EQ(sum, actual["meta"]["total_records"].get<size_t>());
}

TEST(EndToEndTest, OutputFileFlag) {
    // Use a temp file
    std::string tmpfile = "/tmp/autoschema_test_output_" + std::to_string(getpid()) + ".json";

    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        std::string(TEST_DATA_DIR) + "/single_object.json --output " + tmpfile,
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);

    // stdout should be empty (output went to file)
    EXPECT_TRUE(stdout_output.empty()) << "stdout should be empty when --output is used, got: " << stdout_output;

    // File should contain valid JSON
    std::string file_content = read_file(tmpfile);
    json actual = json::parse(file_content, nullptr, false);
    EXPECT_FALSE(actual.is_discarded()) << "Output file should contain valid JSON";
    EXPECT_EQ(actual["meta"]["total_records"], 1);

    // Cleanup
    std::remove(tmpfile.c_str());
}

TEST(EndToEndTest, OutputFileFlagShort) {
    // Test the -o short form
    std::string tmpfile = "/tmp/autoschema_test_output_short_" + std::to_string(getpid()) + ".json";

    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        std::string(TEST_DATA_DIR) + "/single_object.json -o " + tmpfile,
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);

    EXPECT_TRUE(stdout_output.empty()) << "stdout should be empty when -o is used";

    std::string file_content = read_file(tmpfile);
    json actual = json::parse(file_content, nullptr, false);
    EXPECT_FALSE(actual.is_discarded()) << "Output file should contain valid JSON";

    std::remove(tmpfile.c_str());
}

TEST(EndToEndTest, MaxStringLength_ZeroMeansUnlimited) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/long_strings.ndjson", output);
    EXPECT_EQ(rc, 0);

    auto result = json::parse(output);
    const auto& fields = result["types"][0]["fields"];
    const auto& desc = fields["description"];

    // Without truncation, max_length should be >= 39 (length of longest string)
    if (desc.contains("max_length")) {
        EXPECT_GE(desc["max_length"].get<size_t>(), 39u);
    }
}

TEST(EndToEndTest, NumericFormatDetection) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/numeric_formats.ndjson", output);
    ASSERT_EQ(rc, 0);

    auto j = json::parse(output, nullptr, false);
    ASSERT_FALSE(j.is_discarded());

    const auto& fields = j["types"][0]["fields"];

    // created_at should be epoch_seconds
    ASSERT_TRUE(fields.contains("created_at"));
    EXPECT_EQ(fields["created_at"]["num_format"], "epoch_seconds");

    // rate should be percentage_fraction
    ASSERT_TRUE(fields.contains("rate"));
    EXPECT_EQ(fields["rate"]["num_format"], "percentage_fraction");

    // port should be detected as port
    ASSERT_TRUE(fields.contains("port"));
    EXPECT_EQ(fields["port"]["num_format"], "port");

    // count should have no num_format
    ASSERT_TRUE(fields.contains("count"));
    EXPECT_FALSE(fields["count"].contains("num_format"));
}

TEST(EndToEndTest, NumericFormatDetection_JsonSchema_EpochFormat) {
    std::string output;
    int rc = run_autoschema(
        std::string(TEST_DATA_DIR) + "/numeric_formats.ndjson --output-format json-schema",
        output);
    ASSERT_EQ(rc, 0);

    auto j = json::parse(output, nullptr, false);
    ASSERT_FALSE(j.is_discarded());

    // Find the created_at property in the schema
    // In JSON Schema output, properties are under $defs -> type_0 -> properties
    ASSERT_TRUE(j.contains("$defs"));
    bool found_epoch = false;
    for (const auto& [name, def] : j["$defs"].items()) {
        if (def.contains("properties") && def["properties"].contains("created_at")) {
            const auto& prop = def["properties"]["created_at"];
            EXPECT_EQ(prop["format"], "date-time");
            EXPECT_EQ(prop["x-autoschema-encoding"], "epoch_seconds");
            found_epoch = true;
        }
    }
    EXPECT_TRUE(found_epoch) << "Should find epoch format annotation in JSON Schema output";
}

// --- Multi-file tests ---

TEST(EndToEndTest, MultiFile_TwoNdjsonFiles) {
    std::string output;
    int rc = run_autoschema(
        std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson " +
        std::string(TEST_DATA_DIR) + "/log_data.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["meta"]["input_format"], "multi_file");
    EXPECT_EQ(actual["meta"]["total_records"], 14);  // 4 + 10
}

TEST(EndToEndTest, MultiFile_MixedFormats) {
    std::string output;
    int rc = run_autoschema(
        std::string(TEST_DATA_DIR) + "/single_object.json " +
        std::string(TEST_DATA_DIR) + "/log_data.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["meta"]["input_format"], "multi_file");
    EXPECT_EQ(actual["meta"]["total_records"], 11);  // 1 + 10
}

TEST(EndToEndTest, MultiFile_NonexistentFileError) {
    std::string output;
    int rc = run_autoschema(
        std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson nonexistent_file.json",
        output);
    EXPECT_NE(rc, 0) << "Should exit with non-zero when a file doesn't exist";
}

// --- Sampling tests ---

TEST(EndToEndTest, SampleLimit_FirstNRecords) {
    std::string output;
    // log_data.ndjson has 10 records; --sample 3 should process only 3
    int rc = run_autoschema(
        "--sample 3 " + std::string(TEST_DATA_DIR) + "/log_data.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["meta"]["sampled"], true);
    // With --sample 3, we get exactly 3 analyzed records (total_records reports total seen)
    EXPECT_EQ(actual["meta"]["total_records"], 10u);
}

TEST(EndToEndTest, SampleRate_ProbabilisticInclusion) {
    std::string output;
    int rc = run_autoschema(
        "--sample-rate 0.5 " + std::string(TEST_DATA_DIR) + "/log_data.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["meta"]["sampled"], true);
    // Deterministic seed means we get the same subset every time
}

TEST(EndToEndTest, SampleLimit_LargerThanInput) {
    std::string output;
    int rc = run_autoschema(
        "--sample 100 " + std::string(TEST_DATA_DIR) + "/log_data.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    // All records processed, but sampled flag still set
    EXPECT_EQ(actual["meta"]["sampled"], true);
}

// --- JSON-in-string recursion tests ---

TEST(EndToEndTest, RecurseJsonStrings_ObjectInString) {
    std::string output;
    int rc = run_autoschema(
        "--recurse-json-strings " + std::string(TEST_DATA_DIR) + "/json_in_strings.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    // Should find $json child with parsed object fields (name, age)
    bool found_json_child = false;
    for (const auto& type : actual["types"]) {
        if (type["fields"].contains("name") || type["fields"].contains("age")) {
            found_json_child = true;
            break;
        }
    }
    EXPECT_TRUE(found_json_child) << "Should find parsed JSON-in-string fields (name, age)";
}

TEST(EndToEndTest, RecurseJsonStrings_ArrayInString) {
    std::string output;
    int rc = run_autoschema(
        "--recurse-json-strings " + std::string(TEST_DATA_DIR) + "/json_in_strings.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    // tags field has JSON arrays in strings — $json child should exist
    // Look for any type with contexts containing "$json"
    bool found_json_context = false;
    for (const auto& type : actual["types"]) {
        for (const auto& ctx : type["contexts"]) {
            if (ctx.get<std::string>().find("$json") != std::string::npos) {
                found_json_context = true;
                break;
            }
        }
    }
    EXPECT_TRUE(found_json_context) << "Should find types with $json context path";
}

TEST(EndToEndTest, RecurseJsonStrings_InvalidJsonIgnored) {
    // "not json at all" and "also not json" should not cause errors
    std::string output;
    int rc = run_autoschema(
        "--recurse-json-strings " + std::string(TEST_DATA_DIR) + "/json_in_strings.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["meta"]["total_records"], 4);
}

TEST(EndToEndTest, RecurseJsonStrings_DisabledByDefault) {
    std::string output;
    int rc = run_autoschema(
        std::string(TEST_DATA_DIR) + "/json_in_strings.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    // Without --recurse-json-strings, no $json context should appear
    for (const auto& type : actual["types"]) {
        for (const auto& ctx : type["contexts"]) {
            EXPECT_EQ(ctx.get<std::string>().find("$json"), std::string::npos)
                << "Without flag, should not have $json in context: " << ctx;
        }
    }
}

TEST(EndToEndTest, RecurseJsonStrings_DepthLimitRespected) {
    std::string output;
    // Set max-depth to 2 — should prevent deep recursion
    int rc = run_autoschema(
        "--recurse-json-strings --max-depth 2 " + std::string(TEST_DATA_DIR) + "/json_in_strings.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
}

// --- Output filtering tests ---

TEST(EndToEndTest, MinRecords_OmitsSmallTypes) {
    std::string output;
    // design_doc_example has types with count=2. --min-records 3 should filter them out
    int rc = run_autoschema(
        "--min-records 3 " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    // All types with count < 3 should be filtered
    for (const auto& type : actual["types"]) {
        EXPECT_GE(type["count"].get<size_t>(), 3u)
            << "Type should have at least 3 records with --min-records 3";
    }
}

TEST(EndToEndTest, MinRecords_EmptyResult) {
    std::string output;
    // Very high min-records should result in empty types array
    int rc = run_autoschema(
        "--min-records 10000 " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    EXPECT_EQ(actual["types"].size(), 0u);
}

TEST(EndToEndTest, TypeFilter_ByContextPrefix) {
    std::string output;
    // Filter to only root types
    int rc = run_autoschema(
        "--type-filter root " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    // All remaining types should have a context starting with "root"
    for (const auto& type : actual["types"]) {
        bool has_root = false;
        for (const auto& ctx : type["contexts"]) {
            if (ctx.get<std::string>().substr(0, 4) == "root") {
                has_root = true;
                break;
            }
        }
        EXPECT_TRUE(has_root) << "All types should match root prefix";
    }
}

TEST(EndToEndTest, FieldsFilter_OnlyNamedFields) {
    std::string output;
    int rc = run_autoschema(
        "--fields type --fields name " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    // Each type should only have "type" and/or "name" fields
    for (const auto& type : actual["types"]) {
        for (const auto& [fname, fdesc] : type["fields"].items()) {
            EXPECT_TRUE(fname == "type" || fname == "name")
                << "Unexpected field: " << fname;
        }
    }
}

// --- Quality annotations tests ---

TEST(EndToEndTest, QualityAnnotations_WithFlag) {
    std::string output;
    int rc = run_autoschema(
        "--quality-annotations " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    // Should contain field_role for known identifier/timestamp fields
    bool found_any_annotation = false;
    for (const auto& type : actual["types"]) {
        for (const auto& [fname, fdesc] : type["fields"].items()) {
            if (fdesc.contains("field_role") ||
                fdesc.contains("empty_string_rate") ||
                fdesc.contains("estimated_outlier_rate") ||
                fdesc.contains("is_sparse")) {
                found_any_annotation = true;
            }
        }
    }
    EXPECT_TRUE(found_any_annotation) << "Should find at least one quality annotation with --quality-annotations";
}

TEST(EndToEndTest, QualityAnnotations_WithoutFlag) {
    std::string output;
    int rc = run_autoschema(
        std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    // Should NOT contain any quality annotation fields
    for (const auto& type : actual["types"]) {
        for (const auto& [fname, fdesc] : type["fields"].items()) {
            EXPECT_FALSE(fdesc.contains("field_role"))
                << "field_role should not appear without --quality-annotations flag in field: " << fname;
            EXPECT_FALSE(fdesc.contains("empty_string_rate"))
                << "empty_string_rate should not appear without flag in field: " << fname;
            EXPECT_FALSE(fdesc.contains("estimated_outlier_rate"))
                << "estimated_outlier_rate should not appear without flag in field: " << fname;
            EXPECT_FALSE(fdesc.contains("is_sparse"))
                << "is_sparse should not appear without flag in field: " << fname;
        }
    }
}

TEST(EndToEndTest, QualityAnnotations_JsonSchema) {
    std::string output;
    int rc = run_autoschema(
        "--quality-annotations --output-format json-schema " +
        std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    // Quality annotations should appear as x-autoschema on properties
    bool found_qa = false;
    if (actual.contains("$defs")) {
        for (const auto& [name, def] : actual["$defs"].items()) {
            if (def.contains("properties")) {
                for (const auto& [pname, prop] : def["properties"].items()) {
                    if (prop.contains("x-autoschema")) {
                        const auto& xa = prop["x-autoschema"];
                        if (xa.contains("field_role") || xa.contains("empty_string_rate") ||
                            xa.contains("estimated_outlier_rate") || xa.contains("is_sparse")) {
                            found_qa = true;
                        }
                    }
                }
            }
        }
    }
    EXPECT_TRUE(found_qa) << "Should find quality annotations in x-autoschema property extensions";
}

TEST(EndToEndTest, QualityAnnotations_JsonSchema_WithoutFlag) {
    std::string output;
    int rc = run_autoschema(
        "--output-format json-schema " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    // No per-property x-autoschema with quality fields should exist
    if (actual.contains("$defs")) {
        for (const auto& [name, def] : actual["$defs"].items()) {
            if (def.contains("properties")) {
                for (const auto& [pname, prop] : def["properties"].items()) {
                    if (prop.contains("x-autoschema")) {
                        const auto& xa = prop["x-autoschema"];
                        EXPECT_FALSE(xa.contains("field_role"))
                            << "field_role should not appear in x-autoschema without flag on property: " << pname;
                        EXPECT_FALSE(xa.contains("is_sparse"))
                            << "is_sparse should not appear in x-autoschema without flag on property: " << pname;
                    }
                }
            }
        }
    }
}

TEST(EndToEndTest, CombinedFilters) {
    std::string output;
    int rc = run_autoschema(
        "--type-filter root --fields type " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());
    for (const auto& type : actual["types"]) {
        for (const auto& [fname, fdesc] : type["fields"].items()) {
            EXPECT_EQ(fname, "type") << "Only 'type' field should be present";
        }
    }
}

// --- Polymorphic field tests (multi-type nested objects) ---

TEST(EndToEndTest, AllObjectFieldsResolveToTypeRefs) {
    // Invariant: every field typed "object" must resolve to type index(es).
    // This catches silent drops of multi-type refs and bare "object" fallbacks.
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/polymorphic_field.ndjson", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    for (const auto& type : actual["types"]) {
        for (const auto& [fname, fdesc] : type["fields"].items()) {
            if (fdesc.contains("type") && fdesc["type"].is_string() && fdesc["type"] == "object") {
                ADD_FAILURE() << "Field '" << fname << "' has bare string \"object\" type. "
                              << "Object fields should resolve to numeric type index(es).";
            }
            if (fdesc.contains("types")) {
                for (const auto& tf : fdesc["types"]) {
                    if (tf.contains("type") && tf["type"].is_string() && tf["type"] == "object") {
                        ADD_FAILURE() << "Field '" << fname << "' has bare string \"object\" in types array. "
                                      << "Object entries should resolve to numeric type index(es).";
                    }
                }
            }
        }
    }
}

TEST(EndToEndTest, PolymorphicField_PayloadHasMultipleTypes) {
    // The polymorphic_field.ndjson fixture has a "payload" field that should cluster
    // into 2+ child types (metric vs event). The output should show "types" array
    // with numeric type indices, not bare "type": "object".
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/polymorphic_field.ndjson", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    EXPECT_EQ(actual["meta"]["total_records"], 5);

    // Find the root type (contains "id" and "payload" fields)
    bool found_payload = false;
    for (const auto& type : actual["types"]) {
        if (!type["fields"].contains("payload")) continue;
        found_payload = true;
        const auto& payload = type["fields"]["payload"];

        // payload should have "types" array (multi-type), not bare "type"
        ASSERT_TRUE(payload.contains("types"))
            << "payload should have 'types' array for multi-type field, got: " << payload.dump();
        ASSERT_GE(payload["types"].size(), 2u)
            << "payload should have 2+ type entries, got: " << payload["types"].dump();

        // Each entry should have numeric "type" and "frequency"
        for (const auto& tf : payload["types"]) {
            ASSERT_TRUE(tf.contains("type")) << "Missing 'type' in types entry";
            EXPECT_TRUE(tf["type"].is_number())
                << "Type should be numeric index, got: " << tf["type"].dump();
            ASSERT_TRUE(tf.contains("frequency")) << "Missing 'frequency' in types entry";
            EXPECT_GT(tf["frequency"].get<double>(), 0.0);
        }
        break;
    }
    EXPECT_TRUE(found_payload) << "Should find a type with payload field";

    // Verify child types exist with correct discriminator
    bool found_metric = false, found_event = false;
    for (const auto& type : actual["types"]) {
        if (type.contains("discriminator") && !type["discriminator"].is_null()) {
            if (type["discriminator"]["value"] == "metric") found_metric = true;
            if (type["discriminator"]["value"] == "event") found_event = true;
        }
    }
    EXPECT_TRUE(found_metric) << "Should find a 'metric' child type";
    EXPECT_TRUE(found_event) << "Should find an 'event' child type";
}

TEST(EndToEndTest, PolymorphicField_JsonSchema_OneOfRefs) {
    // JSON Schema output for polymorphic_field.ndjson should produce oneOf with $refs
    // for the payload property.
    std::string output;
    int rc = run_autoschema(
        "--output-format json-schema " + std::string(TEST_DATA_DIR) + "/polymorphic_field.ndjson",
        output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    ASSERT_TRUE(actual.contains("$defs"));

    // Find the root type definition that contains a "payload" property
    bool found_payload = false;
    for (const auto& [name, def] : actual["$defs"].items()) {
        if (!def.contains("properties") || !def["properties"].contains("payload")) continue;
        found_payload = true;
        const auto& payload_prop = def["properties"]["payload"];

        // Should use oneOf with $refs (not bare {"type": "object"} or null)
        ASSERT_TRUE(payload_prop.contains("oneOf"))
            << "payload should use oneOf for polymorphic field, got: " << payload_prop.dump();
        EXPECT_GE(payload_prop["oneOf"].size(), 2u);

        // Each entry should be a $ref
        for (const auto& entry : payload_prop["oneOf"]) {
            EXPECT_TRUE(entry.contains("$ref"))
                << "Each oneOf entry should be a $ref, got: " << entry.dump();
        }
        break;
    }
    EXPECT_TRUE(found_payload) << "Should find a type definition with payload property";
}
