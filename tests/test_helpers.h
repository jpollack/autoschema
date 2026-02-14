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
        if (val.is_string()) {
            obs.field_values.emplace_back(id, ExtractedValue{val.get<std::string>()});
        } else if (val.is_number()) {
            obs.field_values.emplace_back(id, ExtractedValue{val.get<double>()});
        } else if (val.is_boolean()) {
            obs.field_values.emplace_back(id, ExtractedValue{val.get<bool>()});
        } else if (val.is_null()) {
            obs.field_values.emplace_back(id, ExtractedValue{std::monostate{}});
        } else if (val.is_array()) {
            ArrayInfo info;
            info.length = val.size();
            info.type_counts = {};
            for (const auto& elem : val) {
                if (elem.is_string()) info.type_counts[0]++;
                else if (elem.is_number()) info.type_counts[1]++;
                else if (elem.is_boolean()) info.type_counts[2]++;
                else if (elem.is_null()) info.type_counts[3]++;
                else if (elem.is_array()) info.type_counts[4]++;
                else if (elem.is_object()) info.type_counts[5]++;
            }
            obs.field_values.emplace_back(id, ExtractedValue{std::move(info)});
        } else if (val.is_object()) {
            obs.field_values.emplace_back(id, ExtractedValue{ObjectTag{}});
        }
    }
    std::sort(obs.field_ids.begin(), obs.field_ids.end());
    std::sort(obs.field_values.begin(), obs.field_values.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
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
