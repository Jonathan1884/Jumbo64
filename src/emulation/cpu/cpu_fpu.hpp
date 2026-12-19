#pragma once
#include <array>
#include <cstdint>

namespace jumbo64::emulation {

// VR4300 COP1 register file. FR=0 uses paired 32-bit registers for doubles;
// FR=1 exposes 32 independent 64-bit registers.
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
    std::array<std::uint64_t, 32> fpr_{};
    std::uint32_t fcr31_{0};
    void signal(std::uint32_t causes) noexcept;
};

} // namespace jumbo64::emulation
