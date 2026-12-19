#include "io_interface.hpp"

namespace jumbo64::emulation {

std::uint8_t IoInterface::read8(std::uint32_t offset) {
    if (offset < RamOffset || offset >= RamOffset + RamSize)
        return 0xFF;
    return ram_[offset - RamOffset];
}

void IoInterface::write8(std::uint32_t offset, std::uint8_t value) {
    if (offset < RamOffset || offset >= RamOffset + RamSize)
        return;
    ram_[offset - RamOffset] = value;
}

void IoInterface::reset() noexcept {
    ram_.fill(0);
}

} // namespace jumbo64::emulation
