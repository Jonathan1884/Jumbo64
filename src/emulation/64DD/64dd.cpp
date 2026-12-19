#include "64dd.hpp"

namespace jumbo64::emulation {

DiskDrive64::DiskDrive64() : expansion_ram_(ExpansionRamSize) {}

std::uint8_t DiskDrive64::read8(std::uint32_t offset) {
    return expansion_ram_.read8(offset);
}

void DiskDrive64::write8(std::uint32_t offset, std::uint8_t value) {
    expansion_ram_.write8(offset, value);
}

void DiskDrive64::reset() noexcept {
    expansion_ram_.clear();
}

} // namespace jumbo64::emulation
