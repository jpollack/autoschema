// tests/test_helpers.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <vector>

namespace autoschema {
namespace test {

// Create an ObjectObservation from a JSON object, interning field names.
inline ObjectObservation make_obs(const nlohmann::json& obj,
                                   StringInternTable& intern,
                                   const std::string& source_context = "") {
    ObjectObservation obs;
    obs.source_context = source_context;
    for (auto& [key, val] : obj.items()) {
        uint32_t id = intern.intern(key);
        obs.field_ids.push_back(id);
        obs.field_values[id] = val;
    }
    std::sort(obs.field_ids.begin(), obs.field_ids.end());
    return obs;
}

// Create an ObjectObservation with only field names (no values).
inline ObjectObservation make_obs_fields(std::initializer_list<const char*> fields,
                                          StringInternTable& intern) {
    ObjectObservation obs;
    for (const char* f : fields) {
        uint32_t id = intern.intern(f);
        obs.field_ids.push_back(id);
    }
    std::sort(obs.field_ids.begin(), obs.field_ids.end());
    return obs;
}

// Intern a list of field names and return sorted vector<uint32_t>.
inline std::vector<uint32_t> intern_fields(std::initializer_list<const char*> fields,
                                            StringInternTable& intern) {
    std::vector<uint32_t> ids;
    for (const char* f : fields) {
        ids.push_back(intern.intern(f));
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

// Check if a sorted vector<uint32_t> contains the interned ID of a field name.
inline bool has_field(const std::vector<uint32_t>& field_union,
                      const std::string& name,
                      const StringInternTable& intern) {
    uint32_t id = intern.find(name);
    if (id == UINT32_MAX) return false;
    return std::binary_search(field_union.begin(), field_union.end(), id);
}

} // namespace test
} // namespace autoschema
