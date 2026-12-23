#include "signal_processor.hpp"

#include "../mi.hpp"

#include <algorithm>
#include <utility>

namespace jumbo64::emulation {
namespace {
constexpr std::uint32_t StatusHalt = 1u << 0;
constexpr std::uint32_t StatusBroke = 1u << 1;
constexpr std::uint32_t StatusDmaBusy = 1u << 2;
constexpr std::uint32_t StatusSingleStep = 1u << 5;
constexpr std::uint32_t StatusInterruptOnBreak = 1u << 6;
constexpr std::uint32_t StatusSignalShift = 7;
}

SignalProcessor::SignalProcessor(SystemBus& bus, InterruptCallback callback,
                                 CycleCallback cycle_callback)
    : bus_(bus), interrupt_callback_(std::move(callback)),
      cycle_callback_(std::move(cycle_callback)) {
    rsp_.set_cop0_callbacks(
        [this](std::uint8_t index) {
            const auto value = read_register(index);
            if (index == 7u) semaphore_ = 1;
            return value;
        },
        [this](std::uint8_t index, std::uint32_t value) { write_register(index, value); });
    rsp_.set_break_callback([this] { on_rsp_break(); });
    reset();
}

std::uint32_t SignalProcessor::run_rsp(std::uint32_t instruction_budget) {
    if (rsp_.halted() || instruction_budget == 0) return 0;
    const bool single_step = (status_ & StatusSingleStep) != 0;
    const auto budget = single_step ? std::min<std::uint32_t>(instruction_budget, 1u)
                                    : instruction_budget;
    std::uint32_t executed = 0;
    while (executed < budget && !rsp_.halted()) {
        const auto before = rsp_.cycle_count();
        (void)rsp_.step();
        const auto elapsed = rsp_.cycle_count() - before;
        if (cycle_callback_ && elapsed != 0) cycle_callback_(elapsed);
        ++executed;
    }
    if (single_step && !rsp_.halted()) {
        rsp_.set_halted(true);
        status_ |= StatusHalt;
    }
    return executed;
}

void SignalProcessor::reset() noexcept {
    rsp_.reset();
    sp_mem_addr_ = dram_addr_ = read_length_ = write_length_ = 0;
    status_ = StatusHalt;
    semaphore_ = 0;
    dma_busy_ = false;
    update_interrupt();
}

std::uint8_t SignalProcessor::read8(std::uint32_t offset) {
    if (offset < MemorySize) {
        if (offset < 0x1000u) return rsp_.read_dmem(static_cast<std::uint16_t>(offset));
        return rsp_.read_imem(static_cast<std::uint16_t>(offset - 0x1000u));
    }
    if (offset >= PcRegisterOffset && offset < PcRegisterOffset + PcRegisterSize) {
        const auto shift = (3u - (offset - PcRegisterOffset)) * 8u;
        return static_cast<std::uint8_t>(rsp_.pc() >> shift);
    }
    if (offset < RegisterOffset || offset >= RegisterOffset + RegisterSize) return 0xFF;
    const auto reg_offset = offset - RegisterOffset;
    const auto index = static_cast<std::uint8_t>(reg_offset >> 2);
    const auto lane = reg_offset & 3u;
    const auto value = read_register(index);
    const auto result = static_cast<std::uint8_t>(value >> ((3u - lane) * 8u));
    if (index == 7u && lane == 3u) semaphore_ = 1;
    return result;
}

void SignalProcessor::write8(std::uint32_t offset, std::uint8_t value) {
    if (offset < MemorySize) {
        if (offset < 0x1000u) rsp_.write_dmem(static_cast<std::uint16_t>(offset), value);
        else rsp_.write_imem(static_cast<std::uint16_t>(offset - 0x1000u), value);
        return;
    }
    if (offset >= PcRegisterOffset && offset < PcRegisterOffset + PcRegisterSize) {
        const auto reg_offset = offset - PcRegisterOffset;
        const auto shift = (3u - reg_offset) * 8u;
        const auto current = static_cast<std::uint32_t>(rsp_.pc());
        const auto merged = (current & ~(0xFFu << shift)) | (static_cast<std::uint32_t>(value) << shift);
        rsp_.set_pc(static_cast<std::uint16_t>(merged));
        return;
    }
    if (offset < RegisterOffset || offset >= RegisterOffset + RegisterSize) return;
    const auto reg_offset = offset - RegisterOffset;
    const auto index = static_cast<std::uint8_t>(reg_offset >> 2);
    const auto lane = reg_offset & 3u;
    const auto shift = (3u - lane) * 8u;
    const auto mask = 0xFFu << shift;
    if (index == 4u) {
        write_status_commands(static_cast<std::uint32_t>(value) << shift);
        return;
    }
    if (index == 7u) {
        semaphore_ = 0;
        return;
    }
    auto current = read_register(index);
    current = (current & ~mask) | (static_cast<std::uint32_t>(value) << shift);
    switch (index) {
    case 0: sp_mem_addr_ = current & 0x1FF8u; break;
    case 1: dram_addr_ = current & 0x00FFFFF8u; break;
    case 2: read_length_ = current; break;
    case 3: write_length_ = current; break;
    default: break;
    }
    if (lane == 3u && index == 2u) transfer_dma(true, read_length_);
    if (lane == 3u && index == 3u) transfer_dma(false, write_length_);
}

std::uint32_t SignalProcessor::read_register(std::uint8_t index) {
    switch (index) {
    case 0: return sp_mem_addr_;
    case 1: return dram_addr_;
    case 2: return read_length_;
    case 3: return write_length_;
    case 4: return status_;
    case 5: return 0; // DMA_FULL is clear once synchronous DMA has completed.
    case 6: return dma_busy_ ? 1u : 0u;
    case 7: return semaphore_;
    default: return 0;
    }
}

void SignalProcessor::write_register(std::uint8_t index, std::uint32_t value) {
    switch (index) {
    case 0: sp_mem_addr_ = value & 0x1FF8u; break;
    case 1: dram_addr_ = value & 0x00FFFFF8u; break;
    case 2: read_length_ = value; transfer_dma(true, value); break;
    case 3: write_length_ = value; transfer_dma(false, value); break;
    case 4: write_status_commands(value); break;
    case 7: semaphore_ = 0; break;
    default: break;
    }
}

void SignalProcessor::write_status_commands(std::uint32_t commands) {
    if (commands & (1u << 0)) { status_ &= ~StatusHalt; rsp_.set_halted(false); }
    if (commands & (1u << 1)) { status_ |= StatusHalt; rsp_.set_halted(true); }
    if (commands & (1u << 2)) { status_ &= ~StatusBroke; rsp_.clear_broke(); }
    if (commands & (1u << 3)) update_interrupt(false);
    if (commands & (1u << 4)) update_interrupt(true);
    if (commands & (1u << 5)) status_ &= ~StatusSingleStep;
    if (commands & (1u << 6)) status_ |= StatusSingleStep;
    if (commands & (1u << 7)) status_ &= ~StatusInterruptOnBreak;
    if (commands & (1u << 8)) status_ |= StatusInterruptOnBreak;
    for (unsigned i = 0; i < 8; ++i) {
        if (commands & (1u << (9u + i))) status_ &= ~(1u << (StatusSignalShift + i));
        if (commands & (1u << (17u + i))) status_ |= 1u << (StatusSignalShift + i);
    }
}

void SignalProcessor::transfer_dma(bool dram_to_sp, std::uint32_t length_register) {
    const std::uint32_t length = (length_register & 0x0FF8u) + 8u;
    const std::uint32_t count = ((length_register >> 12) & 0xFFu) + 1u;
    const std::uint32_t skip = (length_register >> 20) & 0x0FFFu;
    auto sp_address = sp_mem_addr_;
    auto dram_address = dram_addr_;
    dma_busy_ = true;
    status_ |= StatusDmaBusy;
    for (std::uint32_t row = 0; row < count; ++row) {
        for (std::uint32_t i = 0; i < length; ++i) {
            const auto local = static_cast<std::uint16_t>((sp_address + i) & 0x1FFFu);
            const auto physical = (dram_address + i) & 0x00FFFFFFu;
            if (dram_to_sp) {
                const auto byte = bus_.read8(physical);
                if (local < 0x1000u) rsp_.write_dmem(local, byte);
                else rsp_.write_imem(static_cast<std::uint16_t>(local - 0x1000u), byte);
            } else {
                const auto byte = local < 0x1000u
                    ? rsp_.read_dmem(local)
                    : rsp_.read_imem(static_cast<std::uint16_t>(local - 0x1000u));
                bus_.write8(physical, byte);
            }
        }
        sp_address = (sp_address + length) & 0x1FFFu;
        dram_address = (dram_address + length + skip) & 0x00FFFFFFu;
    }
    sp_mem_addr_ = sp_address;
    dram_addr_ = dram_address;
    dma_busy_ = false;
    status_ &= ~StatusDmaBusy;
}

void SignalProcessor::on_rsp_break() {
    status_ |= StatusHalt | StatusBroke;
    rsp_.set_halted(true);
    if (status_ & StatusInterruptOnBreak) update_interrupt(true);
}
void SignalProcessor::update_interrupt(bool asserted) {
    if (interrupt_callback_) interrupt_callback_(asserted);
}

} // namespace jumbo64::emulation
