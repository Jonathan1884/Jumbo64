#pragma once

#include "memory/system_bus.hpp"

#include <array>
#include <cstdint>

namespace jumbo64::emulation {

// Initial VR4300 integer execution core. This deliberately implements a
// documented subset; COP0/TLB, FPU, RSP, and exception-vector dispatch follow.
class Cpu {
public:
    enum class Exception : std::uint8_t {
        None,
        AddressErrorLoad,
        AddressErrorStore,
        ReservedInstruction,
        ArithmeticOverflow,
        SystemCall,
        Breakpoint
    };

    explicit Cpu(SystemBus& bus) noexcept;

    void reset() noexcept;
    [[nodiscard]] bool step();

    [[nodiscard]] std::uint64_t reg(std::uint32_t index) const noexcept;
    void set_reg(std::uint32_t index, std::uint64_t value) noexcept;
    [[nodiscard]] std::uint64_t hi() const noexcept { return hi_; }
    [[nodiscard]] std::uint64_t lo() const noexcept { return lo_; }
    [[nodiscard]] std::uint32_t pc() const noexcept { return pc_; }
    void set_pc(std::uint32_t value) noexcept;
    [[nodiscard]] Exception exception() const noexcept { return exception_; }
    [[nodiscard]] std::uint32_t fault_pc() const noexcept { return fault_pc_; }
    [[nodiscard]] std::uint32_t bad_vaddr() const noexcept { return bad_vaddr_; }
    [[nodiscard]] bool halted() const noexcept { return halted_; }
    void clear_exception() noexcept;

private:
    SystemBus& bus_;
    std::array<std::uint64_t, 32> gpr_{};
    std::uint64_t hi_{0};
    std::uint64_t lo_{0};
    std::uint32_t pc_{0xBFC00000u};
    std::uint32_t next_pc_{0xBFC00004u};
    Exception exception_{Exception::None};
    std::uint32_t fault_pc_{0};
    std::uint32_t current_instruction_pc_{0};
    std::uint32_t bad_vaddr_{0};
    bool halted_{false};

    [[nodiscard]] static std::uint32_t physical_address(std::uint32_t address) noexcept;
    [[nodiscard]] bool load(std::uint32_t address, unsigned width, std::uint64_t& value,
                            bool sign_extend);
    [[nodiscard]] bool store(std::uint32_t address, unsigned width, std::uint64_t value);
    void raise(Exception exception, std::uint32_t bad_address = 0) noexcept;
    void execute(std::uint32_t instruction, std::uint32_t instruction_pc);
};

} // namespace jumbo64::emulation
