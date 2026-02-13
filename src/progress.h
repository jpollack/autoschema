// src/progress.h
#pragma once

#include <cstdio>
#include <string>
#include <chrono>

namespace autoschema {

class Progress {
public:
    void set_quiet(bool q) { quiet_ = q; }

    void start_phase(const std::string& name) {
        current_phase_ = name;
        phase_start_ = std::chrono::steady_clock::now();
    }

    void end_phase(const std::string& detail = "") {
        if (quiet_) return;
        auto elapsed = std::chrono::steady_clock::now() - phase_start_;
        double secs = std::chrono::duration<double>(elapsed).count();
        if (detail.empty()) {
            std::fprintf(stderr, "[%-10s] done (%.2fs)\n", current_phase_.c_str(), secs);
        } else {
            std::fprintf(stderr, "[%-10s] %s (%.2fs)\n", current_phase_.c_str(), detail.c_str(), secs);
        }
    }

private:
    bool quiet_ = false;
    std::string current_phase_;
    std::chrono::steady_clock::time_point phase_start_;
};

} // namespace autoschema
