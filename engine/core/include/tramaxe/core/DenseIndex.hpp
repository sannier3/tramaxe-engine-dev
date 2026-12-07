#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tramaxe {

// Maps 32-bit ids (allocated increasingly, never reused) to positions in a dense array.
// Lookup, insertion and removal are O(1). Used with swap-and-pop removal:
//
//   const auto index = ids.find(id);           // DenseIndex::npos when absent
//   items[index] = std::move(items.back());    // move the last item into the hole
//   ids.set(items[index].id, index);
//   items.pop_back(); ids.erase(id);
class DenseIndex {
public:
    static constexpr std::uint32_t npos = 0xFFFFFFFFu;

    void set(std::uint32_t id, std::size_t index) {
        if(id >= slots_.size()) slots_.resize(std::size_t(id) + 1, npos);
        slots_[id] = std::uint32_t(index);
    }
    [[nodiscard]] std::uint32_t find(std::uint32_t id) const {
        return id < slots_.size() ? slots_[id] : npos;
    }
    void erase(std::uint32_t id) {
        if(id < slots_.size()) slots_[id] = npos;
    }
    void clear() { slots_.clear(); }

private:
    std::vector<std::uint32_t> slots_;
};

} // namespace tramaxe
