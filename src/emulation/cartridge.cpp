#include "cartridge.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace jumbo64::emulation {
namespace {
std::uint32_t read_be32(const std::vector<std::uint8_t>& data, std::size_t offset) {
    return (static_cast<std::uint32_t>(data[offset]) << 24) |
           (static_cast<std::uint32_t>(data[offset + 1]) << 16) |
           (static_cast<std::uint32_t>(data[offset + 2]) << 8) |
           static_cast<std::uint32_t>(data[offset + 3]);
}
}

void Cartridge::load(std::vector<std::uint8_t> image) {
    if (image.size() < 0x1000u || image.size() > WindowSize || (image.size() & 3u) != 0)
        throw std::invalid_argument("Cartridge image must be 4 KiB–64 MiB and a multiple of four bytes.");

    const auto magic = read_be32(image, 0);
    if (magic == 0x37804012u) {
        for (std::size_t i = 0; i + 1 < image.size(); i += 2)
            std::swap(image[i], image[i + 1]);
    } else if (magic == 0x40123780u) {
        for (std::size_t i = 0; i + 3 < image.size(); i += 4) {
            std::swap(image[i], image[i + 3]);
            std::swap(image[i + 1], image[i + 2]);
        }
    } else if (magic != 0x80371240u) {
        throw std::invalid_argument("Unrecognized Nintendo 64 ROM byte order.");
    }

    rom_ = std::move(image);
    title_.assign(reinterpret_cast<const char*>(rom_.data() + 0x20), 20);
    while (!title_.empty() && (title_.back() == '\0' || title_.back() == ' '))
        title_.pop_back();
    country_code_ = rom_[0x3E];
    crc1_ = read_be32(rom_, 0x10);
    crc2_ = read_be32(rom_, 0x14);
}

void Cartridge::unload() noexcept {
    rom_.clear();
    title_.clear();
    country_code_ = 0;
    crc1_ = crc2_ = 0;
}

std::uint8_t Cartridge::read8(std::uint32_t offset) {
    return offset < rom_.size() ? rom_[offset] : 0xFFu;
}

void Cartridge::write8(std::uint32_t, std::uint8_t) {
    // Cartridge ROM is read-only. PI write commands are not implemented yet.
}

} // namespace jumbo64::emulation