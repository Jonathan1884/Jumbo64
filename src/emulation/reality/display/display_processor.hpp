#pragma once

#include "memory/memory_map.hpp"
#include "memory/system_bus.hpp"

#include <array>
#include <cstdint>
#include <functional>

namespace jumbo64::emulation {

class DisplayProcessor final : public BusDevice {
public:
    static constexpr std::uint32_t RegisterSize = 0x20;
    using DmemRead = std::function<std::uint8_t(std::uint16_t)>;
    using FullSyncCallback = std::function<void()>;

    explicit DisplayProcessor(SystemBus& bus, DmemRead dmem_read = {},
                              FullSyncCallback full_sync = {});
    [[nodiscard]] std::uint8_t read8(std::uint32_t offset) override;
    void write8(std::uint32_t offset, std::uint8_t value) override;
    void reset() noexcept;

    [[nodiscard]] std::uint32_t current() const noexcept { return current_; }
    [[nodiscard]] std::uint32_t color_image_address() const noexcept { return color_image_address_; }
    [[nodiscard]] std::uint32_t color_image_width() const noexcept { return color_image_width_; }
    [[nodiscard]] std::uint32_t fill_color() const noexcept { return fill_color_; }
    [[nodiscard]] std::uint64_t commands_executed() const noexcept { return commands_executed_; }

private:
    SystemBus& bus_;
    DmemRead dmem_read_;
    FullSyncCallback full_sync_;
    std::array<std::uint32_t, 8> registers_{};
    std::uint32_t status_{};
    std::uint32_t current_{};
    std::uint32_t color_image_address_{};
    std::uint32_t color_image_width_{320};
    std::uint8_t color_image_size_{2};
    std::uint32_t fill_color_{};
    std::uint32_t scissor_x0_{}, scissor_y0_{}, scissor_x1_{1024}, scissor_y1_{1024};
    std::uint64_t commands_executed_{};

    [[nodiscard]] std::uint32_t read_register(std::uint8_t index) const noexcept;
    void write_register(std::uint8_t index, std::uint32_t value);
    void process_commands();
    [[nodiscard]] std::uint64_t read_command(std::uint32_t address) const;
    void execute_command(std::uint64_t command);
    void fill_rectangle(std::uint32_t xh, std::uint32_t yh,
                        std::uint32_t xl, std::uint32_t yl);
};

} // namespace jumbo64::emulation