// src/analysis/extracted_value.h
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace autoschema {

struct ArrayInfo {
    size_t length = 0;
    std::array<size_t, 6> type_counts = {};  // string=0,number=1,boolean=2,null=3,array=4,object=5
};

// Tag type for object-valued fields (no data, just presence).
struct ObjectTag {};

// Lightweight value: only what the analysis pipeline needs.
using ExtractedValue = std::variant<
    std::monostate,    // null
    bool,              // boolean
    double,            // number
    std::string,       // string
    ArrayInfo,         // array summary
    ObjectTag          // object (presence only)
>;

// --- Type checks ---

inline bool ev_is_null(const ExtractedValue& v) {
    return std::holds_alternative<std::monostate>(v);
}
inline bool ev_is_boolean(const ExtractedValue& v) {
    return std::holds_alternative<bool>(v);
}
inline bool ev_is_number(const ExtractedValue& v) {
    return std::holds_alternative<double>(v);
}
inline bool ev_is_string(const ExtractedValue& v) {
    return std::holds_alternative<std::string>(v);
}
inline bool ev_is_array(const ExtractedValue& v) {
    return std::holds_alternative<ArrayInfo>(v);
}
inline bool ev_is_object(const ExtractedValue& v) {
    return std::holds_alternative<ObjectTag>(v);
}

// --- Accessors (throws std::bad_variant_access if wrong type) ---

inline bool ev_get_boolean(const ExtractedValue& v) {
    return std::get<bool>(v);
}
inline double ev_get_number(const ExtractedValue& v) {
    return std::get<double>(v);
}
inline const std::string& ev_get_string(const ExtractedValue& v) {
    return std::get<std::string>(v);
}
inline const ArrayInfo& ev_get_array(const ExtractedValue& v) {
    return std::get<ArrayInfo>(v);
}

// --- Sorted-vector lookup helper ---

using FieldValueVec = std::vector<std::pair<uint32_t, ExtractedValue>>;

inline FieldValueVec::const_iterator ev_find(const FieldValueVec& vec, uint32_t field_id) {
    auto it = std::lower_bound(vec.begin(), vec.end(), field_id,
        [](const std::pair<uint32_t, ExtractedValue>& p, uint32_t id) {
            return p.first < id;
        });
    if (it != vec.end() && it->first == field_id) return it;
    return vec.end();
}

} // namespace autoschema
