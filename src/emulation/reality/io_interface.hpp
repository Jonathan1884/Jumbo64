#pragma once

#include "memory/memory_map.hpp"

#include <array>
#include <cstdint>

namespace jumbo64::emulation {

// Peripheral Interface (PIF) memory window. The boot ROM is not bundled yet;
// this device currently models the writable 64-byte PIF RAM and control byte.
class IoInterface final : public BusDevice {
public:
    static constexpr std::uint32_t WindowSize = 0x800;
    static constexpr std::uint32_t RamOffset = 0x7C0;
    static constexpr std::uint32_t RamSize = 0x40;

    [[nodiscard]] std::uint8_t read8(std::uint32_t offset) override;
    void write8(std::uint32_t offset, std::uint8_t value) override;
    void reset() noexcept;

    [[nodiscard]] std::uint8_t ram(std::uint8_t offset) const noexcept {
        return offset < RamSize ? ram_[offset] : 0xFF;
    }
    [[nodiscard]] bool boot_rom_available() const noexcept { return false; }

private:
    std::array<std::uint8_t, RamSize> ram_{};
};

} // namespace jumbo64::emulation
