#include "cpu_registers.hpp"

#include <algorithm>

namespace jumbo64::emulation {
namespace {
constexpr std::uint64_t StatusBEV = 1ull << 22;
constexpr std::uint64_t CauseBD = 1ull << 31;
constexpr std::uint64_t CauseExcCodeMask = 0x1Full << 2;
constexpr std::uint64_t EntryLoGlobal = 1ull;
constexpr std::uint64_t EntryLoValid = 2ull;
constexpr std::uint64_t EntryLoDirty = 4ull;
constexpr std::uint64_t EntryLoPfnMask = 0x3FFFFFC0ull;
}

void CpuRegisters::reset() noexcept {
    cp0_.fill(0);
    for (auto& entry : tlb_) entry = {};
    cp0_[8] = 0;
    cp0_[10] = 0;
    cp0_[12] = StatusBEV;
    cp0_[15] = 0x00000B22u; // PRId: retail N64 VR4300 revision 2.2.
    cp0_[16] = 0x7006E463u; // Config: 1:1.5 clock, big-endian, K0=3.
    cp0_[1] = 31;
    random_ = 31;
    count_phase_ = false;
    exception_in_delay_slot_ = false;
}

void CpuRegisters::tick() noexcept {
    // R4300 Count is clocked at half the CPU clock. Keep Random on its
    // independent per-cycle countdown.
    count_phase_ = !count_phase_;
    if (!count_phase_) {
        cp0_[9] = static_cast<std::uint32_t>(cp0_[9] + 1u);
        if (cp0_[9] == static_cast<std::uint32_t>(cp0_[11]))
            cp0_[13] |= 1ull << 15;
    }
    const auto wired = static_cast<std::uint32_t>(cp0_[6] & 31u);
    random_ = random_ <= wired ? 31u : random_ - 1u;
}

std::uint64_t CpuRegisters::read(std::uint8_t index) const noexcept {
    if (index == 1) return random_;
    if (index == 26 || index == 27 || index == 29) return 0; // R4300 PErr, CacheErr and TagHi read as zero.
    return index < cp0_.size() ? cp0_[index] : 0;
}

void CpuRegisters::write(std::uint8_t index, std::uint64_t value) noexcept {
    if (index >= cp0_.size()) return;
    switch (index) {
    case 1: case 8: case 15: case 17: case 18: case 19: case 26: case 27: case 29:
        return;
    case 0: cp0_[0] = value & 0x1Full; break;
    case 6: cp0_[6] = value & 31u; random_ = 31; break;
    case 9: // Count
        cp0_[9] = static_cast<std::uint32_t>(value);
        count_phase_ = false;
        break;
    case 10: // EntryHi
        cp0_[10] = (value & 0xFFFFFFFFFFFFE000ull) | (value & 0xFFull);
        break;
    case 11: // Compare also clears timer interrupt pending
        cp0_[11] = static_cast<std::uint32_t>(value);
        cp0_[13] &= ~(1ull << 15);
        break;
    case 12: // Status
        cp0_[12] = value;
        break;
    case 16: { // Config: only EP, BE, CU and K0 are software-writable.
        constexpr std::uint64_t Writable = 0x0F00800Full;
        cp0_[16] = (cp0_[16] & ~Writable) | (value & Writable);
        break;
    }
    case 13: // Cause: software interrupt pending bits are writable
        cp0_[13] = (cp0_[13] & ~0x300ull) | (value & 0x300ull);
        break;
    case 14: cp0_[14] = value; break;
    case 28: cp0_[28] = static_cast<std::uint32_t>(value) & 0x0FFFFFC0u; break; // TagLo
    case 5: cp0_[5] = value & 0x01FFE000ull; break;
    case 2: case 3: cp0_[index] = (value & EntryLoPfnMask) | (value & 7ull); break;
    case 4: // Context: PTEBase is writable; BadVPN2 is hardware-owned.
        cp0_[4] = (value & 0xFF800000ull) | (cp0_[4] & 0x007FFFF0ull);
        break;
    case 7: cp0_[7] = value; break;
    default: cp0_[index] = value; break;
    }
}

void CpuRegisters::set_mi_interrupt_pending(bool pending) noexcept {
    constexpr std::uint64_t MiInterruptPending = 1ull << 10; // Cause.IP2
    if (pending) cp0_[13] |= MiInterruptPending;
    else cp0_[13] &= ~MiInterruptPending;
}

void CpuRegisters::set_lladdr(std::uint32_t physical_address) noexcept {
    cp0_[17] = physical_address & ~0xFu;
}

void CpuRegisters::set_bad_vaddr(std::uint64_t value) noexcept {
    cp0_[8] = value;
    cp0_[4] = (cp0_[4] & ~0x007FFFF0ull) | ((value >> 9) & 0x007FFFF0ull);
    cp0_[10] = (cp0_[10] & 0xFFull) | (value & 0xFFFFFFFFFFFFE000ull);
}

CpuRegisters::Result CpuRegisters::translate(std::uint64_t address, Access access) const noexcept {
    // The R4300 implements 32-bit compatibility segments sign-extended into
    // 64-bit GPRs. kseg0/kseg1 bypass the TLB; kuseg/ksseg/kseg3 use it.
    const auto upper = address >> 32;
    const auto low = static_cast<std::uint32_t>(address);
    const bool sign_extended_32 = upper == 0 || upper == 0xFFFFFFFFull;
    if (sign_extended_32) {
        const auto segment = low >> 29;
        // User mode can access only kuseg. Supervisor mode can also access
        // ksseg/kseg2, while kseg0/kseg1/kseg3 remain kernel-only.
        // EXL/ERL force kernel privilege regardless of the saved KSU bits;
        // otherwise an exception from user mode could not fetch its handler.
        const bool exception_level = (cp0_[12] & ((1ull << 1) | (1ull << 2))) != 0;
        const auto ksu = exception_level ? 0u : static_cast<unsigned>((cp0_[12] >> 3) & 3u);
        if (ksu == 3u)
            return {Translation::AddressError, 0}; // Reserved KSU encoding.
        if (ksu == 2u && segment >= 4u)
            return {Translation::AddressError, 0}; // User mode.
        if (ksu == 1u && (segment == 4u || segment == 5u || segment == 7u))
            return {Translation::AddressError, 0}; // Supervisor mode.
        if (segment == 4u)
            return {Translation::Success, low & 0x1FFFFFFFu, (cp0_[16] & 7u) != 2u};
        if (segment == 5u)
            return {Translation::Success, low & 0x1FFFFFFFu, false};
    } else {
        return {Translation::AddressError, 0};
    }

    const auto asid_value = asid();
    for (const auto& entry : tlb_) {
        const auto mask = (entry.page_mask & 0x01FFE000ull) | 0x1FFFull;
        const auto vpn_mask = ~mask;
        if ((address & vpn_mask) != (entry.entry_hi & vpn_mask)) continue;
        if ((entry.entry_hi & 0xFFull) != asid_value &&
            ((entry.entry_lo0 & EntryLoGlobal) == 0 || (entry.entry_lo1 & EntryLoGlobal) == 0)) continue;

        const auto page_size = ((mask + 1u) >> 1);
        const auto odd = (address & page_size) != 0;
        const auto lo = odd ? entry.entry_lo1 : entry.entry_lo0;
        if ((lo & EntryLoValid) == 0) return {Translation::Invalid, 0};
        if (access == Access::Write && (lo & EntryLoDirty) == 0)
            return {Translation::Modified, 0};
        const auto offset_mask = page_size - 1u;
        auto pfn = (lo & EntryLoPfnMask) >> 6;
        pfn &= ~((page_size >> 12) - 1u);
        const auto physical = static_cast<std::uint32_t>((pfn << 12) | (address & offset_mask));
        const auto cache_attribute = static_cast<std::uint8_t>((lo >> 3) & 7u);
        return {Translation::Success, physical, cache_attribute != 2u};
    }
    return {Translation::Miss, 0};
}

void CpuRegisters::enter_exception(std::uint8_t code, std::uint64_t fault_pc,
                                   bool in_delay_slot, std::uint64_t bad_vaddr,
                                   std::uint8_t coprocessor) noexcept {
    if (!exception_level()) {
        cp0_[14] = in_delay_slot ? fault_pc - 4u : fault_pc;
        if (in_delay_slot) cp0_[13] |= CauseBD;
        else cp0_[13] &= ~CauseBD;
    }
    constexpr std::uint64_t CauseCeMask = 3ull << 28;
    cp0_[13] = (cp0_[13] & ~(CauseExcCodeMask | CauseCeMask)) |
               ((static_cast<std::uint64_t>(code) & 0x1Fu) << 2) |
               (code == 11u ? ((static_cast<std::uint64_t>(coprocessor) & 3u) << 28) : 0ull);
    cp0_[12] |= 2u;
    if (code >= 1u && code <= 5u) set_bad_vaddr(bad_vaddr);
    exception_in_delay_slot_ = in_delay_slot;
}

void CpuRegisters::write_tlb(std::size_t index) noexcept {
    if (index >= tlb_.size()) return;
    tlb_[index] = {cp0_[5], cp0_[10], cp0_[2], cp0_[3]};
}

void CpuRegisters::tlb_read() noexcept {
    const auto index = static_cast<std::size_t>(cp0_[0] & 31u);
    cp0_[5] = tlb_[index].page_mask;
    cp0_[10] = tlb_[index].entry_hi;
    cp0_[2] = tlb_[index].entry_lo0;
    cp0_[3] = tlb_[index].entry_lo1;
}

void CpuRegisters::tlb_write_indexed() noexcept { write_tlb(static_cast<std::size_t>(cp0_[0] & 31u)); }
void CpuRegisters::tlb_write_random() noexcept { write_tlb(random_); }

void CpuRegisters::tlb_probe() noexcept {
    cp0_[0] = 0x80000000u;
    for (std::size_t i = 0; i < tlb_.size(); ++i) {
        const auto& entry = tlb_[i];
        const auto mask = (entry.page_mask & 0x01FFE000ull) | 0x1FFFull;
        const auto vpn_mask = ~mask;
        if ((cp0_[10] & vpn_mask) == (entry.entry_hi & vpn_mask) &&
            ((cp0_[10] & 0xFFull) == (entry.entry_hi & 0xFFull) ||
             ((entry.entry_lo0 & EntryLoGlobal) != 0 && (entry.entry_lo1 & EntryLoGlobal) != 0))) {
            cp0_[0] = i;
            break;
        }
    }
}

} // namespace jumbo64::emulation
