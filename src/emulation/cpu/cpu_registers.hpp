#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace jumbo64::emulation {

class CpuRegisters {
public:
    enum class Access : std::uint8_t { Read, Write, Fetch };
    enum class Translation : std::uint8_t { Success, Miss, Invalid, Modified, AddressError };

    struct Result {
        Translation status{Translation::Success};
        std::uint32_t physical_address{0};
        bool cacheable{true};
        bool extended_address{false};
    };

    static constexpr std::size_t TlbEntryCount = 32;

    void reset() noexcept;
    void tick() noexcept;
    void advance_master_ticks(std::uint64_t ticks) noexcept;
    [[nodiscard]] bool data_is_little_endian() const noexcept;
    [[nodiscard]] bool is_64bit_addressing_enabled() const noexcept;
    [[nodiscard]] bool reverse_endian_active() const noexcept;
    [[nodiscard]] bool instruction_is_little_endian() const noexcept { return (cp0_[16] & (1ull << 15)) == 0; }
    [[nodiscard]] std::uint64_t read(std::uint8_t index) const noexcept;
    void write(std::uint8_t index, std::uint64_t value) noexcept;
    [[nodiscard]] Result translate(std::uint64_t virtual_address, Access access) const noexcept;

    [[nodiscard]] std::uint64_t status() const noexcept { return cp0_[12]; }
    [[nodiscard]] std::uint64_t cause() const noexcept { return cp0_[13]; }
    [[nodiscard]] std::uint64_t epc() const noexcept { return cp0_[14]; }
    [[nodiscard]] std::uint8_t asid() const noexcept { return static_cast<std::uint8_t>(cp0_[10]); }

    void set_bad_vaddr(std::uint64_t value) noexcept;
    void set_mi_interrupt_pending(bool pending) noexcept;
    void set_lladdr(std::uint32_t physical_address) noexcept;
    void enter_exception(std::uint8_t exception_code, std::uint64_t fault_pc,
                         bool in_delay_slot, std::uint64_t bad_vaddr = 0,
                         std::uint8_t coprocessor = 0) noexcept;
    [[nodiscard]] bool exception_level() const noexcept { return (cp0_[12] & 2u) != 0; }
    [[nodiscard]] bool interrupts_enabled() const noexcept {
        return (cp0_[12] & 1u) != 0 && (cp0_[12] & 6u) == 0;
    }
    [[nodiscard]] bool exception_in_delay_slot() const noexcept { return exception_in_delay_slot_; }

    void tlb_read() noexcept;
    void tlb_write_indexed() noexcept;
    void tlb_write_random() noexcept;
    void tlb_probe() noexcept;
    [[nodiscard]] std::uint32_t random_index() const noexcept { return random_; }

private:
    struct TlbEntry {
        std::uint64_t page_mask{0};
        std::uint64_t entry_hi{0};
        std::uint64_t entry_lo0{0};
        std::uint64_t entry_lo1{0};
    };

    std::array<std::uint64_t, 32> cp0_{};
    std::array<TlbEntry, TlbEntryCount> tlb_{};
    std::uint32_t random_{31};
    std::uint8_t count_master_phase_{0};
    std::uint8_t random_master_phase_{0};
    bool exception_in_delay_slot_{false};

    void write_tlb(std::size_t index) noexcept;
};

} // namespace jumbo64::emulation
