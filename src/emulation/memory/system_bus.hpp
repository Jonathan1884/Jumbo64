#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace jumbo64::emulation {

class MemoryMap;

// Big-endian, byte-addressed physical bus. Unmapped reads return the matching
// byte lane from the last 32-bit bus value, preserving open-bus behavior.
class SystemBus {
public:
    using WriteObserver = void (*)(void*, std::uint32_t) noexcept;
    explicit SystemBus(MemoryMap& map) noexcept;

    [[nodiscard]] bool is_mapped(std::uint32_t address) const noexcept { return map_.is_mapped(address); }

    [[nodiscard]] std::uint8_t read8(std::uint32_t address);
    [[nodiscard]] std::uint16_t read16(std::uint32_t address);
    [[nodiscard]] std::uint32_t read32(std::uint32_t address);
    [[nodiscard]] std::uint64_t read64(std::uint32_t address);

    void write8(std::uint32_t address, std::uint8_t value);
    void write16(std::uint32_t address, std::uint16_t value);
    void write32(std::uint32_t address, std::uint32_t value);
    void write64(std::uint32_t address, std::uint64_t value);

    [[nodiscard]] std::uint32_t open_bus_value() const noexcept { return open_bus_; }
    void set_open_bus_value(std::uint32_t value) noexcept { open_bus_ = value; }
    void set_write_observer(void* context, WriteObserver observer) noexcept { observer_context_ = context; write_observer_ = observer; }
    void clear_write_observer(void* context) noexcept { if (observer_context_ == context) { observer_context_ = nullptr; write_observer_ = nullptr; } }

private:
    MemoryMap& map_;
    std::uint32_t open_bus_{0xFFFFFFFFu};
    void* observer_context_{nullptr};
    WriteObserver write_observer_{nullptr};
};

} // namespace jumbo64::emulation
