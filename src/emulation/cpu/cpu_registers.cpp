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
    count_master_phase_ = 0;
    random_master_phase_ = 0;
    exception_in_delay_slot_ = false;
}

void CpuRegisters::tick() noexcept {
    // Legacy helper: one PClock cycle equals two shared master ticks.
    advance_master_ticks(2);
}

void CpuRegisters::advance_master_ticks(std::uint64_t ticks) noexcept {
    // Count is clocked at PClock/2: one increment per four master ticks.
    const auto count_total = static_cast<std::uint64_t>(count_master_phase_) + ticks;
    const auto increments = count_total / 4u;
    count_master_phase_ = static_cast<std::uint8_t>(count_total % 4u);
    if (increments != 0) {
        const auto old_count = static_cast<std::uint32_t>(cp0_[9]);
        cp0_[9] = static_cast<std::uint32_t>(old_count + increments);
        const auto distance = static_cast<std::uint32_t>(cp0_[11]) - old_count;
        const auto until_compare = distance == 0 ? (1ull << 32) : distance;
        if (increments >= until_compare) cp0_[13] |= 1ull << 15;
    }
    // Random advances once per PClock cycle.
    const auto random_total = static_cast<std::uint64_t>(random_master_phase_) + ticks;
    const auto cycles = random_total / 2u;
    random_master_phase_ = static_cast<std::uint8_t>(random_total % 2u);
    const auto wired = static_cast<std::uint32_t>(cp0_[6] & 31u);
    const auto period = static_cast<std::uint64_t>(32u - wired);
    const auto position = random_ > wired ? (31u - random_) : (period - 1u);
    random_ = static_cast<std::uint32_t>(31u - ((position + (cycles % period)) % period));
}

bool CpuRegisters::reverse_endian_active() const noexcept {
    return (cp0_[12] & (1ull << 25)) != 0 &&
        (cp0_[12] & ((1ull << 1) | (1ull << 2))) == 0 &&
        ((cp0_[12] >> 3) & 3u) == 2u;
}

bool CpuRegisters::data_is_little_endian() const noexcept {
    const bool native_little = (cp0_[16] & (1ull << 15)) == 0;
    return native_little != reverse_endian_active();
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
        count_master_phase_ = 0;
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
    case 2: case 3: cp0_[index] = (value & EntryLoPfnMask) | (value & 0x3Full); break; // PFN + CCA + D/V/G.
    case 4: // Context: 64-bit PTEBase is writable; BadVPN2 is hardware-owned.
        cp0_[4] = (value & 0xFFFFFFFFFF800000ull) | (cp0_[4] & 0x007FFFF0ull);
        break;
    case 20: // XContext: PTEBase writable; R and BadVPN2 are hardware-owned.
        cp0_[20] = (value & 0xFFFFFFFE00000000ull) | (cp0_[20] & 0x00000001FFFFFFF0ull);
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
    cp0_[20] = (cp0_[20] & 0xFFFFFFFE00000000ull) |
               ((value >> 31) & 0x180000000ull) |
               ((value >> 9) & 0x7FFFFFF0ull);
}

bool CpuRegisters::is_64bit_addressing_enabled() const noexcept {
    constexpr std::uint64_t EXL = 1ull << 1, ERL = 1ull << 2;
    constexpr std::uint64_t UX = 1ull << 5, SX = 1ull << 6, KX = 1ull << 7;
    const auto status = cp0_[12];
    if ((status & (EXL | ERL)) != 0)
        return (status & KX) != 0;
    switch ((status >> 3) & 3u) {
    case 0: return (status & KX) != 0;
    case 1: return (status & SX) != 0;
    case 2: return (status & UX) != 0;
    default: return false;
    }
}

CpuRegisters::Result CpuRegisters::translate(std::uint64_t address, Access access) const noexcept {
    constexpr std::uint64_t EXL = 1ull << 1, ERL = 1ull << 2;
    constexpr std::uint64_t UX = 1ull << 5, SX = 1ull << 6, KX = 1ull << 7;
    const auto status = cp0_[12];
    const bool exception_level = (status & (EXL | ERL)) != 0;
    const auto ksu = exception_level ? 0u : static_cast<unsigned>((status >> 3) & 3u);
    if (ksu == 3u) return {Translation::AddressError, 0};
    const bool user = ksu == 2u, supervisor = ksu == 1u, kernel = ksu == 0u;
    const bool ux = (status & UX) != 0, sx = (status & SX) != 0, kx = (status & KX) != 0;
    const bool mode64 = exception_level ? kx : (user ? ux : supervisor ? sx : kx);

    auto translate_tlb = [&](bool extended) -> Result {
        const auto current_asid = asid();
        for (const auto& entry : tlb_) {
            const auto mask = (entry.page_mask & 0x01FFE000ull) | 0x1FFFull;
            const auto vpn_mask = ~mask;
            if ((address & vpn_mask) != (entry.entry_hi & vpn_mask)) continue;
            if ((entry.entry_hi & 0xFFull) != current_asid &&
                ((entry.entry_lo0 & EntryLoGlobal) == 0 || (entry.entry_lo1 & EntryLoGlobal) == 0)) continue;
            const auto page_size = (mask + 1u) >> 1;
            const bool odd = (address & page_size) != 0;
            const auto lo = odd ? entry.entry_lo1 : entry.entry_lo0;
            if ((lo & EntryLoValid) == 0) return {Translation::Invalid, 0, true, extended};
            if (access == Access::Write && (lo & EntryLoDirty) == 0)
                return {Translation::Modified, 0, true, extended};
            const auto offset_mask = page_size - 1u;
            auto pfn = (lo & EntryLoPfnMask) >> 6;
            pfn &= ~((page_size >> 12) - 1u);
            const auto physical64 = (pfn << 12) | (address & offset_mask);
            if (physical64 > 0xFFFFFFFFull)
                return {Translation::AddressError, 0, true, extended};
            const auto cca = static_cast<std::uint8_t>((lo >> 3) & 7u);
            return {Translation::Success, static_cast<std::uint32_t>(physical64), cca != 2u, extended};
        }
        return {Translation::Miss, 0, true, extended};
    };

    // In a 64-bit mode, the entire region-00 1-TiB segment is extended
    // addressing, including low addresses that would be 32-bit useg aliases.
    if (mode64 && (address >> 40) == 0)
        return translate_tlb(true);

    // 32-bit addresses are signed 32-bit virtual addresses: bit 31 must be
    // sign-extended through bits 63:32. This retains the canonical KSEG0/1,
    // KSSEG and KSEG3 aliases while rejecting zero-extended high segments.
    const auto upper = address >> 32;
    const auto low = static_cast<std::uint32_t>(address);
    const bool canonical32 =
        (upper == 0 && (low & 0x80000000u) == 0) ||
        (upper == 0xFFFFFFFFull && (low & 0x80000000u) != 0);
    if (canonical32) {
        const auto segment = low >> 29;
        if (user && segment >= 4u) return {Translation::AddressError, 0};
        if (supervisor && (segment == 4u || segment == 5u || segment == 7u))
            return {Translation::AddressError, 0};
        if (segment == 4u && kernel)
            return {Translation::Success, low & 0x1FFFFFFFu, (cp0_[16] & 7u) != 2u};
        if (segment == 5u && kernel)
            return {Translation::Success, low & 0x1FFFFFFFu, false};
        if (segment == 6u && user) return {Translation::AddressError, 0};
        if (segment == 7u && !kernel) return {Translation::AddressError, 0};
        if (segment < 4u || segment == 6u || segment == 7u)
            return translate_tlb(false);
        return {Translation::AddressError, 0};
    }

    if (!mode64) return {Translation::AddressError, 0};

    // The region-00 1-TiB user/supervisor/kernel space is selected by UX, SX
    // or KX according to the current privilege mode.
    if ((address >> 40) == 0)
        return translate_tlb(true);

    // Region 01 is the 1-TiB supervisor space (or kernel's xksseg).
    if ((address & 0xFFFFFF0000000000ull) == 0x4000000000000000ull) {
        if (user || (supervisor && !sx) || (kernel && !kx))
            return {Translation::AddressError, 0};
        return translate_tlb(true);
    }

    // Region 10 is xkphys: CCA[61:59], reserved bits[58:32], PA[31:0].
    if ((address >> 62) == 2u) {
        if (!kernel || !kx || (address & 0x07FFFFFF00000000ull) != 0)
            return {Translation::AddressError, 0};
        const auto cca = static_cast<std::uint8_t>((address >> 59) & 7u);
        return {Translation::Success, static_cast<std::uint32_t>(address),
                cca != 2u, true};
    }

    // Region 11 xkseg ends at C00000FF7FFFFFFF; the upper 2 GiB are
    // reserved. Sign-extended 32-bit compatibility segments were handled above.
    if ((address & 0xFFFFFF0000000000ull) == 0xC000000000000000ull) {
        const auto offset = address & 0x000000FFFFFFFFFFull;
        if (!kernel || !kx || offset > 0x000000FF7FFFFFFFull)
            return {Translation::AddressError, 0};
        return translate_tlb(true);
    }
    return {Translation::AddressError, 0};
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
