#pragma once

#include "io_interface.hpp"
#include "memory/memory_map.hpp"
#include "memory/system_bus.hpp"

#include <cstdint>
#include <functional>

namespace jumbo64::emulation {

// Serial Interface (SI): 64-byte DMA bridge between RDRAM and PIF RAM.
class SerialInterface final : public BusDevice {
public:
    static constexpr std::uint32_t RegisterSize = 0x20;
    static constexpr std::uint32_t PifRamAddress = 0x1FC007C0u;
    static constexpr std::uint32_t PifRamSize = 64u;

    using InterruptCallback = std::function<void(bool)>;

    SerialInterface(SystemBus& bus, IoInterface& pif, InterruptCallback interrupt);
    [[nodiscard]] std::uint8_t read8(std::uint32_t offset) override;
    void write8(std::uint32_t offset, std::uint8_t value) override;
    void reset() noexcept;

    [[nodiscard]] std::uint32_t status() const noexcept { return status_; }
    [[nodiscard]] std::uint32_t dram_address() const noexcept { return dram_address_; }

private:
    static constexpr std::uint32_t StatusDmaBusy = 1u << 0;
    static constexpr std::uint32_t StatusReadBusy = 1u << 1;
    static constexpr std::uint32_t StatusDmaError = 1u << 3;
    static constexpr std::uint32_t StatusInterrupt = 1u << 12;

    SystemBus& bus_;
    IoInterface& pif_;
    InterruptCallback interrupt_callback_;
    std::uint32_t dram_address_{0};
    std::uint32_t pif_read_address_{PifRamAddress};
    std::uint32_t pif_write_address_{PifRamAddress};
    std::uint32_t status_{0};
    std::uint32_t write_latches_[8]{};

    [[nodiscard]] std::uint32_t read_register(std::uint8_t index) const noexcept;
    void write_register(std::uint8_t index, std::uint32_t value);
    void transfer(bool pif_to_rdram, std::uint32_t pif_address);
    void set_interrupt(bool asserted);
};

} // namespace jumbo64::emulation
