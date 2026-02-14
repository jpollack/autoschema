// tests/progress_test.cpp
#include <gtest/gtest.h>
#include "progress.h"
#include <cstdio>
#include <string>
#include <sstream>
#include <thread>
#include <chrono>
#include <functional>
#include <unistd.h>
#include <nlohmann/json.hpp>

// Helper: redirect stderr to a file, run a lambda, return captured output.
static std::string capture_stderr(std::function<void()> fn) {
    // Flush existing stderr
    std::fflush(stderr);

    // Create temp file
    char tmpname[] = "/tmp/progress_test_XXXXXX";
    int fd = mkstemp(tmpname);
    EXPECT_NE(fd, -1);

    // Redirect stderr to temp file via dup2
    int saved_fd = dup(STDERR_FILENO);
    dup2(fd, STDERR_FILENO);
    close(fd);

    fn();

    std::fflush(stderr);

    // Restore original stderr
    dup2(saved_fd, STDERR_FILENO);
    close(saved_fd);

    // Read temp file
    std::string result;
    FILE* f = std::fopen(tmpname, "r");
    if (f) {
        char buf[4096];
        while (std::fgets(buf, sizeof(buf), f)) {
            result += buf;
        }
        std::fclose(f);
    }
    std::remove(tmpname);
    return result;
}

TEST(ProgressTest, QuietSuppressesOutput) {
    autoschema::Progress progress;
    progress.set_quiet(true);

    std::string output = capture_stderr([&]() {
        progress.start_phase("parse");
        progress.end_phase("100 records");
    });

    EXPECT_TRUE(output.empty()) << "Quiet mode should produce no stderr output, got: " << output;
}

TEST(ProgressTest, NonQuietProducesOutput) {
    autoschema::Progress progress;
    progress.set_quiet(false);

    std::string output = capture_stderr([&]() {
        progress.start_phase("parse");
        progress.end_phase("100 records");
    });

    EXPECT_FALSE(output.empty()) << "Non-quiet mode should produce stderr output";
    EXPECT_NE(output.find("parse"), std::string::npos) << "Output should contain phase name";
    EXPECT_NE(output.find("100 records"), std::string::npos) << "Output should contain detail string";
    EXPECT_NE(output.find("s)"), std::string::npos) << "Output should contain elapsed time";
}

TEST(ProgressTest, EndPhaseWithoutDetail) {
    autoschema::Progress progress;
    progress.set_quiet(false);

    std::string output = capture_stderr([&]() {
        progress.start_phase("collect");
        progress.end_phase();
    });

    EXPECT_NE(output.find("collect"), std::string::npos) << "Output should contain phase name";
    EXPECT_NE(output.find("done"), std::string::npos) << "No-detail output should say 'done'";
}

TEST(ProgressTest, ElapsedTimeIsReasonable) {
    autoschema::Progress progress;
    progress.set_quiet(false);

    std::string output = capture_stderr([&]() {
        progress.start_phase("test");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        progress.end_phase();
    });

    // Should contain a time like "0.05s" — at minimum non-zero
    EXPECT_NE(output.find("s)"), std::string::npos);
    // The entire output should be a single line ending in newline
    size_t newline_count = 0;
    for (char c : output) {
        if (c == '\n') newline_count++;
    }
    EXPECT_EQ(newline_count, 1u) << "Each end_phase should produce exactly one line";
}

TEST(ProgressTest, TotalElapsedReturnsPositiveDuration) {
    autoschema::Progress progress;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    double elapsed = progress.total_elapsed();
    EXPECT_GE(elapsed, 0.015) << "total_elapsed should return positive wall-clock time";
    EXPECT_LE(elapsed, 5.0) << "total_elapsed should not be unreasonably large";
}

TEST(ProgressTest, PrintTotalProducesOutput) {
    autoschema::Progress progress;
    progress.set_quiet(false);

    std::string output = capture_stderr([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        progress.print_total();
    });

    EXPECT_NE(output.find("[total"), std::string::npos) << "Should contain [total] phase";
    EXPECT_NE(output.find("s\n"), std::string::npos) << "Should end with seconds and newline";
}

TEST(ProgressTest, PrintTotalQuietSuppressed) {
    autoschema::Progress progress;
    progress.set_quiet(true);

    std::string output = capture_stderr([&]() {
        progress.print_total();
    });

    EXPECT_TRUE(output.empty()) << "Quiet mode should suppress print_total output";
}

TEST(ProgressTest, TimingMode_DumpJsonProducesValidJson) {
    autoschema::Progress progress;
    progress.set_timing(true);

    std::string output = capture_stderr([&]() {
        progress.start_phase("parse");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        progress.end_phase("100 records");
        progress.dump_timing();
    });

    // Find the JSON line (starts with '{')
    std::string json_line;
    std::istringstream iss(output);
    std::string line;
    while (std::getline(iss, line)) {
        size_t start = line.find_first_not_of(" \t");
        if (start != std::string::npos && line[start] == '{') {
            json_line = line;
            break;
        }
    }
    ASSERT_FALSE(json_line.empty()) << "dump_timing should produce a JSON line, got:\n" << output;

    auto j = nlohmann::json::parse(json_line, nullptr, false);
    ASSERT_FALSE(j.is_discarded()) << "Timing JSON should be valid, got: " << json_line;

    ASSERT_TRUE(j.contains("phases"));
    ASSERT_TRUE(j["phases"].contains("parse"));
    EXPECT_TRUE(j["phases"]["parse"].contains("wall"));
    EXPECT_TRUE(j["phases"]["parse"].contains("cpu"));
    EXPECT_GT(j["phases"]["parse"]["wall"].get<double>(), 0.0);
    EXPECT_GE(j["phases"]["parse"]["cpu"].get<double>(), 0.0);

    ASSERT_TRUE(j.contains("total"));
    EXPECT_TRUE(j["total"].contains("wall"));
    EXPECT_TRUE(j["total"].contains("cpu"));
    EXPECT_GT(j["total"]["wall"].get<double>(), 0.0);
}

TEST(ProgressTest, TimingMode_ImpliesNotQuiet) {
    autoschema::Progress progress;
    progress.set_quiet(true);
    progress.set_timing(true);

    std::string output = capture_stderr([&]() {
        progress.start_phase("parse");
        progress.end_phase("100 records");
    });

    // Timing mode overrides quiet: phase output should still appear
    EXPECT_NE(output.find("parse"), std::string::npos)
        << "Timing mode should override quiet for phase output";
}

TEST(ProgressTest, TimingMode_NoJsonWhenNotEnabled) {
    autoschema::Progress progress;
    progress.set_timing(false);

    std::string output = capture_stderr([&]() {
        progress.start_phase("test");
        progress.end_phase();
        progress.dump_timing();
    });

    // Should not contain JSON timing output
    EXPECT_EQ(output.find("\"phases\""), std::string::npos)
        << "Without --timing, dump_timing should produce no JSON";
}
