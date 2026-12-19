#include "n64.hpp"

namespace jumbo64::emulation {
namespace {
constexpr std::uint32_t NativeRdramBase = 0x00000000u;
constexpr std::uint32_t NativeRdramSize = 4u * 1024u * 1024u;
constexpr std::uint32_t DiskDriveExpansionBase = 0x00400000u;
}

N64::N64(bool attach_64dd)
    : rdram_(std::make_shared<Ram>(NativeRdramSize)),
      disk_drive_(attach_64dd ? std::make_shared<DiskDrive64>() : nullptr),
      bus_(memory_map_), cpu_(bus_) {
    mi_ = std::make_shared<MipsInterface>([this](bool pending) {
        cpu_.set_mi_interrupt_pending(pending);
    });
    sp_ = std::make_shared<SignalProcessor>(bus_, [this](bool asserted) {
        mi_->set_interrupt(MipsInterface::Interrupt::SignalProcessor, asserted);
    });
    dp_ = std::make_shared<DisplayProcessor>(bus_,
        [this](std::uint16_t address) { return sp_->rsp().read_dmem(address); },
        [this] { mi_->set_interrupt(MipsInterface::Interrupt::DisplayProcessor, true); });
    configure_memory_map();
}

void N64::configure_memory_map() {
    memory_map_.map_device(NativeRdramBase, NativeRdramSize, rdram_);
    memory_map_.map_device(0x04300000u, MipsInterface::RegisterSize, mi_);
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

void N64::reset() {
    rdram_->clear();
    if (disk_drive_)
        disk_drive_->reset();
    sp_->reset();
    dp_->reset();
    mi_->reset();
    scheduler_.reset();
    cpu_.reset();
    bus_.set_open_bus_value(0xFFFFFFFFu);
}

} // namespace jumbo64::emulation
