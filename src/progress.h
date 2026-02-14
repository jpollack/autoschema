// src/progress.h
#pragma once

#include <cstdio>
#include <string>
#include <chrono>
#include <vector>
#include <time.h>

namespace autoschema {

class Progress {
public:
    Progress() : constructed_(std::chrono::steady_clock::now()) {
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_constructed_);
    }

    void set_quiet(bool q) { quiet_ = q; }
    void set_timing(bool t) { timing_ = t; }

    void start_phase(const std::string& name) {
        current_phase_ = name;
        phase_start_ = std::chrono::steady_clock::now();
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_phase_start_);
    }

    void end_phase(const std::string& detail = "") {
        auto wall_end = std::chrono::steady_clock::now();
        struct timespec cpu_end;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_end);

        double wall_secs = std::chrono::duration<double>(wall_end - phase_start_).count();
        double cpu_secs = timespec_diff(cpu_phase_start_, cpu_end);

        if (timing_) {
            phase_timings_.push_back({current_phase_, wall_secs, cpu_secs});
        }

        if (quiet_ && !timing_) return;
        if (detail.empty()) {
            std::fprintf(stderr, "[%-10s] done (%.2fs)\n", current_phase_.c_str(), wall_secs);
        } else {
            std::fprintf(stderr, "[%-10s] %s (%.2fs)\n", current_phase_.c_str(), detail.c_str(), wall_secs);
        }
    }

    double total_elapsed() const {
        auto elapsed = std::chrono::steady_clock::now() - constructed_;
        return std::chrono::duration<double>(elapsed).count();
    }

    void print_total() {
        if (quiet_ && !timing_) return;
        std::fprintf(stderr, "[%-10s] %.2fs\n", "total", total_elapsed());
    }

    void dump_timing() {
        if (!timing_) return;

        struct timespec cpu_now;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_now);
        double total_wall = total_elapsed();
        double total_cpu = timespec_diff(cpu_constructed_, cpu_now);

        std::fprintf(stderr, "{\"phases\":{");
        for (size_t i = 0; i < phase_timings_.size(); ++i) {
            if (i > 0) std::fprintf(stderr, ",");
            std::fprintf(stderr, "\"%s\":{\"wall\":%.4f,\"cpu\":%.4f}",
                         phase_timings_[i].name.c_str(),
                         phase_timings_[i].wall,
                         phase_timings_[i].cpu);
        }
        std::fprintf(stderr, "},\"total\":{\"wall\":%.4f,\"cpu\":%.4f}}\n",
                     total_wall, total_cpu);
    }

private:
    static double timespec_diff(const struct timespec& start, const struct timespec& end) {
        return static_cast<double>(end.tv_sec - start.tv_sec) +
               static_cast<double>(end.tv_nsec - start.tv_nsec) / 1e9;
    }

    struct PhaseTiming {
        std::string name;
        double wall;
        double cpu;
    };

    bool quiet_ = false;
    bool timing_ = false;
    std::string current_phase_;
    std::chrono::steady_clock::time_point phase_start_;
    std::chrono::steady_clock::time_point constructed_;
    struct timespec cpu_phase_start_ = {};
    struct timespec cpu_constructed_ = {};
    std::vector<PhaseTiming> phase_timings_;
};

} // namespace autoschema
