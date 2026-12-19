#pragma once

#include "cpu/cpu.hpp"
#include "memory/memory_map.hpp"
#include "memory/ram.hpp"
#include "memory/system_bus.hpp"
#include "misc/device_scheduler.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace jumbo64::emulation {

class N64 {
public:
    explicit N64(std::size_t rdram_size = 4 * 1024 * 1024);

    void power_on();
    void reset();

    [[nodiscard]] SystemBus& bus() noexcept { return bus_; }
    [[nodiscard]] const SystemBus& bus() const noexcept { return bus_; }
    [[nodiscard]] Cpu& cpu() noexcept { return cpu_; }
    [[nodiscard]] const Cpu& cpu() const noexcept { return cpu_; }
    [[nodiscard]] DeviceScheduler& scheduler() noexcept { return scheduler_; }
    [[nodiscard]] const DeviceScheduler& scheduler() const noexcept { return scheduler_; }
    [[nodiscard]] std::size_t rdram_size() const noexcept { return rdram_->size(); }

private:
    std::shared_ptr<Ram> rdram_;
    MemoryMap memory_map_;
    SystemBus bus_;
    Cpu cpu_;
    DeviceScheduler scheduler_;

    void configure_memory_map();
};

} // namespace jumbo64::emulation
