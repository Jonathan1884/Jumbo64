#include "cpu_fpu.hpp"

#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <limits>

namespace jumbo64::emulation {
namespace {
constexpr std::uint32_t CauseMask = 0x0003F000u;
constexpr std::uint32_t EnableMask = 0x00000F80u;
constexpr std::uint32_t FlagMask = 0x0000007Cu;
constexpr std::uint32_t CauseInvalid = 1u << 16;
constexpr std::uint32_t CauseDivZero = 1u << 15;
constexpr std::uint32_t CauseOverflow = 1u << 14;
constexpr std::uint32_t CauseUnderflow = 1u << 13;
constexpr std::uint32_t CauseInexact = 1u << 12;
constexpr std::uint32_t EnableShift = 7;
int rounding_mode(std::uint32_t fcr) noexcept {
    switch (fcr & 3u) {
    case 1: return FE_TOWARDZERO;
    case 2: return FE_UPWARD;
    case 3: return FE_DOWNWARD;
    default: return FE_TONEAREST;
    }
}
}

void CpuFpu::reset() noexcept { fpr_.fill(0); fcr31_ = 0; }
std::uint64_t CpuFpu::read_fpr(std::uint8_t i) const noexcept { return i < 32 ? fpr_[i] : 0; }
void CpuFpu::write_fpr(std::uint8_t i, std::uint64_t v) noexcept { if (i < 32) fpr_[i] = v; }
std::uint32_t CpuFpu::read_single(std::uint8_t i, bool) const noexcept {
    return static_cast<std::uint32_t>(fpr_[i & 31u]);
}
void CpuFpu::write_single(std::uint8_t i, bool, std::uint32_t v) noexcept {
    auto& r = fpr_[i & 31u];
    r = (r & 0xFFFFFFFF00000000ull) | v;
}
std::uint64_t CpuFpu::read_double(std::uint8_t i, bool fr) const noexcept {
    i &= 31u;
    if (fr) return fpr_[i];
    i &= 30u;
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(fpr_[i])) << 32) |
           static_cast<std::uint32_t>(fpr_[i + 1u]);
}
void CpuFpu::write_double(std::uint8_t i, bool fr, std::uint64_t v) noexcept {
    i &= 31u;
    if (fr) { fpr_[i] = v; return; }
    i &= 30u;
    fpr_[i] = (fpr_[i] & 0xFFFFFFFF00000000ull) | (v >> 32);
    fpr_[i + 1u] = (fpr_[i + 1u] & 0xFFFFFFFF00000000ull) | static_cast<std::uint32_t>(v);
}
std::uint32_t CpuFpu::read_control(std::uint8_t i) const noexcept {
    if (i == 0) return 0x00000511u; // VR4300 FPU implementation/revision.
    if (i == 31) return fcr31_;
    return 0;
}
void CpuFpu::write_control(std::uint8_t i, std::uint32_t v) noexcept {
    if (i == 31) fcr31_ = v & 0x0183FFFFu;
}
bool CpuFpu::exception_enabled() const noexcept {
    return (((fcr31_ & CauseMask) >> 5) & (fcr31_ & EnableMask)) != 0;
}
void CpuFpu::signal(std::uint32_t causes) noexcept {
    fcr31_ = (fcr31_ & ~CauseMask) | (causes & CauseMask);
    const auto enabled = (causes >> 5) & EnableMask;
    if (enabled == 0) fcr31_ |= (causes >> 10) & FlagMask;
}

bool CpuFpu::execute(std::uint32_t ins, bool fr) noexcept {
    const auto fmt = static_cast<std::uint8_t>((ins >> 21) & 31u);
    const auto ft = static_cast<std::uint8_t>((ins >> 16) & 31u);
    const auto fs = static_cast<std::uint8_t>((ins >> 11) & 31u);
    const auto fd = static_cast<std::uint8_t>((ins >> 6) & 31u);
    const auto fn = static_cast<std::uint8_t>(ins & 63u);
    const bool single = fmt == 16u;
    const bool dbl = fmt == 17u;
    const bool word = fmt == 20u;
    const bool longword = fmt == 21u;
    if (!single && !dbl && !word && !longword) return false;
    const auto a32 = std::bit_cast<float>(read_single(fs, fr));
    const auto b32 = std::bit_cast<float>(read_single(ft, fr));
    const auto a64 = std::bit_cast<double>(read_double(fs, fr));
    const auto b64 = std::bit_cast<double>(read_double(ft, fr));
    std::uint32_t cause = 0;
    if (fn >= 0x30u && (single || dbl)) {
        const bool unordered = single ? (std::isnan(a32) || std::isnan(b32)) : (std::isnan(a64) || std::isnan(b64));
        const bool less = !unordered && (single ? a32 < b32 : a64 < b64);
        const bool equal = !unordered && (single ? a32 == b32 : a64 == b64);
        const auto predicate = fn & 15u;
        const bool invalid = unordered && ((predicate & 8u) != 0 || (predicate & 1u) != 0);
        if (invalid) signal(CauseInvalid);
        const bool result = ((predicate & 1u) && unordered) || ((predicate & 2u) && less) || ((predicate & 4u) && equal);
        fcr31_ = (fcr31_ & ~(1u << 23)) | (result ? (1u << 23) : 0u);
        return true;
    }
    const int old_round = std::fegetround();
    std::feclearexcept(FE_ALL_EXCEPT);
    std::fesetround(rounding_mode(fcr31_));
    if (single && fn == 0x21u) { write_double(fd, fr, std::bit_cast<std::uint64_t>(static_cast<double>(a32))); std::fesetround(old_round); return true; }
    if (dbl && fn == 0x20u) { write_single(fd, fr, std::bit_cast<std::uint32_t>(static_cast<float>(a64))); std::fesetround(old_round); return true; }
    if (single) {
        float out = 0.0f;
        switch (fn) {
        case 0x00: out = a32 + b32; break;
        case 0x01: out = a32 - b32; break;
        case 0x02: out = a32 * b32; break;
        case 0x03: out = a32 / b32; break;
        case 0x04: out = std::sqrt(a32); break;
        case 0x05: out = std::fabs(a32); break;
        case 0x06: out = a32; break;
        case 0x07: out = -a32; break;
        case 0x08: out = std::nearbyint(a32); break;
        case 0x09: out = std::trunc(a32); break;
        case 0x0A: out = std::ceil(a32); break;
        case 0x0B: out = std::floor(a32); break;
        case 0x21: out = static_cast<float>(a64); break;
        case 0x24: out = static_cast<float>(static_cast<std::int32_t>(a32)); break;
        default: std::fesetround(old_round); return false;
        }
        if (std::isnan(out) && !std::isnan(a32) && fn == 0x04) cause |= CauseInvalid;
        write_single(fd, fr, std::bit_cast<std::uint32_t>(out));
    } else {
        double out = 0.0;
        switch (fn) {
        case 0x00: out = a64 + b64; break;
        case 0x01: out = a64 - b64; break;
        case 0x02: out = a64 * b64; break;
        case 0x03: out = a64 / b64; break;
        case 0x04: out = std::sqrt(a64); break;
        case 0x05: out = std::fabs(a64); break;
        case 0x06: out = a64; break;
        case 0x07: out = -a64; break;
        case 0x20: out = static_cast<double>(a32); break;
        case 0x24: out = static_cast<double>(static_cast<std::int32_t>(a64)); break;
        default: std::fesetround(old_round); return false;
        }
        if (std::isnan(out) && !std::isnan(a64) && fn == 0x04) cause |= CauseInvalid;
        write_double(fd, fr, std::bit_cast<std::uint64_t>(out));
    }
    const int fp_status = std::fetestexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | FE_UNDERFLOW | FE_INEXACT);
    if (fp_status & FE_INVALID) cause |= CauseInvalid;
    if (fp_status & FE_DIVBYZERO) cause |= CauseDivZero;
    if (fp_status & FE_OVERFLOW) cause |= CauseOverflow;
    if (fp_status & FE_UNDERFLOW) cause |= CauseUnderflow;
    if (fp_status & FE_INEXACT) cause |= CauseInexact;
    std::fesetround(old_round);
    if (cause) signal(cause);
    return true;
}
} // namespace jumbo64::emulation
