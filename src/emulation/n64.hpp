#pragma once

#include "64DD/64dd.hpp"
#include "cartridge.hpp"
#include "cpu/cpu.hpp"
#include "memory/memory_map.hpp"
#include "reality/mi.hpp"
#include "reality/io_interface.hpp"
#include "reality/serial_interface.hpp"
#include "reality/display/display_processor.hpp"
#include "reality/signal/signal_processor.hpp"
#include "memory/ram.hpp"
#include "memory/system_bus.hpp"
#include "misc/device_scheduler.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace jumbo64::emulation {

class N64 {
public:
    explicit N64(bool attach_64dd = false);

    void power_on();
    void reset();
    void load_cartridge(std::vector<std::uint8_t> image);
    void eject_cartridge() noexcept;
    [[nodiscard]] bool cartridge_loaded() const noexcept { return cartridge_->loaded(); }
    [[nodiscard]] Cartridge& cartridge() noexcept { return *cartridge_; }
    [[nodiscard]] const Cartridge& cartridge() const noexcept { return *cartridge_; }
    // Experimental HLE entry: skips the PIF/CIC IPL3 stage and places the
    // cartridge's second-stage boot code at its conventional RDRAM address.
    void boot_cartridge_hle();

    [[nodiscard]] SystemBus& bus() noexcept { return bus_; }
    [[nodiscard]] const SystemBus& bus() const noexcept { return bus_; }
    [[nodiscard]] Cpu& cpu() noexcept { return cpu_; }
    [[nodiscard]] const Cpu& cpu() const noexcept { return cpu_; }
    [[nodiscard]] IoInterface& io() noexcept { return *io_; }
    [[nodiscard]] const IoInterface& io() const noexcept { return *io_; }
    [[nodiscard]] SerialInterface& si() noexcept { return *si_; }
    [[nodiscard]] const SerialInterface& si() const noexcept { return *si_; }
    [[nodiscard]] MipsInterface& mi() noexcept { return *mi_; }
    [[nodiscard]] const MipsInterface& mi() const noexcept { return *mi_; }
    [[nodiscard]] SignalProcessor& sp() noexcept { return *sp_; }
    [[nodiscard]] DisplayProcessor& dp() noexcept { return *dp_; }
    [[nodiscard]] const DisplayProcessor& dp() const noexcept { return *dp_; }
    [[nodiscard]] const SignalProcessor& sp() const noexcept { return *sp_; }
    [[nodiscard]] DeviceScheduler& scheduler() noexcept { return scheduler_; }
    [[nodiscard]] const DeviceScheduler& scheduler() const noexcept { return scheduler_; }
    [[nodiscard]] std::size_t rdram_size() const noexcept { return rdram_->size(); }
    [[nodiscard]] bool has_64dd() const noexcept { return static_cast<bool>(disk_drive_); }
    [[nodiscard]] DiskDrive64* disk_drive() noexcept { return disk_drive_.get(); }
    [[nodiscard]] const DiskDrive64* disk_drive() const noexcept { return disk_drive_.get(); }

private:
    std::shared_ptr<Ram> rdram_;
    std::shared_ptr<Cartridge> cartridge_;
    std::shared_ptr<DiskDrive64> disk_drive_;
    std::shared_ptr<MipsInterface> mi_;
    std::shared_ptr<IoInterface> io_;
    std::shared_ptr<SerialInterface> si_;
    std::shared_ptr<SignalProcessor> sp_;
    std::shared_ptr<DisplayProcessor> dp_;
    MemoryMap memory_map_;
    SystemBus bus_;
    Cpu cpu_;
    DeviceScheduler scheduler_;

    void configure_memory_map();
};

} // namespace jumbo64::emulation
