#pragma once

#include "../memory/system_bus.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace jumbo64::emulation {

// Functional R4300 cache arrays. D-cache is write-back/write-allocate;
// cache isolation exposes the cache data arrays without accessing the bus.
class CpuCache {
public:
    explicit CpuCache(SystemBus& bus) noexcept;
    void reset() noexcept;
    void set_isolation(bool enabled, bool instruction_cache) noexcept;

    [[nodiscard]] std::uint32_t fetch32(std::uint32_t physical_address);
    [[nodiscard]] std::uint8_t read8(std::uint32_t physical_address);
    [[nodiscard]] std::uint16_t read16(std::uint32_t physical_address);
    [[nodiscard]] std::uint32_t read32(std::uint32_t physical_address);
    [[nodiscard]] std::uint64_t read64(std::uint32_t physical_address);
    void write8(std::uint32_t physical_address, std::uint8_t value);
    void write16(std::uint32_t physical_address, std::uint16_t value);
    void write32(std::uint32_t physical_address, std::uint32_t value);
    void write64(std::uint32_t physical_address, std::uint64_t value);
    void operate(std::uint8_t operation, std::uint32_t physical_address, std::uint32_t* tag_lo = nullptr) noexcept;

private:
    // VR4300: 16 KiB I-cache with 32-byte lines; 8 KiB D-cache
    // with 16-byte lines. The storage uses the larger I-cache line size.
    static constexpr std::size_t InstructionLineSize = 32;
    static constexpr std::size_t DataLineSize = 16;
    static constexpr std::size_t InstructionLines = 512;
    static constexpr std::size_t DataLines = 512;
    static constexpr std::size_t MaximumLineSize = InstructionLineSize;

    struct Line {
        std::array<std::uint8_t, MaximumLineSize> bytes{};
        std::uint32_t tag{0};
        bool valid{false};
        bool dirty{false};
    };

    SystemBus& bus_;
    std::array<Line, InstructionLines> instruction_{};
    std::array<Line, DataLines> data_{};
    bool isolated_{false};
    bool isolate_instruction_{false};

    template<std::size_t N>
    [[nodiscard]] Line& line(std::array<Line, N>& cache, std::uint32_t address, bool fill, bool instruction_cache);
    void writeback(Line& item, std::size_t line_size) noexcept;
    [[nodiscard]] std::uint32_t load_tag(bool instruction_cache, std::uint32_t address) const noexcept;
    void store_tag(bool instruction_cache, std::uint32_t address, std::uint32_t tag_lo) noexcept;
    template<std::size_t N>
    void invalidate(std::array<Line, N>& cache, std::uint32_t address, bool writeback_first, bool instruction_cache) noexcept;
    template<std::size_t N>
    void index_invalidate(std::array<Line, N>& cache, std::uint32_t address, bool writeback_first, bool instruction_cache) noexcept;
    [[nodiscard]] std::uint8_t read_instruction_byte(std::uint32_t address);
};

} // namespace jumbo64::emulation
