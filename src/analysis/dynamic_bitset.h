// src/analysis/dynamic_bitset.h
#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace autoschema {

class DynamicBitset {
public:
    explicit DynamicBitset(size_t num_bits)
        : words_((num_bits + 63) / 64, 0), num_bits_(num_bits) {}

    void set(size_t pos) {
        assert(pos < num_bits_);
        words_[pos / 64] |= (uint64_t{1} << (pos % 64));
    }

    bool test(size_t pos) const {
        assert(pos < num_bits_);
        return (words_[pos / 64] & (uint64_t{1} << (pos % 64))) != 0;
    }

    size_t popcount() const {
        size_t count = 0;
        for (uint64_t w : words_) {
            count += static_cast<size_t>(__builtin_popcountll(w));
        }
        return count;
    }

    size_t num_bits() const { return num_bits_; }
    size_t num_words() const { return words_.size(); }

    bool operator==(const DynamicBitset& other) const {
        return words_ == other.words_;
    }

    bool operator!=(const DynamicBitset& other) const {
        return words_ != other.words_;
    }

    bool operator<(const DynamicBitset& other) const {
        return words_ < other.words_;
    }

    DynamicBitset& operator|=(const DynamicBitset& other) {
        assert(words_.size() == other.words_.size());
        for (size_t i = 0; i < words_.size(); ++i) {
            words_[i] |= other.words_[i];
        }
        return *this;
    }

    // Compute Jaccard similarity: popcount(a & b) / popcount(a | b).
    static double jaccard(const DynamicBitset& a, const DynamicBitset& b) {
        assert(a.words_.size() == b.words_.size());
        size_t intersection = 0, union_size = 0;
        for (size_t i = 0; i < a.words_.size(); ++i) {
            intersection += static_cast<size_t>(__builtin_popcountll(a.words_[i] & b.words_[i]));
            union_size   += static_cast<size_t>(__builtin_popcountll(a.words_[i] | b.words_[i]));
        }
        return union_size == 0 ? 1.0 : static_cast<double>(intersection) / static_cast<double>(union_size);
    }

private:
    std::vector<uint64_t> words_;
    size_t num_bits_;
};

} // namespace autoschema
