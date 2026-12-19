#include "cpu_fpu.hpp"

#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <limits>

namespace jumbo64::emulation {
namespace {
constexpr std::uint32_t FsBit = 1u << 24;
constexpr std::uint32_t ConditionBit = 1u << 23;
constexpr std::uint32_t Fcr31WritableMask = 0x0183FFFFu;

int rounding_mode(std::uint32_t fcr) noexcept {
    switch (fcr & 3u) {
    case 1: return FE_TOWARDZERO;
    case 2: return FE_UPWARD;
    case 3: return FE_DOWNWARD;
    default: return FE_TONEAREST;
    }
}

long double round_value(long double value, unsigned mode) noexcept {
    if (mode == 4u) {
        const int old = std::fegetround();
        std::fesetround(FE_TONEAREST);
        const auto result = std::nearbyint(value);
        std::fesetround(old);
        return result;
    }
    switch (mode) {
    case 1: return std::trunc(value);
    case 2: return std::ceil(value);
    case 3: return std::floor(value);
    default: return std::nearbyint(value);
    }
}

bool to_signed_integer(long double value, unsigned width, unsigned mode,
                       std::uint64_t& result) noexcept {
    if (!std::isfinite(value)) return false;
    const long double rounded = round_value(value, mode);
    const long double limit = std::ldexp(1.0L, static_cast<int>(width - 1));
    if (rounded < -limit || rounded >= limit) return false;
    if (rounded != value) std::feraiseexcept(FE_INEXACT);
    if (width == 32)
        result = static_cast<std::uint32_t>(static_cast<std::int32_t>(rounded));
    else
        result = static_cast<std::uint64_t>(static_cast<std::int64_t>(rounded));
    return true;
}

bool is_subnormal(float value) noexcept {
    return std::fpclassify(value) == FP_SUBNORMAL;
}
bool is_subnormal(double value) noexcept {
    return std::fpclassify(value) == FP_SUBNORMAL;
}
bool is_signaling_nan(float value) noexcept {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    return std::isnan(value) && (bits & 0x00400000u) == 0;
}
bool is_signaling_nan(double value) noexcept {
    const auto bits = std::bit_cast<std::uint64_t>(value);
    return std::isnan(value) && (bits & 0x0008000000000000ull) == 0;
}
bool is_quiet_nan(float value) noexcept { return std::isnan(value) && !is_signaling_nan(value); }
bool is_quiet_nan(double value) noexcept { return std::isnan(value) && !is_signaling_nan(value); }
}

void CpuFpu::reset() noexcept {
    fpr_.fill(0);
    fcr31_ = 0;
}

std::uint64_t CpuFpu::read_fpr(std::uint8_t index) const noexcept {
    return index < 32 ? fpr_[index] : 0;
}
void CpuFpu::write_fpr(std::uint8_t index, std::uint64_t value) noexcept {
    if (index < 32) fpr_[index] = value;
}

std::uint32_t CpuFpu::read_single(std::uint8_t index, bool) const noexcept {
    return static_cast<std::uint32_t>(fpr_[index & 31u]);
}
void CpuFpu::write_single(std::uint8_t index, bool, std::uint32_t value) noexcept {
    auto& reg = fpr_[index & 31u];
    reg = (reg & 0xFFFFFFFF00000000ull) | value;
}

std::uint64_t CpuFpu::read_double(std::uint8_t index, bool fr) const noexcept {
    index &= 31u;
    if (fr) return fpr_[index];
    index &= 30u;
    // In FR=0, even FGRs hold the low word and odd FGRs the high word.
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(fpr_[index + 1u])) << 32) |
           static_cast<std::uint32_t>(fpr_[index]);
}
void CpuFpu::write_double(std::uint8_t index, bool fr, std::uint64_t value) noexcept {
    index &= 31u;
    if (fr) {
        fpr_[index] = value;
        return;
    }
    index &= 30u;
    fpr_[index] = (fpr_[index] & 0xFFFFFFFF00000000ull) | static_cast<std::uint32_t>(value);
    fpr_[index + 1u] = (fpr_[index + 1u] & 0xFFFFFFFF00000000ull) |
                       static_cast<std::uint32_t>(value >> 32);
}

std::uint32_t CpuFpu::read_control(std::uint8_t index) const noexcept {
    if (index == 0) return 0x00000B00u; // VR4300 FPU implementation number 0x0B.
    if (index == 31) return fcr31_;
    return 0;
}
void CpuFpu::write_control(std::uint8_t index, std::uint32_t value) noexcept {
    if (index == 31) fcr31_ = value & Fcr31WritableMask;
}

bool CpuFpu::signal(std::uint32_t causes) noexcept {
    fcr31_ = (fcr31_ & ~CauseMask) | (causes & CauseMask);
    const std::uint32_t ieee_causes = causes & 0x0001F000u;
    const std::uint32_t enabled_causes = (ieee_causes >> 5) & (fcr31_ & EnableMask);
    const bool trap = (causes & CauseUnimplemented) != 0 || enabled_causes != 0;
    if (!trap)
        fcr31_ |= (ieee_causes >> 10) & FlagMask;
    return trap;
}

bool CpuFpu::unimplemented() noexcept {
    return signal(CauseUnimplemented);
}

bool CpuFpu::exception_enabled() const noexcept {
    const auto causes = fcr31_ & CauseMask;
    return (causes & CauseUnimplemented) != 0 ||
           (((causes & 0x0001F000u) >> 5) & (fcr31_ & EnableMask)) != 0;
}

bool CpuFpu::execute(std::uint32_t instruction, bool fr) noexcept {
    const auto fmt = static_cast<std::uint8_t>((instruction >> 21) & 31u);
    const auto ft = static_cast<std::uint8_t>((instruction >> 16) & 31u);
    const auto fs = static_cast<std::uint8_t>((instruction >> 11) & 31u);
    const auto fd = static_cast<std::uint8_t>((instruction >> 6) & 31u);
    const auto fn = static_cast<std::uint8_t>(instruction & 63u);

    const bool single = fmt == 16u;
    const bool dbl = fmt == 17u;
    const bool word = fmt == 20u;
    const bool longword = fmt == 21u;
    if (!single && !dbl && !word && !longword) return unimplemented();
    const bool double_source = dbl || longword;
    const bool double_destination = (dbl && fn <= 0x07u) || fn == 0x21u || fn == 0x25u || (fn >= 0x08u && fn <= 0x0Bu);
    const bool double_binary = dbl && (fn <= 0x03u || fn >= 0x30u);
    if (!fr && ((double_source && (fs & 1u)) || (double_binary && (ft & 1u)) ||
                (double_destination && fn < 0x30u && (fd & 1u)))) return unimplemented();

    // MOV.fmt is a bit-preserving register transfer and does not update Cause
    // or Flag fields on the VR4300.
    if ((single || dbl) && fn == 0x06u) {
        if (single) write_single(fd, fr, read_single(fs, fr));
        else write_double(fd, fr, read_double(fs, fr));
        return true;
    }

    // Arithmetic/conversion/compare instructions replace Cause; Flags stick.
    fcr31_ &= ~CauseMask;

    const auto a32 = std::bit_cast<float>(read_single(fs, fr));
    const auto b32 = std::bit_cast<float>(read_single(ft, fr));
    const auto a64 = std::bit_cast<double>(read_double(fs, fr));
    const auto b64 = std::bit_cast<double>(read_double(ft, fr));
    const long double input = single ? static_cast<long double>(a32)
        : dbl ? static_cast<long double>(a64)
        : word ? static_cast<long double>(std::bit_cast<std::int32_t>(read_single(fs, fr)))
               : static_cast<long double>(std::bit_cast<std::int64_t>(read_double(fs, fr)));

    const unsigned rm = fcr31_ & 3u;
    const int previous_rounding = std::fegetround();
    std::fesetround(rounding_mode(fcr31_));
    std::feclearexcept(FE_ALL_EXCEPT);
    std::uint32_t causes = 0;

    // Compare instructions: funct bits are U/E/L/S = unordered/equal/less/signaling.
    if ((single || dbl) && fn >= 0x30u) {
        const bool unordered = single
            ? (std::isnan(a32) || std::isnan(b32))
            : (std::isnan(a64) || std::isnan(b64));
        const bool less = !unordered && (single ? a32 < b32 : a64 < b64);
        const bool equal = !unordered && (single ? a32 == b32 : a64 == b64);
        const unsigned predicate = fn & 15u;
        const bool signaling_compare = (predicate & 8u) != 0;
        bool signaling_nan = false;
        if (single) {
            const auto x = read_single(fs, fr), y = read_single(ft, fr);
            signaling_nan = (std::isnan(a32) && (x & 0x00400000u) == 0) ||
                            (std::isnan(b32) && (y & 0x00400000u) == 0);
        } else {
            const auto x = read_double(fs, fr), y = read_double(ft, fr);
            signaling_nan = (std::isnan(a64) && (x & 0x0008000000000000ull) == 0) ||
                            (std::isnan(b64) && (y & 0x0008000000000000ull) == 0);
        }
        if (signaling_nan || (unordered && (((predicate & 1u) == 0u) || signaling_compare))) causes |= CauseInvalid;
        const bool result = ((predicate & 1u) && unordered) ||
                            ((predicate & 2u) && equal) ||
                            ((predicate & 4u) && less);
        const bool trap = signal(causes);
        std::fesetround(previous_rounding);
        if (!trap) fcr31_ = (fcr31_ & ~ConditionBit) | (result ? ConditionBit : 0u);
        return true;
    }

    // VR4300 arithmetic/conversion hardware does not consume denormal or
    // quiet-NaN operands. Those cases take the unimplemented-operation path;
    // signaling NaNs instead raise the IEEE invalid-operation cause.
    if (single || dbl) {
        const bool use_second = (fn <= 0x03u);
        const bool source_denormal = single
            ? (is_subnormal(a32) || (use_second && is_subnormal(b32)))
            : (is_subnormal(a64) || (use_second && is_subnormal(b64)));
        const bool source_quiet_nan = single
            ? (is_quiet_nan(a32) || (use_second && is_quiet_nan(b32)))
            : (is_quiet_nan(a64) || (use_second && is_quiet_nan(b64)));
        const bool source_signaling_nan = single
            ? (is_signaling_nan(a32) || (use_second && is_signaling_nan(b32)))
            : (is_signaling_nan(a64) || (use_second && is_signaling_nan(b64)));
        if (source_denormal || source_quiet_nan) {
            std::fesetround(previous_rounding);
            return unimplemented();
        }
        if (source_signaling_nan) causes |= CauseInvalid;
        if ((fn == 0x24u || fn == 0x25u || (fn >= 0x08u && fn <= 0x0Fu)) &&
            (std::isnan(single ? static_cast<double>(a32) : a64) ||
             std::isinf(single ? static_cast<double>(a32) : a64))) {
            std::fesetround(previous_rounding);
            return unimplemented();
        }
    }

    std::uint64_t integer_result = 0;
    bool writes_integer = false;
    unsigned integer_width = 0;
    bool writes_single = false;
    bool writes_double = false;
    std::uint32_t single_result = 0;
    std::uint64_t double_result = 0;
    bool recognized = true;

    if (single || dbl) {
        if (fn >= 0x08u && fn <= 0x0Fu) {
            const unsigned width = (fn <= 0x0Bu) ? 64u : 32u;
            const unsigned mode = ((fn == 0x08u) || (fn == 0x0Cu)) ? 4u :
                                  fn <= 0x0Bu ? fn - 0x08u : fn - 0x0Cu;
            const long double value = single ? static_cast<long double>(a32) : static_cast<long double>(a64);
            if (!to_signed_integer(value, width, mode, integer_result)) {
                std::fesetround(previous_rounding);
                return unimplemented();
            }
            writes_integer = true;
            integer_width = width;
        } else if (fn == 0x24u || fn == 0x25u) {
            const unsigned width = fn == 0x24u ? 32u : 64u;
            if (!to_signed_integer(input, width, rm, integer_result)) {
                std::fesetround(previous_rounding);
                return unimplemented();
            }
            writes_integer = true;
            integer_width = width;
        } else if ((fn == 0x20u && !single) || (fn == 0x21u && !dbl)) {
            if (fn == 0x20u) {
                const float value = static_cast<float>(input);
                single_result = std::bit_cast<std::uint32_t>(value);
                writes_single = true;
            } else {
                const double value = static_cast<double>(input);
                double_result = std::bit_cast<std::uint64_t>(value);
                writes_double = true;
            }
        } else if (fn == 0x00u || fn == 0x01u || fn == 0x02u || fn == 0x03u || fn == 0x04u ||
                   fn == 0x05u || fn == 0x06u || fn == 0x07u) {
            if (single) {
                float value{};
                switch (fn) {
                case 0x00: value = a32 + b32; break;
                case 0x01: value = a32 - b32; break;
                case 0x02: value = a32 * b32; break;
                case 0x03: value = a32 / b32; break;
                case 0x04: value = std::sqrt(a32); break;
                case 0x05: single_result = read_single(fs, fr) & 0x7FFFFFFFu; writes_single = true; break;
                case 0x06: single_result = read_single(fs, fr); writes_single = true; break;
                case 0x07: single_result = read_single(fs, fr) ^ 0x80000000u; writes_single = true; break;
                }
                if (fn <= 0x04u) { single_result = std::bit_cast<std::uint32_t>(value); writes_single = true; }
            } else {
                double value{};
                switch (fn) {
                case 0x00: value = a64 + b64; break;
                case 0x01: value = a64 - b64; break;
                case 0x02: value = a64 * b64; break;
                case 0x03: value = a64 / b64; break;
                case 0x04: value = std::sqrt(a64); break;
                case 0x05: double_result = read_double(fs, fr) & 0x7FFFFFFFFFFFFFFFull; writes_double = true; break;
                case 0x06: double_result = read_double(fs, fr); writes_double = true; break;
                case 0x07: double_result = read_double(fs, fr) ^ 0x8000000000000000ull; writes_double = true; break;
                }
                if (fn <= 0x04u) { double_result = std::bit_cast<std::uint64_t>(value); writes_double = true; }
            }
        } else {
            recognized = false;
        }
    } else {
        // CVT.S.W/L and CVT.D.W/L. Other operations with integer fmt are reserved.
        if (fn == 0x20u && fmt != 16u) {
            const float value = word
                ? static_cast<float>(std::bit_cast<std::int32_t>(read_single(fs, fr)))
                : static_cast<float>(std::bit_cast<std::int64_t>(read_double(fs, fr)));
            single_result = std::bit_cast<std::uint32_t>(value);
            writes_single = true;
        } else if (fn == 0x21u && fmt != 17u) {
            const double value = word
                ? static_cast<double>(std::bit_cast<std::int32_t>(read_single(fs, fr)))
                : static_cast<double>(std::bit_cast<std::int64_t>(read_double(fs, fr)));
            double_result = std::bit_cast<std::uint64_t>(value);
            writes_double = true;
        } else {
            recognized = false;
        }
    }

    if (!recognized) {
        std::fesetround(previous_rounding);
        return unimplemented();
    }

    const int fp_status = std::fetestexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | FE_UNDERFLOW | FE_INEXACT);
    if (fp_status & FE_INVALID) causes |= CauseInvalid;
    if (fp_status & FE_DIVBYZERO) causes |= CauseDivZero;
    if (fp_status & FE_OVERFLOW) causes |= CauseOverflow | CauseInexact;
    if (fp_status & FE_UNDERFLOW) causes |= CauseUnderflow;
    if (fp_status & FE_INEXACT) causes |= CauseInexact;

    // VR4300 FS flushes denormalized results when underflow/inexact trapping
    // is not requested. Otherwise the denormal result is an unimplemented op.
    if (writes_single && is_subnormal(std::bit_cast<float>(single_result))) {
        const bool fs = (fcr31_ & FsBit) != 0;
        const bool enabled_u = (fcr31_ & (1u << 8)) != 0;
        const bool enabled_i = (fcr31_ & (1u << 7)) != 0;
        if (!fs || enabled_u || enabled_i) {
            causes &= ~(CauseUnderflow | CauseInexact);
            causes |= CauseUnimplemented;
        }
        else {
            const bool negative = (single_result >> 31) != 0;
            const bool min_normal = (!negative && rm == 2u) || (negative && rm == 3u);
            single_result = (negative ? 0x80000000u : 0u) | (min_normal ? 0x00800000u : 0u);
            causes |= CauseUnderflow | CauseInexact;
        }
    }
    if (writes_double && is_subnormal(std::bit_cast<double>(double_result))) {
        const bool fs = (fcr31_ & FsBit) != 0;
        const bool enabled_u = (fcr31_ & (1u << 8)) != 0;
        const bool enabled_i = (fcr31_ & (1u << 7)) != 0;
        if (!fs || enabled_u || enabled_i) causes |= CauseUnimplemented;
        else {
            const bool negative = (double_result >> 63) != 0;
            const bool min_normal = (!negative && rm == 2u) || (negative && rm == 3u);
            double_result = (negative ? 0x8000000000000000ull : 0ull) |
                            (min_normal ? 0x0010000000000000ull : 0ull);
            causes |= CauseUnderflow | CauseInexact;
        }
    }

    const bool trap = signal(causes);
    std::fesetround(previous_rounding);
    if (trap) return true; // Destination register is not modified on an enabled exception.
    if ((causes & CauseInvalid) != 0) {
        if (writes_single) single_result |= 0x00400000u;
        if (writes_double) double_result |= 0x0008000000000000ull;
    }
    if (writes_integer) {
        if (integer_width == 32u) write_single(fd, fr, static_cast<std::uint32_t>(integer_result));
        else write_double(fd, fr, integer_result);
    } else if (writes_single) {
        write_single(fd, fr, single_result);
    } else if (writes_double) {
        write_double(fd, fr, double_result);
    }
    return true;
}

} // namespace jumbo64::emulation
