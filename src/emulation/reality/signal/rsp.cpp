#include "rsp.hpp"

#include <bit>
#include <algorithm>
#include <limits>
#include <utility>

namespace jumbo64::emulation {
namespace {
std::int32_t signed32(std::uint32_t value) noexcept {
    return std::bit_cast<std::int32_t>(value);
}
}

void Rsp::reset() noexcept {
    gpr_.fill(0);
    for (auto& reg : vr_) reg.fill(0);
    accumulator_.fill(0);
    vco_ = vcc_ = 0;
    vce_ = 0;
    dmem_.fill(0);
    imem_.fill(0);
    hi_ = lo_ = 0;
    pc_ = 0;
    next_pc_ = 4;
    halted_ = true;
    broke_ = false;
    unsupported_instruction_ = false;
}

void Rsp::set_cop0_callbacks(Cop0Read read, Cop0Write write) {
    cop0_read_ = std::move(read);
    cop0_write_ = std::move(write);
}
void Rsp::set_break_callback(BreakCallback callback) {
    break_callback_ = std::move(callback);
}

void Rsp::set_pc(std::uint16_t value) noexcept {
    pc_ = static_cast<std::uint16_t>(value & 0x0FFCu);
    next_pc_ = static_cast<std::uint16_t>((pc_ + 4u) & 0x0FFFu);
}
std::uint32_t Rsp::reg(std::uint8_t index) const noexcept {
    return index == 0 || index >= 32 ? 0u : gpr_[index];
}
void Rsp::set_reg(std::uint8_t index, std::uint32_t value) noexcept {
    if (index != 0 && index < 32) gpr_[index] = value;
}
std::uint16_t Rsp::vector_element(std::uint8_t reg_index, std::uint8_t element) const noexcept {
    return vr_[reg_index & 31u][element & 7u];
}
void Rsp::set_vector_element(std::uint8_t reg_index, std::uint8_t element, std::uint16_t value) noexcept {
    vr_[reg_index & 31u][element & 7u] = value;
}

std::uint8_t Rsp::read_dmem(std::uint16_t address) const noexcept {
    return dmem_[address & 0x0FFFu];
}
void Rsp::write_dmem(std::uint16_t address, std::uint8_t value) noexcept {
    dmem_[address & 0x0FFFu] = value;
}
std::uint8_t Rsp::read_imem(std::uint16_t address) const noexcept {
    return imem_[address & 0x0FFFu];
}
void Rsp::write_imem(std::uint16_t address, std::uint8_t value) noexcept {
    imem_[address & 0x0FFFu] = value;
}

std::uint32_t Rsp::fetch32(std::uint16_t address) const noexcept {
    const auto a = static_cast<std::uint16_t>(address & 0x0FFCu);
    return (static_cast<std::uint32_t>(imem_[a]) << 24) |
           (static_cast<std::uint32_t>(imem_[(a + 1u) & 0x0FFFu]) << 16) |
           (static_cast<std::uint32_t>(imem_[(a + 2u) & 0x0FFFu]) << 8) |
           static_cast<std::uint32_t>(imem_[(a + 3u) & 0x0FFFu]);
}
std::uint32_t Rsp::read32_dmem(std::uint32_t address) const noexcept {
    const auto a = address & 0x0FFCu;
    return (static_cast<std::uint32_t>(dmem_[a]) << 24) |
           (static_cast<std::uint32_t>(dmem_[(a + 1u) & 0x0FFFu]) << 16) |
           (static_cast<std::uint32_t>(dmem_[(a + 2u) & 0x0FFFu]) << 8) |
           static_cast<std::uint32_t>(dmem_[(a + 3u) & 0x0FFFu]);
}
void Rsp::write32_dmem(std::uint32_t address, std::uint32_t value) noexcept {
    const auto a = address & 0x0FFCu;
    dmem_[a] = static_cast<std::uint8_t>(value >> 24);
    dmem_[(a + 1u) & 0x0FFFu] = static_cast<std::uint8_t>(value >> 16);
    dmem_[(a + 2u) & 0x0FFFu] = static_cast<std::uint8_t>(value >> 8);
    dmem_[(a + 3u) & 0x0FFFu] = static_cast<std::uint8_t>(value);
}

std::uint32_t Rsp::run(std::uint32_t budget) {
    std::uint32_t executed = 0;
    while (executed < budget && !halted_) {
        (void)step();
        ++executed;
    }
    return executed;
}

bool Rsp::step() {
    if (halted_) return false;
    const auto instruction_pc = pc_;
    const auto instruction = fetch32(instruction_pc);
    pc_ = next_pc_;
    next_pc_ = static_cast<std::uint16_t>((next_pc_ + 4u) & 0x0FFFu);
    execute(instruction, instruction_pc);
    return !halted_;
}

void Rsp::unsupported() noexcept {
    unsupported_instruction_ = true;
    halted_ = true;
    broke_ = true;
    if (break_callback_) break_callback_();
}

void Rsp::execute(std::uint32_t instruction, std::uint16_t instruction_pc) {
    const auto op = instruction >> 26;
    const auto rs = (instruction >> 21) & 31u;
    const auto rt = (instruction >> 16) & 31u;
    const auto rd = (instruction >> 11) & 31u;
    const auto sh = (instruction >> 6) & 31u;
    const auto fn = instruction & 63u;
    const auto imm = static_cast<std::int16_t>(instruction & 0xFFFFu);
    const auto a = reg(static_cast<std::uint8_t>(rs));
    const auto b = reg(static_cast<std::uint8_t>(rt));
    const auto effective = a + static_cast<std::uint32_t>(static_cast<std::int32_t>(imm));

    switch (op) {
    case 0x00:
        switch (fn) {
        case 0x00: set_reg(static_cast<std::uint8_t>(rd), b << sh); break;
        case 0x02: set_reg(static_cast<std::uint8_t>(rd), b >> sh); break;
        case 0x03: set_reg(static_cast<std::uint8_t>(rd), static_cast<std::uint32_t>(signed32(b) >> sh)); break;
        case 0x04: set_reg(static_cast<std::uint8_t>(rd), b << (a & 31u)); break;
        case 0x06: set_reg(static_cast<std::uint8_t>(rd), b >> (a & 31u)); break;
        case 0x07: set_reg(static_cast<std::uint8_t>(rd), static_cast<std::uint32_t>(signed32(b) >> (a & 31u))); break;
        case 0x08: next_pc_ = static_cast<std::uint16_t>(a & 0x0FFCu); break;
        case 0x09:
            set_reg(static_cast<std::uint8_t>(rd), static_cast<std::uint32_t>((instruction_pc + 8u) & 0x0FFFu));
            next_pc_ = static_cast<std::uint16_t>(a & 0x0FFCu);
            break;
        case 0x0D:
            halted_ = true; broke_ = true;
            if (break_callback_) break_callback_();
            break;
        case 0x10: set_reg(static_cast<std::uint8_t>(rd), hi_); break;
        case 0x11: hi_ = a; break;
        case 0x12: set_reg(static_cast<std::uint8_t>(rd), lo_); break;
        case 0x13: lo_ = a; break;
        case 0x18: {
            const auto product = static_cast<std::int64_t>(signed32(a)) * signed32(b);
            const auto bits = static_cast<std::uint64_t>(product);
            lo_ = static_cast<std::uint32_t>(bits);
            hi_ = static_cast<std::uint32_t>(bits >> 32);
            break;
        }
        case 0x19: {
            const auto product = static_cast<std::uint64_t>(a) * b;
            lo_ = static_cast<std::uint32_t>(product);
            hi_ = static_cast<std::uint32_t>(product >> 32);
            break;
        }
        case 0x1A:
            if (b != 0) {
                const auto dividend = signed32(a);
                const auto divisor = signed32(b);
                if (dividend == std::numeric_limits<std::int32_t>::min() && divisor == -1) {
                    lo_ = static_cast<std::uint32_t>(dividend); hi_ = 0;
                } else {
                    lo_ = static_cast<std::uint32_t>(dividend / divisor);
                    hi_ = static_cast<std::uint32_t>(dividend % divisor);
                }
            }
            else { lo_ = (signed32(a) < 0) ? 1u : 0xFFFFFFFFu; hi_ = a; }
            break;
        case 0x1B:
            if (b != 0) { lo_ = a / b; hi_ = a % b; }
            else { lo_ = 0xFFFFFFFFu; hi_ = a; }
            break;
        case 0x20: case 0x21: set_reg(static_cast<std::uint8_t>(rd), a + b); break;
        case 0x22: case 0x23: set_reg(static_cast<std::uint8_t>(rd), a - b); break;
        case 0x24: set_reg(static_cast<std::uint8_t>(rd), a & b); break;
        case 0x25: set_reg(static_cast<std::uint8_t>(rd), a | b); break;
        case 0x26: set_reg(static_cast<std::uint8_t>(rd), a ^ b); break;
        case 0x27: set_reg(static_cast<std::uint8_t>(rd), ~(a | b)); break;
        case 0x2A: set_reg(static_cast<std::uint8_t>(rd), signed32(a) < signed32(b)); break;
        case 0x2B: set_reg(static_cast<std::uint8_t>(rd), a < b); break;
        default: unsupported(); break;
        }
        break;
    case 0x01:
        if (rt == 0u && signed32(a) < 0)
            next_pc_ = static_cast<std::uint16_t>((instruction_pc + 4u + static_cast<std::int32_t>(imm) * 4) & 0x0FFFu);
        else if (rt == 1u && signed32(a) >= 0)
            next_pc_ = static_cast<std::uint16_t>((instruction_pc + 4u + static_cast<std::int32_t>(imm) * 4) & 0x0FFFu);
        else if (rt != 0u && rt != 1u) unsupported();
        break;
    case 0x02: case 0x03: {
        if (op == 0x03) set_reg(31, (instruction_pc + 8u) & 0x0FFFu);
        next_pc_ = static_cast<std::uint16_t>(((instruction_pc + 4u) & 0xF0000000u) |
                                              ((instruction & 0x03FFFFFFu) << 2));
        break;
    }
    case 0x04: if (a == b) next_pc_ = static_cast<std::uint16_t>((instruction_pc + 4u + static_cast<std::int32_t>(imm) * 4) & 0x0FFFu); break;
    case 0x05: if (a != b) next_pc_ = static_cast<std::uint16_t>((instruction_pc + 4u + static_cast<std::int32_t>(imm) * 4) & 0x0FFFu); break;
    case 0x06: if (signed32(a) <= 0) next_pc_ = static_cast<std::uint16_t>((instruction_pc + 4u + static_cast<std::int32_t>(imm) * 4) & 0x0FFFu); break;
    case 0x07: if (signed32(a) > 0) next_pc_ = static_cast<std::uint16_t>((instruction_pc + 4u + static_cast<std::int32_t>(imm) * 4) & 0x0FFFu); break;
    case 0x08: case 0x09: set_reg(static_cast<std::uint8_t>(rt), a + static_cast<std::uint32_t>(static_cast<std::int32_t>(imm))); break;
    case 0x0A: set_reg(static_cast<std::uint8_t>(rt), signed32(a) < imm); break;
    case 0x0B: set_reg(static_cast<std::uint8_t>(rt), a < static_cast<std::uint32_t>(static_cast<std::int32_t>(imm))); break;
    case 0x0C: set_reg(static_cast<std::uint8_t>(rt), a & (instruction & 0xFFFFu)); break;
    case 0x0D: set_reg(static_cast<std::uint8_t>(rt), a | (instruction & 0xFFFFu)); break;
    case 0x0E: set_reg(static_cast<std::uint8_t>(rt), a ^ (instruction & 0xFFFFu)); break;
    case 0x0F: set_reg(static_cast<std::uint8_t>(rt), (instruction & 0xFFFFu) << 16); break;
    case 0x10:
        if (rs == 0u) set_reg(static_cast<std::uint8_t>(rt), cop0_read_ ? cop0_read_(static_cast<std::uint8_t>(rd)) : 0u);
        else if (rs == 4u) { if (cop0_write_) cop0_write_(static_cast<std::uint8_t>(rd), b); }
        else unsupported();
        break;
    case 0x20: set_reg(static_cast<std::uint8_t>(rt), static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int8_t>(read_dmem(static_cast<std::uint16_t>(effective)))))); break;
    case 0x21: {
        const auto v = static_cast<std::uint16_t>((read_dmem(static_cast<std::uint16_t>(effective)) << 8) |
                                                  read_dmem(static_cast<std::uint16_t>(effective + 1u)));
        set_reg(static_cast<std::uint8_t>(rt), static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(v))));
        break;
    }
    case 0x23: set_reg(static_cast<std::uint8_t>(rt), read32_dmem(effective)); break;
    case 0x24: set_reg(static_cast<std::uint8_t>(rt), read_dmem(static_cast<std::uint16_t>(effective))); break;
    case 0x25: set_reg(static_cast<std::uint8_t>(rt),
                       (static_cast<std::uint32_t>(read_dmem(static_cast<std::uint16_t>(effective))) << 8) |
                        read_dmem(static_cast<std::uint16_t>(effective + 1u))); break;
    case 0x28: write_dmem(static_cast<std::uint16_t>(effective), static_cast<std::uint8_t>(b)); break;
    case 0x29:
        write_dmem(static_cast<std::uint16_t>(effective), static_cast<std::uint8_t>(b >> 8));
        write_dmem(static_cast<std::uint16_t>(effective + 1u), static_cast<std::uint8_t>(b));
        break;
    case 0x2B: write32_dmem(effective, b); break;
    case 0x12:
        if (rs >= 16u) {
            execute_vector(instruction);
        } else {
            const auto vector_reg = static_cast<std::uint8_t>(rd);
            const auto element = static_cast<std::uint8_t>((instruction >> 7) & 15u);
            switch (rs) {
            case 0x00: // MFC2
                set_reg(static_cast<std::uint8_t>(rt), static_cast<std::uint32_t>(
                    static_cast<std::int32_t>(std::bit_cast<std::int16_t>(read_vector_bytes(vector_reg, element)))));
                break;
            case 0x02: { // CFC2
                const auto control = vector_reg == 0u ? vco_ : vector_reg == 1u ? vcc_ :
                                     vector_reg == 2u ? vce_ : 0u;
                set_reg(static_cast<std::uint8_t>(rt), static_cast<std::uint32_t>(
                    static_cast<std::int32_t>(static_cast<std::int16_t>(control))));
                break;
            }
            case 0x04: // MTC2
                write_vector_bytes(vector_reg, element, static_cast<std::uint16_t>(b));
                break;
            case 0x06: // CTC2
                if (vector_reg == 0u) vco_ = static_cast<std::uint16_t>(b);
                else if (vector_reg == 1u) vcc_ = static_cast<std::uint16_t>(b);
                else if (vector_reg == 2u) vce_ = static_cast<std::uint8_t>(b);
                else unsupported();
                break;
            default: unsupported(); break;
            }
        }
        break;
    default: unsupported(); break;
    }
}


std::uint16_t Rsp::read_vector_bytes(std::uint8_t reg_index, std::uint8_t byte_offset) const noexcept {
    const auto& lanes = vr_[reg_index & 31u];
    const auto first = static_cast<std::uint8_t>(byte_offset & 15u);
    const auto second = static_cast<std::uint8_t>((first + 1u) & 15u);
    const auto read_byte = [&lanes](std::uint8_t index) {
        const auto lane = static_cast<std::uint8_t>(index >> 1);
        return static_cast<std::uint8_t>((index & 1u) == 0 ? lanes[lane] >> 8 : lanes[lane]);
    };
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(read_byte(first)) << 8) | read_byte(second));
}

void Rsp::write_vector_bytes(std::uint8_t reg_index, std::uint8_t byte_offset, std::uint16_t value) noexcept {
    auto& lanes = vr_[reg_index & 31u];
    const auto write_byte = [&lanes](std::uint8_t index, std::uint8_t byte) {
        const auto lane = static_cast<std::uint8_t>(index >> 1);
        if ((index & 1u) == 0)
            lanes[lane] = static_cast<std::uint16_t>((lanes[lane] & 0x00FFu) | (static_cast<std::uint16_t>(byte) << 8));
        else
            lanes[lane] = static_cast<std::uint16_t>((lanes[lane] & 0xFF00u) | byte);
    };
    const auto first = static_cast<std::uint8_t>(byte_offset & 15u);
    write_byte(first, static_cast<std::uint8_t>(value >> 8));
    write_byte(static_cast<std::uint8_t>((first + 1u) & 15u), static_cast<std::uint8_t>(value));
}

void Rsp::execute_vector(std::uint32_t instruction) {
    const auto element = static_cast<std::uint8_t>(((instruction >> 21) & 15u));
    const auto vt = static_cast<std::uint8_t>((instruction >> 16) & 31u);
    const auto vs = static_cast<std::uint8_t>((instruction >> 11) & 31u);
    const auto vd = static_cast<std::uint8_t>((instruction >> 6) & 31u);
    const auto function = static_cast<std::uint8_t>(instruction & 63u);
    if (element > 7u) { unsupported(); return; }

    static constexpr std::uint8_t select[8][8] = {
        {0,1,2,3,4,5,6,7},
        {1,1,3,3,5,5,7,7},
        {2,2,2,2,6,6,6,6},
        {3,3,3,3,7,7,7,7},
        {4,4,4,4,4,4,4,4},
        {5,5,5,5,5,5,5,5},
        {6,6,6,6,6,6,6,6},
        {7,7,7,7,7,7,7,7}
    };
    std::uint16_t new_vco = 0;
    for (unsigned lane = 0; lane < 8; ++lane) {
        const auto lhs = vr_[vs][lane];
        const auto rhs = vr_[vt][select[element][lane]];
        std::uint16_t result = 0;
        switch (function) {
        case 0x10: { // VADD: signed saturating add with VCO carry-in.
            const auto carry = (vco_ >> lane) & 1u;
            const auto sum = static_cast<std::int32_t>(std::bit_cast<std::int16_t>(lhs)) +
                             static_cast<std::int32_t>(std::bit_cast<std::int16_t>(rhs)) +
                             static_cast<std::int32_t>(carry);
            result = static_cast<std::uint16_t>(sum < -32768 ? -32768 : sum > 32767 ? 32767 : sum);
            accumulator_[lane] = sum;
            break;
        }
        case 0x11: { // VSUB: signed saturating subtract with VCO borrow-in.
            const auto borrow = (vco_ >> lane) & 1u;
            const auto difference = static_cast<std::int32_t>(std::bit_cast<std::int16_t>(lhs)) -
                                    static_cast<std::int32_t>(std::bit_cast<std::int16_t>(rhs)) -
                                    static_cast<std::int32_t>(borrow);
            result = static_cast<std::uint16_t>(difference < -32768 ? -32768 : difference > 32767 ? 32767 : difference);
            accumulator_[lane] = difference;
            break;
        }
        case 0x14: { // VADDC: unsigned add, low sixteen bits plus carry flag.
            const auto sum = static_cast<std::uint32_t>(lhs) + rhs;
            result = static_cast<std::uint16_t>(sum);
            if (sum > 0xFFFFu) new_vco |= static_cast<std::uint16_t>(1u << lane);
            accumulator_[lane] = sum;
            break;
        }
        case 0x15: { // VSUBC: unsigned subtract, borrow and not-equal flags.
            result = static_cast<std::uint16_t>(lhs - rhs);
            if (lhs < rhs) new_vco |= static_cast<std::uint16_t>(1u << lane);
            if (lhs != rhs) new_vco |= static_cast<std::uint16_t>(1u << (lane + 8u));
            accumulator_[lane] = static_cast<std::int16_t>(result);
            break;
        }
        case 0x28: result = lhs & rhs; break;             // VAND
        case 0x29: result = static_cast<std::uint16_t>(~(lhs & rhs)); break; // VNAND
        case 0x2A: result = lhs | rhs; break;             // VOR
        case 0x2B: result = static_cast<std::uint16_t>(~(lhs | rhs)); break; // VNOR
        case 0x2C: result = lhs ^ rhs; break;             // VXOR
        case 0x2D: result = static_cast<std::uint16_t>(~(lhs ^ rhs)); break; // VNXOR
        default: unsupported(); return;
        }
        vr_[vd][lane] = result;
    }
    if (function == 0x10u || function == 0x11u) vco_ = 0;
    else if (function == 0x14u || function == 0x15u) vco_ = new_vco;
}

} // namespace jumbo64::emulation
