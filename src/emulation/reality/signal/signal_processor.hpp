#pragma once

#include "rsp.hpp"
#include "memory/memory_map.hpp"
#include "memory/system_bus.hpp"

#include <array>
#include <cstdint>
#include <functional>

namespace jumbo64::emulation {

// Signal Processor interface: 8 KiB local memory, DMA registers and RSP control.
class SignalProcessor final : public BusDevice {
public:
    static constexpr std::uint32_t MemorySize = 0x2000;
    static constexpr std::uint32_t RegisterOffset = 0x2000;
    static constexpr std::uint32_t RegisterSize = 0x20;
    static constexpr std::uint32_t PcRegisterOffset = 0x2020;
    static constexpr std::uint32_t PcRegisterSize = 0x04;

    using InterruptCallback = std::function<void(bool)>;
    using CycleCallback = std::function<void(std::uint64_t)>;

    explicit SignalProcessor(SystemBus& bus, InterruptCallback callback = {},
                             CycleCallback cycle_callback = {});
    [[nodiscard]] std::uint8_t read8(std::uint32_t offset) override;
    void write8(std::uint32_t offset, std::uint8_t value) override;

    void reset() noexcept;
    [[nodiscard]] Rsp& rsp() noexcept { return rsp_; }
    [[nodiscard]] const Rsp& rsp() const noexcept { return rsp_; }
    std::uint32_t run_rsp(std::uint32_t instruction_budget);
    [[nodiscard]] std::uint32_t status() const noexcept { return status_; }
    [[nodiscard]] std::uint32_t memory_address() const noexcept { return sp_mem_addr_; }
    [[nodiscard]] std::uint32_t dram_address() const noexcept { return dram_addr_; }

private:
    SystemBus& bus_;
    Rsp rsp_{};
    InterruptCallback interrupt_callback_{};
    CycleCallback cycle_callback_{};
    std::uint32_t sp_mem_addr_{0};
    std::uint32_t dram_addr_{0};
    std::uint32_t read_length_{0};
    std::uint32_t write_length_{0};
    std::uint32_t status_{1u}; // HALT after reset.
    std::uint32_t semaphore_{0};
    bool dma_busy_{false};

    [[nodiscard]] std::uint32_t read_register(std::uint8_t index);
    void write_register(std::uint8_t index, std::uint32_t value);
    void write_status_commands(std::uint32_t commands);
    void transfer_dma(bool dram_to_sp, std::uint32_t length_register);
    void on_rsp_break();
    void update_interrupt(bool asserted = false);
};

} // namespace jumbo64::emulation
