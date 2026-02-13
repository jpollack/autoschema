// tests/progress_test.cpp
#include <gtest/gtest.h>
#include "progress.h"
#include <cstdio>
#include <string>
#include <thread>
#include <chrono>
#include <functional>
#include <unistd.h>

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
