// src/config.h
#pragma once

#include <cstddef>

namespace autoschema {

struct AnalysisConfig {
    double jaccard_threshold = 0.8;
    size_t cardinality_threshold = 50;
    size_t sample_count = 10;
    bool compact = false;
};

} // namespace autoschema
