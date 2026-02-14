// src/analysis/scalar_accumulator.h
#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <set>
#include <cstddef>
#include <cmath>
#include <limits>

namespace autoschema {

// Accumulates statistics for scalar values observed at a tree location.
// Tracks type counts, string values, numeric min/max/sum, integer-only flag.
class ScalarAccumulator {
public:
    ScalarAccumulator();

    // Observe a scalar JSON value. Ignores objects and arrays.
    void observe(const nlohmann::json& value);

    // Typed scalar observers (avoid nlohmann::json temporaries).
    void observe_string(std::string_view s);
    void observe_number(double v);
    void observe_boolean(bool v);
    void observe_null();

    // Type counts
    size_t string_count() const { return string_count_; }
    size_t number_count() const { return number_count_; }
    size_t boolean_count() const { return boolean_count_; }
    size_t null_count() const { return null_count_; }
    size_t total_count() const { return string_count_ + number_count_ + boolean_count_ + null_count_; }

    // String stats
    const std::set<std::string>& string_values() const { return string_values_; }
    bool string_values_capped() const { return string_values_capped_; }

    // Numeric stats (valid only when number_count > 0)
    double numeric_min() const { return num_min_; }
    double numeric_max() const { return num_max_; }
    double numeric_sum() const { return num_sum_; }
    bool all_integers() const { return number_count_ > 0 && all_integers_; }

    // Boolean stats (valid only when boolean_count > 0)
    size_t true_count() const { return true_count_; }

    // Configuration
    static constexpr size_t kDefaultMaxStringValues = 10000;
    void set_max_string_values(size_t n) { max_string_values_ = n; }
    size_t max_string_values() const { return max_string_values_; }

private:
    size_t max_string_values_ = kDefaultMaxStringValues;
    size_t string_count_ = 0;
    size_t number_count_ = 0;
    size_t boolean_count_ = 0;
    size_t null_count_ = 0;

    std::set<std::string> string_values_;
    bool string_values_capped_ = false;

    double num_min_ = std::numeric_limits<double>::infinity();
    double num_max_ = -std::numeric_limits<double>::infinity();
    double num_sum_ = 0.0;
    bool all_integers_ = true;

    size_t true_count_ = 0;
};

} // namespace autoschema
