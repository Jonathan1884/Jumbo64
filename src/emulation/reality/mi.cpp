#include "mi.hpp"

#include <utility>

namespace jumbo64::emulation {
namespace {
constexpr std::uint32_t ModeOffset = 0x00;
constexpr std::uint32_t VersionOffset = 0x04;
constexpr std::uint32_t InterruptOffset = 0x08;
constexpr std::uint32_t MaskOffset = 0x0C;
constexpr std::uint32_t SourceMask = 0x3Fu;
}

MipsInterface::MipsInterface(InterruptCallback callback)
    : interrupt_callback_(std::move(callback)) {
    reset();
}

std::uint8_t MipsInterface::read8(std::uint32_t offset) {
    const auto aligned = offset & ~3u;
    std::uint32_t value = 0;
    switch (aligned) {
    case ModeOffset: value = mode_; break;
    case VersionOffset: value = Version; break;
    case InterruptOffset: value = interrupt_status_; break;
    case MaskOffset: value = interrupt_mask_; break;
    default: return 0xFF;
    }
    const auto shift = static_cast<unsigned>((3u - (offset & 3u)) * 8u);
    return static_cast<std::uint8_t>(value >> shift);
}

void MipsInterface::write8(std::uint32_t offset, std::uint8_t value) {
    const auto aligned = offset & ~3u;
    const auto shift = static_cast<unsigned>((3u - (offset & 3u)) * 8u);
    const auto lane_mask = 0xFFu << shift;
    switch (aligned) {
    case ModeOffset: {
        const auto commands = static_cast<std::uint32_t>(value) << shift;
        // INIT_LENGTH is a normal seven-bit field; the other fields are
        // write-one clear/set commands rather than ordinary writable bits.
        if ((offset & 3u) == 3u)
            mode_ = (mode_ & ~0x7Fu) | (value & 0x7Fu);
        if (commands & (1u << 7))  mode_ &= ~(1u << 7); // Clear INIT_MODE.
        if (commands & (1u << 8))  mode_ |=  (1u << 7); // Set INIT_MODE.
        if (commands & (1u << 9))  mode_ &= ~(1u << 8); // Clear EBUS_TEST_MODE.
        if (commands & (1u << 10)) mode_ |=  (1u << 8); // Set EBUS_TEST_MODE.
        if (commands & (1u << 11)) set_interrupt(Interrupt::DisplayProcessor, false);
        if (commands & (1u << 12)) mode_ &= ~(1u << 9); // Clear RDRAM_REG_MODE.
        if (commands & (1u << 13)) mode_ |=  (1u << 9); // Set RDRAM_REG_MODE.
        break;
    }
    case MaskOffset: {
        const auto commands = static_cast<std::uint32_t>(value) << shift;
        for (unsigned bit = 0; bit < 6; ++bit) {
            if ((commands & (1u << bit)) != 0)
                interrupt_mask_ &= ~(1u << bit);
            if ((commands & (1u << (bit + 8u))) != 0)
                interrupt_mask_ |= 1u << bit;
        }
        interrupt_mask_ &= SourceMask;
        update_interrupt_line();
        break;
    }
    default:
        // VERSION and INTR are read-only.
        break;
    }
}

void MipsInterface::reset() noexcept {
    mode_ = 0;
    interrupt_status_ = 0;
    interrupt_mask_ = 0;
    update_interrupt_line();
}

void MipsInterface::set_interrupt(Interrupt source, bool asserted) {
    const auto bit = 1u << static_cast<unsigned>(source);
    if (asserted)
        interrupt_status_ |= bit;
    else
        interrupt_status_ &= ~bit;
    update_interrupt_line();
}

void MipsInterface::update_interrupt_line() {
    if (interrupt_callback_)
        interrupt_callback_(interrupt_pending());
}

} // namespace jumbo64::emulation
