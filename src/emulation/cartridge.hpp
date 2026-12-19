#pragma once

#include "memory/memory_map.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace jumbo64::emulation {

class Cartridge final : public BusDevice {
public:
    static constexpr std::uint32_t BaseAddress = 0x10000000u;
    static constexpr std::uint32_t WindowSize = 0x04000000u;
    static constexpr std::size_t HeaderSize = 0x40u;

    void load(std::vector<std::uint8_t> image);
    void unload() noexcept;
    [[nodiscard]] bool loaded() const noexcept { return !rom_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return rom_.size(); }
    [[nodiscard]] const std::string& title() const noexcept { return title_; }
    [[nodiscard]] std::uint8_t country_code() const noexcept { return country_code_; }
    [[nodiscard]] std::uint32_t crc1() const noexcept { return crc1_; }
    [[nodiscard]] std::uint32_t crc2() const noexcept { return crc2_; }
    [[nodiscard]] const std::vector<std::uint8_t>& bytes() const noexcept { return rom_; }

    [[nodiscard]] std::uint8_t read8(std::uint32_t offset) override;
    void write8(std::uint32_t offset, std::uint8_t value) override;

private:
    std::vector<std::uint8_t> rom_;
    std::string title_;
    std::uint8_t country_code_{};
    std::uint32_t crc1_{};
    std::uint32_t crc2_{};
};

} // namespace jumbo64::emulation