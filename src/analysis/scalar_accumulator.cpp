// src/analysis/scalar_accumulator.cpp
#include "analysis/scalar_accumulator.h"
#include <cmath>

namespace autoschema {

ScalarAccumulator::ScalarAccumulator() = default;

void ScalarAccumulator::observe(const nlohmann::json& value) {
    if (value.is_string()) {
        ++string_count_;
        if (!string_values_capped_) {
            string_values_.insert(value.get<std::string>());
            if (string_values_.size() >= max_string_values_) {
                string_values_capped_ = true;
            }
        }
    } else if (value.is_number()) {
        ++number_count_;
        double v = value.get<double>();
        if (v < num_min_) num_min_ = v;
        if (v > num_max_) num_max_ = v;
        num_sum_ += v;
        if (all_integers_ && std::floor(v) != v) {
            all_integers_ = false;
        }
    } else if (value.is_boolean()) {
        ++boolean_count_;
        if (value.get<bool>()) {
            ++true_count_;
        }
    } else if (value.is_null()) {
        ++null_count_;
    }
    // Ignore objects and arrays — they're handled structurally, not as scalars
}

} // namespace autoschema
