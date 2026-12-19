#pragma once

#include "../memory/memory_map.hpp"
#include "../memory/ram.hpp"

#include <cstddef>
#include <cstdint>

namespace jumbo64::emulation {

// 64DD expansion-port device. Its 4 MiB expansion RDRAM is a separate
// device from the N64 motherboard's native 4 MiB RDRAM.
class DiskDrive64 final : public BusDevice {
public:
    static constexpr std::size_t ExpansionRamSize = 4u * 1024u * 1024u;

    DiskDrive64();

    [[nodiscard]] std::uint8_t read8(std::uint32_t offset) override;
    void write8(std::uint32_t offset, std::uint8_t value);
    void reset() noexcept;

    [[nodiscard]] std::size_t expansion_ram_size() const noexcept {
        return expansion_ram_.size();
    }

private:
    Ram expansion_ram_;
};

} // namespace jumbo64::emulation
