#include "n64.hpp"

#include <stdexcept>
#include <utility>

namespace jumbo64::emulation {
namespace {
constexpr std::uint32_t NativeRdramBase = 0x00000000u;
constexpr std::uint32_t NativeRdramSize = 4u * 1024u * 1024u;
constexpr std::uint32_t DiskDriveExpansionBase = 0x00400000u;
}

N64::N64(bool attach_64dd)
    : rdram_(std::make_shared<Ram>(NativeRdramSize)),
      cartridge_(std::make_shared<Cartridge>()),
      disk_drive_(attach_64dd ? std::make_shared<DiskDrive64>() : nullptr),
      bus_(memory_map_), cpu_(bus_) {
    scheduler_.set_advance_observer(this, [](void* context, DeviceScheduler::Tick elapsed) noexcept {
        auto* console = static_cast<N64*>(context);
        console->cpu_.cp0().advance_master_ticks(elapsed);
    });
    cpu_.set_clock_callback(this, [](void* context, std::uint64_t cycles) noexcept {
        auto* console = static_cast<N64*>(context);
        constexpr auto ticks_per_cycle = DeviceScheduler::CpuCycleTicks;
        const auto now = console->scheduler_.now();
        const auto max_tick = static_cast<std::uint64_t>(-1);
        if (cycles > (max_tick - now) / ticks_per_cycle) return;
        console->scheduler_.run_until(now + cycles * ticks_per_cycle);
    });
    io_ = std::make_shared<IoInterface>();
    mi_ = std::make_shared<MipsInterface>([this](bool pending) {
        cpu_.set_mi_interrupt_pending(pending);
    });
    si_ = std::make_shared<SerialInterface>(bus_, *io_, [this](bool asserted) {
        mi_->set_interrupt(MipsInterface::Interrupt::Serial, asserted);
    });
    sp_ = std::make_shared<SignalProcessor>(bus_,
        [this](bool asserted) {
            mi_->set_interrupt(MipsInterface::Interrupt::SignalProcessor, asserted);
        },
        [this](std::uint64_t rsp_cycles) {
            scheduler_.run_until(scheduler_.now() + rsp_cycles * DeviceScheduler::RcpCycleTicks);
        });
    dp_ = std::make_shared<DisplayProcessor>(bus_,
        [this](std::uint16_t address) { return sp_->rsp().read_dmem(address); },
        [this] { mi_->set_interrupt(MipsInterface::Interrupt::DisplayProcessor, true); });
    configure_memory_map();
}

void N64::configure_memory_map() {
    memory_map_.map_device(NativeRdramBase, NativeRdramSize, rdram_);
    memory_map_.map_device(Cartridge::BaseAddress, Cartridge::WindowSize, cartridge_);
    memory_map_.map_device(0x04300000u, MipsInterface::RegisterSize, mi_);
    memory_map_.map_device(0x04800000u, SerialInterface::RegisterSize, si_);
    memory_map_.map_device(0x1FC00000u, IoInterface::WindowSize, io_);
    memory_map_.map_device(0x04100000u, DisplayProcessor::RegisterSize, dp_);
    memory_map_.map_device(0x04000000u, SignalProcessor::MemorySize, sp_);
    memory_map_.map_device(0x04040000u, SignalProcessor::RegisterSize, sp_, SignalProcessor::RegisterOffset);
    memory_map_.map_device(0x04080000u, SignalProcessor::PcRegisterSize, sp_, SignalProcessor::PcRegisterOffset);
    if (disk_drive_) {
        memory_map_.map_device(DiskDriveExpansionBase,
                               static_cast<std::uint32_t>(disk_drive_->expansion_ram_size()),
                               disk_drive_);
    }
}

void N64::power_on() {
    reset();
}

void N64::load_cartridge(std::vector<std::uint8_t> image) {
    cartridge_->load(std::move(image));
}

void N64::eject_cartridge() noexcept {
    cartridge_->unload();
    cpu_.reset();
}

void N64::boot_cartridge_hle() {
    if (!cartridge_->loaded())
        throw std::logic_error("Cannot boot: no cartridge is loaded.");
    const auto& image = cartridge_->bytes();
    constexpr std::size_t BootCodeOffset = 0x1000u;
    constexpr std::size_t BootCodeSize = 0x0FC0u;
    if (image.size() < BootCodeOffset + BootCodeSize)
        throw std::runtime_error("Cartridge does not contain a complete second-stage boot image.");
    reset();
    for (std::size_t i = 0; i < BootCodeSize; ++i)
        bus_.write8(0x00000400u + static_cast<std::uint32_t>(i), image[BootCodeOffset + i]);
    cpu_.set_pc(0xFFFFFFFF80000400ull);
}

void N64::reset() {
    rdram_->clear();
    if (disk_drive_)
        disk_drive_->reset();
    sp_->reset();
    dp_->reset();
    mi_->reset();
    io_->reset();
    si_->reset();
    scheduler_.reset();
    cpu_.reset();
    bus_.set_open_bus_value(0xFFFFFFFFu);
}

} // namespace jumbo64::emulation
