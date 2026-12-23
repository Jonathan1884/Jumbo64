#pragma once

#include <array>
#include <cstdint>
#include <functional>

namespace jumbo64::emulation {

// RSP scalar processor state. The vector register file is represented as
// sixteen-bit lanes; vector execution is added incrementally.
class Rsp final {
public:
    using Cop0Read = std::function<std::uint32_t(std::uint8_t)>;
    using Cop0Write = std::function<void(std::uint8_t, std::uint32_t)>;
    using BreakCallback = std::function<void()>;

    void reset() noexcept;
    void set_cop0_callbacks(Cop0Read read, Cop0Write write);
    void set_break_callback(BreakCallback callback);
    [[nodiscard]] bool step();
    std::uint32_t run(std::uint32_t instruction_budget);

    [[nodiscard]] bool halted() const noexcept { return halted_; }
    [[nodiscard]] bool broke() const noexcept { return broke_; }
    [[nodiscard]] bool unsupported_instruction() const noexcept { return unsupported_instruction_; }
    [[nodiscard]] std::uint64_t cycle_count() const noexcept { return cycles_; }
    [[nodiscard]] std::uint64_t stall_cycles() const noexcept { return stall_cycles_; }
    [[nodiscard]] std::uint16_t pc() const noexcept { return pc_; }
    void set_pc(std::uint16_t value) noexcept;
    void set_halted(bool halted) noexcept { halted_ = halted; }
    void clear_broke() noexcept { broke_ = false; }
    [[nodiscard]] std::uint32_t reg(std::uint8_t index) const noexcept;
    void set_reg(std::uint8_t index, std::uint32_t value) noexcept;
    [[nodiscard]] std::uint16_t vector_element(std::uint8_t reg, std::uint8_t element) const noexcept;
    [[nodiscard]] std::uint16_t vco() const noexcept { return vco_; }
    [[nodiscard]] std::uint16_t vcc() const noexcept { return vcc_; }
    [[nodiscard]] std::uint8_t vce() const noexcept { return vce_; }
    void set_vector_element(std::uint8_t reg, std::uint8_t element, std::uint16_t value) noexcept;

    [[nodiscard]] std::uint8_t read_dmem(std::uint16_t address) const noexcept;
    void write_dmem(std::uint16_t address, std::uint8_t value) noexcept;
    [[nodiscard]] std::uint8_t read_imem(std::uint16_t address) const noexcept;
    void write_imem(std::uint16_t address, std::uint8_t value) noexcept;

private:
    std::array<std::uint32_t, 32> gpr_{};
    std::array<std::array<std::uint16_t, 8>, 32> vr_{};
    std::array<std::int64_t, 8> accumulator_{};
    std::uint16_t vco_{0};
    std::uint16_t vcc_{0};
    std::uint8_t vce_{0};
    std::array<std::uint8_t, 4096> dmem_{};
    std::array<std::uint8_t, 4096> imem_{};
    std::uint32_t hi_{0};
    std::uint32_t lo_{0};
    std::uint16_t pc_{0};
    std::uint16_t next_pc_{4};
    bool halted_{true};
    bool broke_{false};
    bool unsupported_instruction_{false};
    std::array<std::uint64_t, 32> gpr_ready_cycle_{};
    std::array<std::uint64_t, 32> vector_ready_cycle_{};
    std::uint64_t accumulator_ready_cycle_{0};
    std::uint64_t divider_ready_cycle_{0};
    std::uint64_t flags_ready_cycle_{0};
    std::uint64_t last_load_cycle_{0};
    std::uint64_t previous_load_cycle_{0};
    bool has_last_load_{false};
    bool has_previous_load_{false};
    bool branch_bubble_pending_{false};
    std::uint64_t cycles_{0};
    std::uint64_t stall_cycles_{0};
    std::uint32_t div_in_{0};
    std::uint32_t div_out_{0};
    bool div_input_pending_{false};
    Cop0Read cop0_read_{};
    Cop0Write cop0_write_{};
    BreakCallback break_callback_{};

    [[nodiscard]] std::uint32_t fetch32(std::uint16_t address) const noexcept;
    [[nodiscard]] std::uint32_t read32_dmem(std::uint32_t address) const noexcept;
    void write32_dmem(std::uint32_t address, std::uint32_t value) noexcept;
    void execute(std::uint32_t instruction, std::uint16_t instruction_pc);
    void execute_vector(std::uint32_t instruction);
    std::uint16_t read_vector_bytes(std::uint8_t reg, std::uint8_t byte_offset) const noexcept;
    void write_vector_bytes(std::uint8_t reg, std::uint8_t byte_offset, std::uint16_t value) noexcept;
    void unsupported() noexcept;
};

} // namespace jumbo64::emulation
