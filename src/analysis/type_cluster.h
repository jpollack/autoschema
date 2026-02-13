// src/analysis/type_cluster.h
#pragma once

#include <string>

namespace autoschema {

// Identifies a discriminator field and the value for this cluster.
struct Discriminator {
    std::string field;
    std::string value;
};

} // namespace autoschema
