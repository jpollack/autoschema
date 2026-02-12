// tests/e2e/large_input_test.cpp
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <array>
#include <string>
#include <filesystem>
#include <chrono>

using json = nlohmann::json;

#ifndef AUTOSCHEMA_BIN
#define AUTOSCHEMA_BIN "./build/autoschema"
#endif

TEST(LargeInputTest, TenThousandRecords) {
    // Generate a temporary NDJSON file with 10,000 records
    std::string tmp_path = std::filesystem::temp_directory_path().string() + "/autoschema_large_test.ndjson";
    {
        std::ofstream f(tmp_path);
        for (int i = 0; i < 10000; ++i) {
            json record;
            record["id"] = i;
            record["name"] = "user_" + std::to_string(i);
            record["active"] = (i % 3 != 0);
            record["score"] = (i % 100) * 1.5;
            if (i % 5 == 0) {
                record["email"] = "user" + std::to_string(i) + "@example.com";
            }
            if (i % 7 == 0) {
                record["tags"] = json::array({"a", "b"});
            }
            f << record.dump() << "\n";
        }
    }

    // Run autoschema on it
    std::string cmd = std::string(AUTOSCHEMA_BIN) + " " + tmp_path + " 2>/dev/null";
    std::array<char, 4096> buffer;
    std::string result;
    FILE* pipe = popen(cmd.c_str(), "r");
    ASSERT_NE(pipe, nullptr);
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result += buffer.data();
    }
    int status = pclose(pipe);
    int rc = WEXITSTATUS(status);

    // Clean up
    std::filesystem::remove(tmp_path);

    ASSERT_EQ(rc, 0) << "autoschema should exit 0 on large input";

    json actual = json::parse(result, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output should be valid JSON";
    EXPECT_EQ(actual["meta"]["total_records"], 10000);
    EXPECT_EQ(actual["meta"]["input_format"], "ndjson");
}

TEST(LargeInputTest, HundredThousandRecords) {
    // Generate a temporary NDJSON file with 100,000 records
    std::string tmp_path = std::filesystem::temp_directory_path().string() + "/autoschema_100k_test.ndjson";
    {
        std::ofstream f(tmp_path);
        for (int i = 0; i < 100000; ++i) {
            json record;
            record["id"] = i;
            record["name"] = "user_" + std::to_string(i);
            record["active"] = (i % 3 != 0);
            record["score"] = (i % 100) * 1.5;
            if (i % 5 == 0) {
                record["email"] = "user" + std::to_string(i) + "@example.com";
            }
            if (i % 7 == 0) {
                record["tags"] = json::array({"a", "b"});
            }
            f << record.dump() << "\n";
        }
    }

    // Measure wall-clock time
    auto start = std::chrono::steady_clock::now();

    std::string cmd = std::string(AUTOSCHEMA_BIN) + " " + tmp_path + " 2>/dev/null";
    std::array<char, 4096> buffer;
    std::string result;
    FILE* pipe = popen(cmd.c_str(), "r");
    ASSERT_NE(pipe, nullptr);
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result += buffer.data();
    }
    int status = pclose(pipe);
    int rc = WEXITSTATUS(status);

    auto end = std::chrono::steady_clock::now();
    double elapsed_seconds = std::chrono::duration<double>(end - start).count();

    // Clean up
    std::filesystem::remove(tmp_path);

    ASSERT_EQ(rc, 0) << "autoschema should exit 0 on 100K input";

    json actual = json::parse(result, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output should be valid JSON";
    EXPECT_EQ(actual["meta"]["total_records"], 100000);

    // Performance target: under 60 seconds for 100K simple flat records
    // (includes file I/O overhead; Debug builds are slower than Release)
    EXPECT_LT(elapsed_seconds, 60.0)
        << "100K records took " << elapsed_seconds << "s (target: <60s)";

    // Log elapsed time for visibility
    std::fprintf(stderr, "[PERF] 100K records: %.2fs\n", elapsed_seconds);
}
