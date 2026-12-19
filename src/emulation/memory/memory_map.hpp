#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace jumbo64::emulation {

class BusDevice {
public:
    virtual ~BusDevice() = default;
    [[nodiscard]] virtual std::uint8_t read8(std::uint32_t offset) = 0;
    virtual void write8(std::uint32_t offset, std::uint8_t value) = 0;
};

class MemoryMap {
public:
    void map_device(std::uint32_t start, std::uint32_t size,
                    std::shared_ptr<BusDevice> device, std::uint32_t device_offset = 0);

    [[nodiscard]] std::uint8_t read8(std::uint32_t address);
    void write8(std::uint32_t address, std::uint8_t value);
    [[nodiscard]] bool is_mapped(std::uint32_t address) const noexcept;

private:
    struct Region {
        std::uint32_t start;
        std::uint32_t size;
        std::uint32_t device_offset;
        std::shared_ptr<BusDevice> device;
    };

    [[nodiscard]] const Region* find_region(std::uint32_t address) const noexcept;
    [[nodiscard]] Region* find_region(std::uint32_t address) noexcept;
    std::vector<Region> regions_;
};

} // namespace jumbo64::emulation
