#include "serial_interface.hpp"

#include <utility>

namespace jumbo64::emulation {
namespace {
constexpr std::uint32_t DramAddressOffset = 0x00;
constexpr std::uint32_t PifReadOffset = 0x04;
constexpr std::uint32_t PifWriteOffset = 0x10;
constexpr std::uint32_t StatusOffset = 0x18;
constexpr std::uint32_t PhysicalAddressMask = 0x1FFFFFFFu;
}

SerialInterface::SerialInterface(SystemBus& bus, IoInterface& pif, InterruptCallback interrupt)
    : bus_(bus), pif_(pif), interrupt_callback_(std::move(interrupt)) {
    reset();
}

void SerialInterface::reset() noexcept {
    dram_address_ = 0;
    pif_read_address_ = PifRamAddress;
    pif_write_address_ = PifRamAddress;
    status_ = 0;
    set_interrupt(false);
}

std::uint32_t SerialInterface::read_register(std::uint8_t index) const noexcept {
    switch (index) {
    case 0: return dram_address_;
    case 1: return pif_read_address_;
    case 4: return pif_write_address_;
    case 6: return status_;
    default: return 0;
    }
}

std::uint8_t SerialInterface::read8(std::uint32_t offset) {
    if (offset >= RegisterSize) return 0xFF;
    const auto index = static_cast<std::uint8_t>(offset >> 2);
    const auto lane = offset & 3u;
    const auto shift = (3u - lane) * 8u;
    return static_cast<std::uint8_t>(read_register(index) >> shift);
}

void SerialInterface::write8(std::uint32_t offset, std::uint8_t value) {
    if (offset >= RegisterSize) return;
    const auto index = static_cast<std::uint8_t>(offset >> 2);
    const auto lane = offset & 3u;
    const auto shift = (3u - lane) * 8u;
    if (index == 6u) {
        // SI_STATUS uses write-one-to-clear bits. Process the addressed byte
        // directly so stale bits from an earlier partial write cannot linger.
        write_register(index, static_cast<std::uint32_t>(value) << shift);
        return;
    }
    const auto mask = 0xFFu << shift;
    auto merged = read_register(index);
    merged = (merged & ~mask) | (static_cast<std::uint32_t>(value) << shift);
    switch (index) {
    case 0:
        dram_address_ = merged & 0x00FFFFF8u;
        break;
    case 1:
        pif_read_address_ = merged & PhysicalAddressMask;
        if (lane == 3u) transfer(true, pif_read_address_);
        break;
    case 4:
        pif_write_address_ = merged & PhysicalAddressMask;
        if (lane == 3u) transfer(false, pif_write_address_);
        break;
    default:
        if (lane == 3u) write_register(index, merged);
        break;
    }
}

void SerialInterface::write_register(std::uint8_t index, std::uint32_t value) {
    switch (index) {
    case 6:
        if ((value & StatusDmaError) != 0) status_ &= ~StatusDmaError;
        if ((value & StatusInterrupt) != 0) {
            status_ &= ~StatusInterrupt;
            set_interrupt(false);
        }
        break;
    default:
        break;
    }
}

void SerialInterface::transfer(bool pif_to_rdram, std::uint32_t pif_address) {
    status_ |= StatusDmaBusy;
    if (pif_to_rdram) status_ |= StatusReadBusy;
    else status_ &= ~StatusReadBusy;

    const auto normalized_pif = pif_address & PhysicalAddressMask;
    const bool valid_pif = normalized_pif == PifRamAddress;
    bool valid_dram = dram_address_ <= 0x00FFFFFFu - (PifRamSize - 1u);
    if (valid_dram) {
        for (std::uint32_t i = 0; i < PifRamSize; ++i) {
            if (!bus_.is_mapped(dram_address_ + i)) {
                valid_dram = false;
                break;
            }
        }
    }

    if (!valid_pif || !valid_dram) {
        status_ |= StatusDmaError;
    } else if (pif_to_rdram) {
        for (std::uint32_t i = 0; i < PifRamSize; ++i)
            bus_.write8(dram_address_ + i, pif_.read8(IoInterface::RamOffset + i));
    } else {
        for (std::uint32_t i = 0; i < PifRamSize; ++i)
            pif_.write8(IoInterface::RamOffset + i, bus_.read8(dram_address_ + i));
    }

    status_ &= ~(StatusDmaBusy | StatusReadBusy);
    status_ |= StatusInterrupt;
    set_interrupt(true);
}

void SerialInterface::set_interrupt(bool asserted) {
    if (interrupt_callback_) interrupt_callback_(asserted);
}

} // namespace jumbo64::emulation
