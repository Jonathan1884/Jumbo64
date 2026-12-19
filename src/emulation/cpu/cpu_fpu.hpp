#pragma once

#include <array>
#include <cstdint>

namespace jumbo64::emulation {

// VR4300 COP1 register file and floating-point execution unit.
class CpuFpu {
public:
    void reset() noexcept;
    [[nodiscard]] std::uint64_t read_fpr(std::uint8_t index) const noexcept;
    void write_fpr(std::uint8_t index, std::uint64_t value) noexcept;
    [[nodiscard]] std::uint32_t read_single(std::uint8_t index, bool fr) const noexcept;
    void write_single(std::uint8_t index, bool fr, std::uint32_t value) noexcept;
    [[nodiscard]] std::uint64_t read_double(std::uint8_t index, bool fr) const noexcept;
    void write_double(std::uint8_t index, bool fr, std::uint64_t value) noexcept;
    [[nodiscard]] std::uint32_t read_control(std::uint8_t index) const noexcept;
    void write_control(std::uint8_t index, std::uint32_t value) noexcept;
    [[nodiscard]] bool condition() const noexcept { return (fcr31_ & (1u << 23)) != 0; }
    [[nodiscard]] bool execute(std::uint32_t instruction, bool fr) noexcept;
    [[nodiscard]] bool exception_enabled() const noexcept;

private:
    static constexpr std::uint32_t CauseUnimplemented = 1u << 17;
    static constexpr std::uint32_t CauseInvalid = 1u << 16;
    static constexpr std::uint32_t CauseDivZero = 1u << 15;
    static constexpr std::uint32_t CauseOverflow = 1u << 14;
    static constexpr std::uint32_t CauseUnderflow = 1u << 13;
    static constexpr std::uint32_t CauseInexact = 1u << 12;
    static constexpr std::uint32_t CauseMask = 0x0003F000u;
    static constexpr std::uint32_t EnableMask = 0x00000F80u;
    static constexpr std::uint32_t FlagMask = 0x0000007Cu;

    std::array<std::uint64_t, 32> fpr_{};
    std::uint32_t fcr31_{0};

    // Replaces the Cause field, accumulates masked exception Flags, and
    // returns true when this operation must trap before writing its result.
    [[nodiscard]] bool signal(std::uint32_t causes) noexcept;
    [[nodiscard]] bool unimplemented() noexcept;
};

} // namespace jumbo64::emulation
