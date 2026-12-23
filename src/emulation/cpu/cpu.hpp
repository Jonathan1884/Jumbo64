#pragma once

#include "cpu_cache.hpp"
#include "cpu_fpu.hpp"
#include "cpu_call_stack.hpp"
#include "cpu_registers.hpp"
#include "memory/system_bus.hpp"

#include <array>
#include <cstdint>

namespace jumbo64::emulation {

class Cpu {
public:
    enum class Exception : std::uint8_t {
        None, AddressErrorLoad, AddressErrorStore, ReservedInstruction, Trap,
        ArithmeticOverflow, SystemCall, Breakpoint, TlbLoad, TlbStore,
        TlbModified, AddressErrorFetch, CoprocessorUnusable, Interrupt, FloatingPoint
    };

    using ClockCallback = void (*)(void*, std::uint64_t) noexcept;
    explicit Cpu(SystemBus& bus) noexcept;
    void set_clock_callback(void* context, ClockCallback callback) noexcept { clock_context_ = context; clock_callback_ = callback; }
    ~Cpu();
    Cpu(const Cpu&) = delete;
    Cpu& operator=(const Cpu&) = delete;
    void reset() noexcept;
    [[nodiscard]] bool step();

    [[nodiscard]] std::uint64_t reg(std::uint32_t index) const noexcept;
    void set_reg(std::uint32_t index, std::uint64_t value) noexcept;
    [[nodiscard]] std::uint64_t hi() const noexcept { return hi_; }
    [[nodiscard]] std::uint64_t lo() const noexcept { return lo_; }
    [[nodiscard]] std::uint64_t pc() const noexcept { return pc_; }
    void set_pc(std::uint64_t value) noexcept;
    [[nodiscard]] Exception exception() const noexcept { return exception_; }
    [[nodiscard]] std::uint64_t fault_pc() const noexcept { return fault_pc_; }
    [[nodiscard]] std::uint64_t bad_vaddr() const noexcept { return bad_vaddr_; }
    [[nodiscard]] bool halted() const noexcept { return halted_; }
    [[nodiscard]] CpuRegisters& cp0() noexcept { return cp0_; }
    [[nodiscard]] const CpuRegisters& cp0() const noexcept { return cp0_; }
    [[nodiscard]] CpuCache& caches() noexcept { return cache_; }
    [[nodiscard]] CpuFpu& fpu() noexcept { return fpu_; }
    [[nodiscard]] const CpuFpu& fpu() const noexcept { return fpu_; }
    [[nodiscard]] const CpuCache& caches() const noexcept { return cache_; }
    [[nodiscard]] CpuCallStack& call_stack() noexcept { return call_stack_; }
    [[nodiscard]] const CpuCallStack& call_stack() const noexcept { return call_stack_; }
    void clear_exception() noexcept;
    void set_mi_interrupt_pending(bool pending) noexcept { cp0_.set_mi_interrupt_pending(pending); }

private:
    SystemBus& bus_;
    CpuCache cache_;
    CpuRegisters cp0_;
    CpuFpu fpu_;
    CpuCallStack call_stack_;
    std::array<std::uint64_t, 32> gpr_{};
    std::uint64_t hi_{0}, lo_{0};
    std::uint64_t pc_{0xFFFFFFFFBFC00000ull};
    std::uint64_t next_pc_{0xFFFFFFFFBFC00004ull};
    Exception exception_{Exception::None};
    std::uint64_t fault_pc_{0}, current_instruction_pc_{0}, bad_vaddr_{0};
    bool halted_{false};
    bool current_delay_slot_{false};
    bool next_is_delay_slot_{false};
    bool reservation_valid_{false};
    std::uint32_t reservation_address_{0};
    unsigned reservation_width_{0};
    void* clock_context_{nullptr};
    ClockCallback clock_callback_{nullptr};

    void advance_clock(std::uint64_t cycles = 1) noexcept;

    [[nodiscard]] bool translate(std::uint64_t address, CpuRegisters::Access access,
                                 std::uint32_t& physical, bool* cacheable = nullptr);
    [[nodiscard]] bool load(std::uint64_t address, unsigned width, std::uint64_t& value,
                            bool sign_extend);
    [[nodiscard]] bool store(std::uint64_t address, unsigned width, std::uint64_t value);
    void raise(Exception exception, std::uint64_t bad_address = 0, bool tlb_refill = false,
               std::uint8_t coprocessor = 0, bool extended_refill = false) noexcept;
    void execute(std::uint32_t instruction, std::uint64_t instruction_pc);
};

} // namespace jumbo64::emulation
