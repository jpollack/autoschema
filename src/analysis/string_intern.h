// src/analysis/string_intern.h
#pragma once

#include <cassert>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace autoschema {

class StringInternTable {
public:
    // Intern a string, returning its ID. If already interned, returns existing ID.
    uint32_t intern(const std::string& s) {
        auto it = forward_.find(s);
        if (it != forward_.end()) return it->second;
        uint32_t id = static_cast<uint32_t>(reverse_.size());
        forward_[s] = id;
        reverse_.push_back(s);
        return id;
    }

    // Look up ID for an already-interned string. Returns UINT32_MAX if not found.
    uint32_t find(const std::string& s) const {
        auto it = forward_.find(s);
        return it != forward_.end() ? it->second : UINT32_MAX;
    }

    // Resolve ID back to string.
    const std::string& resolve(uint32_t id) const {
        assert(id < reverse_.size());
        return reverse_[id];
    }

    size_t size() const { return reverse_.size(); }

private:
    std::unordered_map<std::string, uint32_t> forward_;
    std::vector<std::string> reverse_;
};

} // namespace autoschema
