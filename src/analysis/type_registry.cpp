// src/analysis/type_registry.cpp
#include "analysis/type_registry.h"

namespace autoschema {

size_t TypeRegistry::add_type(RegisteredType type) {
    size_t index = types_.size();
    type.index = index;
    types_.push_back(std::move(type));
    return index;
}

} // namespace autoschema
