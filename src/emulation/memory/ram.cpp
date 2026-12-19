#include "ram.hpp"

#include <algorithm>
#include <stdexcept>

namespace jumbo64::emulation {

Ram::Ram(std::size_t size) : bytes_(size, 0) {
    if (size == 0)
        throw std::invalid_argument("RAM size must be non-zero");
}

std::uint8_t Ram::read8(std::uint32_t offset) {
    if (offset >= bytes_.size())
        return 0xFF;
    return bytes_[offset];
}

void Ram::write8(std::uint32_t offset, std::uint8_t value) {
    if (offset < bytes_.size())
        bytes_[offset] = value;
}

void Ram::clear(std::uint8_t value) noexcept {
    std::fill(bytes_.begin(), bytes_.end(), value);
}

} // namespace jumbo64::emulation
