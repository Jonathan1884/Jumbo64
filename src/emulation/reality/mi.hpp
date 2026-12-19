#pragma once

#include "memory/memory_map.hpp"

#include <array>
#include <cstdint>
#include <functional>

namespace jumbo64::emulation {

// MIPS Interface (MI): the RCP's central interrupt aggregator and mode block.
// Register addresses are relative to physical 0x04300000.
class MipsInterface final : public BusDevice {
public:
    static constexpr std::uint32_t RegisterSize = 0x10;
    static constexpr std::uint32_t Version = 0x02020102u;

    enum class Interrupt : std::uint8_t {
        SignalProcessor = 0,
        Serial = 1,
        Audio = 2,
        Video = 3,
        Peripheral = 4,
        DisplayProcessor = 5
    };

    using InterruptCallback = std::function<void(bool)>;

    explicit MipsInterface(InterruptCallback callback = {});

    [[nodiscard]] std::uint8_t read8(std::uint32_t offset) override;
    void write8(std::uint32_t offset, std::uint8_t value) override;

    void reset() noexcept;
    void set_interrupt(Interrupt source, bool asserted);
    [[nodiscard]] std::uint32_t mode() const noexcept { return mode_; }
    [[nodiscard]] std::uint32_t interrupt_status() const noexcept { return interrupt_status_; }
    [[nodiscard]] std::uint32_t interrupt_mask() const noexcept { return interrupt_mask_; }
    [[nodiscard]] bool interrupt_pending() const noexcept {
        return (interrupt_status_ & interrupt_mask_) != 0;
    }

private:
    std::uint32_t mode_{0};
    std::uint32_t interrupt_status_{0};
    std::uint32_t interrupt_mask_{0};
    InterruptCallback interrupt_callback_;

    void update_interrupt_line();
};

} // namespace jumbo64::emulation
