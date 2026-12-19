#pragma once

#include "../memory/system_bus.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace jumbo64::emulation {

// Small functional R4300 cache model. Lines are direct-mapped and write-through
// for now; cache control opcodes are routed here rather than being ignored.
class CpuCache {
public:
    explicit CpuCache(SystemBus& bus) noexcept;
    void reset() noexcept;

    [[nodiscard]] std::uint32_t fetch32(std::uint32_t physical_address);
    [[nodiscard]] std::uint8_t read8(std::uint32_t physical_address);
    [[nodiscard]] std::uint16_t read16(std::uint32_t physical_address);
    [[nodiscard]] std::uint32_t read32(std::uint32_t physical_address);
    [[nodiscard]] std::uint64_t read64(std::uint32_t physical_address);
    void write8(std::uint32_t physical_address, std::uint8_t value);
    void write16(std::uint32_t physical_address, std::uint16_t value);
    void write32(std::uint32_t physical_address, std::uint32_t value);
    void write64(std::uint32_t physical_address, std::uint64_t value);
    void operate(std::uint8_t operation, std::uint32_t physical_address) noexcept;

private:
    static constexpr std::size_t LineSize = 16;
    static constexpr std::size_t InstructionLines = 1024; // 16 KiB R4300 instruction cache
    static constexpr std::size_t DataLines = 512;        // 8 KiB R4300 data cache

    struct Line {
        std::array<std::uint8_t, LineSize> bytes{};
        std::uint32_t tag{0};
        bool valid{false};
    };

    SystemBus& bus_;
    std::array<Line, InstructionLines> instruction_{};
    std::array<Line, DataLines> data_{};

    template<std::size_t N>
    [[nodiscard]] Line& line(std::array<Line, N>& cache, std::uint32_t address);
    [[nodiscard]] Line& data_line(std::uint32_t address);
    [[nodiscard]] std::uint8_t read_cached(std::array<Line, InstructionLines>& cache, std::uint32_t address);
    template<std::size_t N>
    void invalidate(std::array<Line, N>& cache, std::uint32_t address) noexcept;
};

} // namespace jumbo64::emulation
