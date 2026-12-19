#include "cpu_code_cache.hpp"
#include <algorithm>
#include <limits>
#include <utility>
namespace jumbo64::emulation {
const CpuCodeCache::Block* CpuCodeCache::find(std::uint64_t pc) const noexcept {
    const auto it = blocks_.find(pc);
    return it == blocks_.end() ? nullptr : &it->second;
}
void CpuCodeCache::insert(Block block) {
    block.generation = generation_;
    blocks_.insert_or_assign(block.virtual_pc, std::move(block));
}
void CpuCodeCache::invalidate_physical(std::uint32_t address, std::size_t size) noexcept {
    if (size == 0) return;
    const auto end = size > std::numeric_limits<std::uint32_t>::max() - address
        ? std::numeric_limits<std::uint32_t>::max() : address + static_cast<std::uint32_t>(size);
    for (auto it = blocks_.begin(); it != blocks_.end();) {
        const auto begin = it->second.physical_pc;
        const auto block_end = begin + static_cast<std::uint32_t>(it->second.instructions.size() * 4u);
        if (begin < end && block_end > address) it = blocks_.erase(it);
        else ++it;
    }
    ++generation_;
}
void CpuCodeCache::clear() noexcept { blocks_.clear(); ++generation_; }
}
