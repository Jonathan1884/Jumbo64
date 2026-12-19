#pragma once
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>
namespace jumbo64::emulation {
class CpuCodeCache {
public:
    struct Block { std::uint64_t virtual_pc{}; std::uint32_t physical_pc{}; std::vector<std::uint32_t> instructions; std::uint64_t generation{}; };
    [[nodiscard]] const Block* find(std::uint64_t virtual_pc) const noexcept;
    void insert(Block block);
    void invalidate_physical(std::uint32_t address, std::size_t size) noexcept;
    void clear() noexcept;
    [[nodiscard]] std::size_t block_count() const noexcept { return blocks_.size(); }
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
private:
    std::unordered_map<std::uint64_t, Block> blocks_;
    std::uint64_t generation_{1};
};
}
