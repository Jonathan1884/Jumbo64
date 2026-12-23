#include "system_bus.hpp"
#include "memory_map.hpp"

namespace jumbo64::emulation {

SystemBus::SystemBus(MemoryMap& map) noexcept : map_(map) {}

bool SystemBus::is_mapped(std::uint32_t address) const noexcept {
    return map_.is_mapped(address);
}

std::uint8_t SystemBus::read8(std::uint32_t address) {
    const auto shift = static_cast<unsigned>((3u - (address & 3u)) * 8u);
    if (!map_.is_mapped(address))
        return static_cast<std::uint8_t>(open_bus_ >> shift);

    const auto value = map_.read8(address);
    const auto lane_mask = 0xFFu << shift;
    open_bus_ = (open_bus_ & ~lane_mask) | (static_cast<std::uint32_t>(value) << shift);
    return value;
}

std::uint16_t SystemBus::read16(std::uint32_t address) {
    const auto value = static_cast<std::uint16_t>((static_cast<std::uint16_t>(read8(address)) << 8) |
                                                   read8(address + 1));
    return value;
}

std::uint32_t SystemBus::read32(std::uint32_t address) {
    const auto value = (static_cast<std::uint32_t>(read8(address)) << 24) |
                       (static_cast<std::uint32_t>(read8(address + 1)) << 16) |
                       (static_cast<std::uint32_t>(read8(address + 2)) << 8) |
                       static_cast<std::uint32_t>(read8(address + 3));
    open_bus_ = value;
    return value;
}

std::uint64_t SystemBus::read64(std::uint32_t address) {
    return (static_cast<std::uint64_t>(read32(address)) << 32) | read32(address + 4);
}

void SystemBus::write8(std::uint32_t address, std::uint8_t value) {
    const auto shift = static_cast<unsigned>((3u - (address & 3u)) * 8u);
    const auto lane_mask = 0xFFu << shift;
    open_bus_ = (open_bus_ & ~lane_mask) | (static_cast<std::uint32_t>(value) << shift);
    map_.write8(address, value);
    if (write_observer_) write_observer_(observer_context_, address);
}

void SystemBus::write16(std::uint32_t address, std::uint16_t value) {
    write8(address, static_cast<std::uint8_t>(value >> 8));
    write8(address + 1, static_cast<std::uint8_t>(value));
}

void SystemBus::write32(std::uint32_t address, std::uint32_t value) {
    open_bus_ = value;
    write8(address, static_cast<std::uint8_t>(value >> 24));
    write8(address + 1, static_cast<std::uint8_t>(value >> 16));
    write8(address + 2, static_cast<std::uint8_t>(value >> 8));
    write8(address + 3, static_cast<std::uint8_t>(value));
}

void SystemBus::write64(std::uint32_t address, std::uint64_t value) {
    write32(address, static_cast<std::uint32_t>(value >> 32));
    write32(address + 4, static_cast<std::uint32_t>(value));
}

} // namespace jumbo64::emulation
