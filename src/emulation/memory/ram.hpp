#pragma once

#include "memory_map.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace jumbo64::emulation {

class Ram final : public BusDevice {
public:
    explicit Ram(std::size_t size);

    [[nodiscard]] std::uint8_t read8(std::uint32_t offset) override;
    void write8(std::uint32_t offset, std::uint8_t value) override;

    [[nodiscard]] std::size_t size() const noexcept { return bytes_.size(); }
    void clear(std::uint8_t value = 0) noexcept;

private:
    std::vector<std::uint8_t> bytes_;
};

} // namespace jumbo64::emulation
