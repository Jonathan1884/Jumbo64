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
    // Unlike the main VR4300, the RSP local-memory port permits unaligned
    // scalar accesses. Address wrapping is performed per byte at the 4 KiB
    // DMEM boundary rather than silently aligning the access down.
    const auto a = address & 0x0FFFu;
    return (static_cast<std::uint32_t>(dmem_[a]) << 24) |
           (static_cast<std::uint32_t>(dmem_[(a + 1u) & 0x0FFFu]) << 16) |
           (static_cast<std::uint32_t>(dmem_[(a + 2u) & 0x0FFFu]) << 8) |
           static_cast<std::uint32_t>(dmem_[(a + 3u) & 0x0FFFu]);
}
void Rsp::write32_dmem(std::uint32_t address, std::uint32_t value) noexcept {
    const auto a = address & 0x0FFFu;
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
    case 0x01: {
        bool take = false;
        bool link = false;
        if (rt == 0u || rt == 16u) {
            take = signed32(a) < 0; // BLTZ / BLTZAL.
            link = rt == 16u;
        } else if (rt == 1u || rt == 17u) {
            take = signed32(a) >= 0; // BGEZ / BGEZAL.
            link = rt == 17u;
        } else {
            unsupported();
            break;
        }
        if (take) {
            if (link) set_reg(31, (instruction_pc + 8u) & 0x0FFFu);
            next_pc_ = static_cast<std::uint16_t>(
                (instruction_pc + 4u + static_cast<std::int32_t>(imm) * 4) & 0x0FFFu);
        }
        break;
    }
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
    case 0x32: // LWC2: vector load from DMEM.
    case 0x3A: { // SWC2: vector store to DMEM.
        const bool load = op == 0x32u;
        const auto subop = static_cast<std::uint8_t>((instruction >> 11) & 31u);
        const auto element = static_cast<std::uint8_t>((instruction >> 7) & 15u);
        const auto encoded_offset = static_cast<std::int32_t>(instruction & 0x7Fu);
        const auto signed_offset = (encoded_offset & 0x40) != 0 ? encoded_offset - 0x80 : encoded_offset;
        static constexpr std::uint8_t scales[12] = {0,1,2,3,4,4,3,3,4,4,4,4};
        if (subop >= 12u) { unsupported(); break; }
        const auto address = (a + static_cast<std::uint32_t>(signed_offset * (1 << scales[subop]))) & 0x0FFFu;
        const auto read_vector_byte = [this, rt](std::uint8_t byte_index) {
            const auto lane = static_cast<std::uint8_t>((byte_index & 15u) >> 1);
            const auto value = vr_[rt][lane];
            return static_cast<std::uint8_t>((byte_index & 1u) == 0 ? value >> 8 : value);
        };
        const auto write_vector_byte = [this, rt](std::uint8_t byte_index, std::uint8_t value) {
            auto& lane = vr_[rt][(byte_index & 15u) >> 1];
            if ((byte_index & 1u) == 0)
                lane = static_cast<std::uint16_t>((lane & 0x00FFu) | (static_cast<std::uint16_t>(value) << 8));
            else
                lane = static_cast<std::uint16_t>((lane & 0xFF00u) | value);
        };
        const auto transfer_bytes = [&](std::uint32_t memory_address, std::uint8_t vector_byte,
                                        unsigned count, bool to_vector) {
            for (unsigned i = 0; i < count; ++i) {
                const auto vector_index = static_cast<std::uint8_t>(vector_byte + i);
                const auto memory_index = static_cast<std::uint16_t>((memory_address + i) & 0x0FFFu);
                if (to_vector)
                    write_vector_byte(vector_index, read_dmem(memory_index));
                else
                    write_dmem(memory_index, read_vector_byte(vector_index));
            }
        };

        switch (subop) {
        case 0: case 1: case 2: case 3: { // LBV/LSV/LLV/LDV and SBV/SSV/SLV/SDV.
            const unsigned size = 1u << subop;
            const unsigned count = load ? std::min<unsigned>(size, 16u - element) : size;
            transfer_bytes(address, element, count, load);
            break;
        }
        case 4: { // LQV/SQV: transfer up to the next 16-byte boundary.
            const unsigned boundary_count = 16u - (address & 15u);
            const unsigned count = load ? std::min<unsigned>(boundary_count, 16u - element)
                                        : boundary_count;
            transfer_bytes(address, element, count, load);
            break;
        }
        case 5: { // LRV/SRV: transfer the tail of the aligned 16-byte block.
            const unsigned count = address & 15u;
            const auto aligned = address & ~15u;
            const auto vector_start = load
                ? static_cast<std::uint8_t>(16u - count)
                : static_cast<std::uint8_t>((element + 16u - count) & 15u);
            transfer_bytes(aligned, vector_start, count, load);
            break;
        }
        case 6: case 7: { // LPV/LUV and SPV/SUV.
            for (unsigned i = 0; i < 8; ++i) {
                const auto memory_index = static_cast<std::uint16_t>((address + i) & 0x0FFFu);
                if (load) {
                    const auto byte = read_dmem(memory_index);
                    vr_[rt][i * 2u] = static_cast<std::uint16_t>(
                        static_cast<std::uint16_t>(byte) << (subop == 6u ? 8u : 7u));
                } else {
                    write_dmem(memory_index, static_cast<std::uint8_t>(vr_[rt][i * 2u] >> 8));
                }
            }
            break;
        }
        case 8: { // LHV/SHV: every other byte, selected by address parity.
            const auto aligned = address & ~15u;
            const auto parity = address & 1u;
            for (unsigned i = 0; i < 8; ++i) {
                const auto memory_index = static_cast<std::uint16_t>((aligned + parity + i * 2u) & 0x0FFFu);
                if (load) {
                    const auto byte = read_dmem(memory_index);
                    vr_[rt][i * 2u] = static_cast<std::uint16_t>(static_cast<std::uint16_t>(byte) << 7);
                } else {
                    write_dmem(memory_index, static_cast<std::uint8_t>(vr_[rt][i * 2u] >> 7));
                }
            }
            break;
        }
        case 9: { // LFV/SFV: four values, spaced four bytes apart.
            const auto aligned = address & ~15u;
            const auto byte_lane = address & 3u;
            const auto first_lane = (element >> 1) & 4u;
            for (unsigned i = 0; i < 4; ++i) {
                const auto lane = static_cast<std::uint8_t>((first_lane + i * 2u) & 7u);
                const auto memory_index = static_cast<std::uint16_t>((aligned + byte_lane + i * 4u) & 0x0FFFu);
                if (load) {
                    const auto byte = read_dmem(memory_index);
                    vr_[rt][lane] = static_cast<std::uint16_t>(static_cast<std::uint16_t>(byte) << 7);
                } else {
                    write_dmem(memory_index, static_cast<std::uint8_t>(vr_[rt][lane] >> 7));
                }
            }
            break;
        }
        case 10: { // LWV/SWV: wrapped 16-byte transfer.
            transfer_bytes(address, element, 16u, load);
            break;
        }
        case 11: { // LTV/STV: transpose one aligned 8-short memory word.
            const auto aligned = address & ~15u;
            const auto first_register = rt & 0x18u;
            const auto diagonal = static_cast<unsigned>(element >> 1);
            for (unsigned slice = 0; slice < 8; ++slice) {
                const auto source_short = (slice + diagonal) & 7u;
                const auto register_index = static_cast<std::uint8_t>(first_register | source_short);
                const auto memory_index = static_cast<std::uint16_t>((aligned + source_short * 2u) & 0x0FFFu);
                if (load) {
                    const auto value = static_cast<std::uint16_t>(
                        (static_cast<std::uint16_t>(read_dmem(memory_index)) << 8) |
                        read_dmem(static_cast<std::uint16_t>((memory_index + 1u) & 0x0FFFu)));
                    vr_[register_index][slice] = value;
                } else {
                    const auto value = vr_[register_index][slice];
                    write_dmem(memory_index, static_cast<std::uint8_t>(value >> 8));
                    write_dmem(static_cast<std::uint16_t>((memory_index + 1u) & 0x0FFFu),
                               static_cast<std::uint8_t>(value));
                }
            }
            break;
        }
        }
        break;
    }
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
    const auto element = static_cast<std::uint8_t>((instruction >> 21) & 15u);
    const auto vt = static_cast<std::uint8_t>((instruction >> 16) & 31u);
    const auto vs = static_cast<std::uint8_t>((instruction >> 11) & 31u);
    const auto vd = static_cast<std::uint8_t>((instruction >> 6) & 31u);
    const auto function = static_cast<std::uint8_t>(instruction & 63u);

    static constexpr std::uint8_t select[16][8] = {
        {0,1,2,3,4,5,6,7}, {0,1,2,3,4,5,6,7},
        {0,0,2,2,4,4,6,6}, {1,1,3,3,5,5,7,7},
        {0,0,0,0,4,4,4,4}, {1,1,1,1,5,5,5,5},
        {2,2,2,2,6,6,6,6}, {3,3,3,3,7,7,7,7},
        {0,0,0,0,0,0,0,0}, {1,1,1,1,1,1,1,1},
        {2,2,2,2,2,2,2,2}, {3,3,3,3,3,3,3,3},
        {4,4,4,4,4,4,4,4}, {5,5,5,5,5,5,5,5},
        {6,6,6,6,6,6,6,6}, {7,7,7,7,7,7,7,7}
    };
    const auto signed_lane = [](std::uint16_t value) {
        return static_cast<std::int64_t>(std::bit_cast<std::int16_t>(value));
    };
    const auto wrap48 = [](std::int64_t value) {
        constexpr std::uint64_t mask = 0x0000FFFFFFFFFFFFull;
        const auto bits = static_cast<std::uint64_t>(value) & mask;
        return (bits & 0x0000800000000000ull) != 0
            ? static_cast<std::int64_t>(bits | 0xFFFF000000000000ull)
            : static_cast<std::int64_t>(bits);
    };
    const auto clamp_signed = [](std::int64_t value) {
        return static_cast<std::uint16_t>(value < -32768 ? -32768 : value > 32767 ? 32767 : value);
    };
    const auto clamp_unsigned = [](std::int64_t value) {
        if (value < 0) return static_cast<std::uint16_t>(0);
        if (value > 65535) return static_cast<std::uint16_t>(0xFFFF);
        return static_cast<std::uint16_t>(value);
    };
    const auto clamp_unsigned_low32 = [](std::int64_t value) {
        const auto bits = static_cast<std::uint64_t>(value);
        const auto high = static_cast<std::uint16_t>(bits >> 32);
        const auto middle = static_cast<std::uint16_t>(bits >> 16);
        const auto low = static_cast<std::uint16_t>(bits);
        if (high == ((middle & 0x8000u) != 0 ? 0xFFFFu : 0u)) return low;
        return (high & 0x8000u) != 0 ? static_cast<std::uint16_t>(0) : static_cast<std::uint16_t>(0xFFFF);
    };

    // VSAR uses element encodings 0=HI, 1=MD, and 2=LO.
    if (function == 0x1Du) {
        if (element > 2u) { unsupported(); return; }
        const unsigned shift = element == 0u ? 32u : element == 1u ? 16u : 0u;
        for (unsigned lane = 0; lane < 8; ++lane)
            vr_[vd][lane] = static_cast<std::uint16_t>(static_cast<std::uint64_t>(accumulator_[lane]) >> shift);
        return;
    }

    if (function == 0x33u) { // VMOV: element selects VT, VS selects the VD lane.
        if (element > 7u || vs > 7u) { unsupported(); return; }
        vr_[vd][vs] = vr_[vt][element];
        return;
    }
    if (function == 0x37u) // VNOP.
        return;

    std::uint16_t new_vco = 0;
    std::uint16_t new_vcc = 0;
    std::uint8_t new_vce = 0;
    for (unsigned lane = 0; lane < 8; ++lane) {
        const auto lhs = vr_[vs][lane];
        const auto rhs = vr_[vt][select[element][lane]];
        const auto sl = signed_lane(lhs);
        const auto sr = signed_lane(rhs);
        std::uint16_t result = 0;

        switch (function) {
        // Signed fractional multiply family.
        case 0x00: { // VMULF
            accumulator_[lane] = wrap48(sl * sr * 2 + 0x8000);
            result = clamp_signed(accumulator_[lane] >> 16);
            break;
        }
        case 0x01: { // VMULU
            accumulator_[lane] = wrap48(sl * sr * 2 + 0x8000);
            result = clamp_unsigned(accumulator_[lane] >> 16);
            break;
        }
        case 0x08: { // VMACF
            accumulator_[lane] = wrap48(accumulator_[lane] + sl * sr * 2);
            result = clamp_signed(accumulator_[lane] >> 16);
            break;
        }
        case 0x09: { // VMACU
            accumulator_[lane] = wrap48(accumulator_[lane] + sl * sr * 2);
            result = clamp_unsigned(accumulator_[lane] >> 16);
            break;
        }
        // Partial-product operations. Their accumulator formats intentionally
        // differ: VMUDL accumulates the upper unsigned product half, VMUDM/N
        // accumulate a signed 32-bit product, and VMUDH stores it in bits 47:16.
        case 0x04: case 0x0C: { // VMUDL / VMADL
            const auto product = static_cast<std::int64_t>(lhs) * rhs;
            accumulator_[lane] = wrap48((function == 0x04u ? 0 : accumulator_[lane]) +
                                         static_cast<std::uint64_t>(product >> 16));
            result = clamp_unsigned_low32(accumulator_[lane]);
            break;
        }
        case 0x05: case 0x0D: { // VMUDM / VMADM: unsigned VS * signed VT
            const auto product = static_cast<std::int64_t>(lhs) * sr;
            accumulator_[lane] = wrap48((function == 0x05u ? 0 : accumulator_[lane]) + product);
            result = clamp_signed(accumulator_[lane] >> 16);
            break;
        }
        case 0x06: case 0x0E: { // VMUDN / VMADN: signed VS * unsigned VT
            const auto product = sl * static_cast<std::int64_t>(rhs);
            accumulator_[lane] = wrap48((function == 0x06u ? 0 : accumulator_[lane]) + product);
            result = clamp_unsigned_low32(accumulator_[lane]);
            break;
        }
        case 0x07: case 0x0F: { // VMUDH / VMADH
            const auto product = sl * sr * 65536;
            accumulator_[lane] = wrap48((function == 0x07u ? 0 : accumulator_[lane]) + product);
            result = clamp_signed(accumulator_[lane] >> 16);
            break;
        }

        case 0x10: { // VADD
            const auto sum = sl + sr + static_cast<std::int64_t>((vco_ >> lane) & 1u);
            accumulator_[lane] = wrap48(sum);
            result = clamp_signed(sum);
            break;
        }
        case 0x11: { // VSUB
            const auto difference = sl - sr - static_cast<std::int64_t>((vco_ >> lane) & 1u);
            accumulator_[lane] = wrap48(difference);
            result = clamp_signed(difference);
            break;
        }
        case 0x13: { // VABS: conditionally negate VT using the sign of VS.
            const auto absolute = sl < 0 ? -sr : sl == 0 ? 0 : sr;
            accumulator_[lane] = wrap48(absolute);
            result = clamp_signed(absolute);
            break;
        }
        case 0x14: { // VADDC
            const auto sum = static_cast<std::uint32_t>(lhs) + rhs;
            accumulator_[lane] = wrap48(static_cast<std::uint16_t>(sum));
            result = static_cast<std::uint16_t>(sum);
            if (sum > 0xFFFFu) new_vco |= static_cast<std::uint16_t>(1u << lane);
            break;
        }
        case 0x15: { // VSUBC
            const auto difference = static_cast<std::uint32_t>(lhs) - rhs;
            accumulator_[lane] = wrap48(static_cast<std::uint16_t>(difference));
            result = static_cast<std::uint16_t>(difference);
            if (lhs < rhs) new_vco |= static_cast<std::uint16_t>(1u << lane);
            if (lhs != rhs) new_vco |= static_cast<std::uint16_t>(1u << (lane + 8u));
            break;
        }

        // Signed compare/select family. VCO is an input for the equality
        // corner cases produced by a preceding VSUBC.
        case 0x00 + 0x20: // VLT
        case 0x21: // VEQ
        case 0x22: // VNE
        case 0x23: { // VGE
            const bool equal = lhs == rhs;
            const bool vco_lo = ((vco_ >> lane) & 1u) != 0;
            const bool vco_hi = ((vco_ >> (lane + 8u)) & 1u) != 0;
            bool choose_vs = false;
            if (function == 0x20u) choose_vs = sl < sr || (equal && vco_hi && vco_lo);
            else if (function == 0x21u) choose_vs = equal && !vco_hi;
            else if (function == 0x22u) choose_vs = !equal || vco_hi;
            else choose_vs = sl > sr || (equal && !(vco_hi || vco_lo));
            if (choose_vs) new_vcc |= static_cast<std::uint16_t>(1u << lane);
            result = choose_vs ? lhs : rhs;
            accumulator_[lane] = wrap48(result);
            break;
        }
        case 0x24: { // VCL: low half of a two-part clip comparison
            const bool opposite = ((vco_ >> lane) & 1u) != 0;
            const bool not_equal = ((vco_ >> (lane + 8u)) & 1u) != 0;
            bool low = ((vcc_ >> lane) & 1u) != 0;
            bool high = ((vcc_ >> (lane + 8u)) & 1u) != 0;
            if (!opposite && !not_equal) high = lhs >= rhs;
            if (opposite && !not_equal) {
                const auto neg_rhs = static_cast<std::uint16_t>(-rhs);
                low = (vce_ & (1u << lane)) != 0 ? lhs <= neg_rhs : lhs == neg_rhs;
            }
            if (low) new_vcc |= static_cast<std::uint16_t>(1u << lane);
            if (high) new_vcc |= static_cast<std::uint16_t>(1u << (lane + 8u));
            const auto bound = opposite ? static_cast<std::uint16_t>(-rhs) : rhs;
            const bool choose_bound = opposite ? low : high;
            result = choose_bound ? bound : lhs;
            accumulator_[lane] = wrap48(result);
            break;
        }
        case 0x25: // VCH
        case 0x26: { // VCR
            const bool opposite = ((lhs ^ rhs) & 0x8000u) != 0;
            const auto neg_rhs = function == 0x25u
                ? static_cast<std::uint16_t>(-rhs)
                : static_cast<std::uint16_t>(~rhs);
            const bool low = function == 0x25u
                ? lhs <= neg_rhs : static_cast<std::int16_t>(lhs) <= static_cast<std::int16_t>(neg_rhs);
            const bool high = function == 0x25u
                ? static_cast<std::int16_t>(lhs) >= static_cast<std::int16_t>(rhs)
                : static_cast<std::int16_t>(lhs) >= static_cast<std::int16_t>(rhs);
            const bool vce = opposite && lhs == static_cast<std::uint16_t>(neg_rhs - 1u);
            const bool vco_hi = !vce && lhs != (opposite ? neg_rhs : rhs);
            if (opposite) new_vco |= static_cast<std::uint16_t>(1u << lane);
            if (vco_hi) new_vco |= static_cast<std::uint16_t>(1u << (lane + 8u));
            if (low) new_vcc |= static_cast<std::uint16_t>(1u << lane);
            if (high) new_vcc |= static_cast<std::uint16_t>(1u << (lane + 8u));
            if (vce) new_vce |= static_cast<std::uint8_t>(1u << lane);
            const bool clip = opposite ? low : high;
            result = clip ? (opposite ? neg_rhs : rhs) : lhs;
            accumulator_[lane] = wrap48(result);
            break;
        }
        case 0x27: { // VMRG
            const bool choose_vs = ((vcc_ >> lane) & 1u) != 0;
            result = choose_vs ? lhs : rhs;
            accumulator_[lane] = wrap48(result);
            break;
        }
        case 0x28: result = lhs & rhs; accumulator_[lane] = wrap48(result); break;
        case 0x29: result = static_cast<std::uint16_t>(~(lhs & rhs)); accumulator_[lane] = wrap48(result); break;
        case 0x2A: result = lhs | rhs; accumulator_[lane] = wrap48(result); break;
        case 0x2B: result = static_cast<std::uint16_t>(~(lhs | rhs)); accumulator_[lane] = wrap48(result); break;
        case 0x2C: result = lhs ^ rhs; accumulator_[lane] = wrap48(result); break;
        case 0x2D: result = static_cast<std::uint16_t>(~(lhs ^ rhs)); accumulator_[lane] = wrap48(result); break;
        default: unsupported(); return;
        }
        vr_[vd][lane] = result;
    }

    if (function == 0x10u || function == 0x11u || function == 0x13u ||
        (function >= 0x20u && function <= 0x23u)) {
        vcc_ = function >= 0x20u ? static_cast<std::uint16_t>(new_vcc & 0x00FFu) : 0u;
        vco_ = 0;
        vce_ = 0;
    } else if (function == 0x14u || function == 0x15u) {
        vco_ = new_vco;
        vce_ = 0;
    } else if (function == 0x25u || function == 0x26u) {
        vcc_ = new_vcc;
        vco_ = new_vco;
        vce_ = new_vce;
    } else if (function == 0x24u) {
        vcc_ = new_vcc;
        vco_ = 0;
        vce_ = 0;
    }
}
} // namespace jumbo64::emulation
