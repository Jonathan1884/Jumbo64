#include "cpu.hpp"

#include <bit>
#include <limits>

namespace jumbo64::emulation {
namespace {

std::int64_t signed64(std::uint64_t value) noexcept {
    return std::bit_cast<std::int64_t>(value);
}

std::uint64_t sign_extend32(std::uint32_t value) noexcept {
    return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::bit_cast<std::int32_t>(value)));
}

} // namespace

Cpu::Cpu(SystemBus& bus) noexcept : bus_(bus) {
    reset();
}

void Cpu::reset() noexcept {
    gpr_.fill(0);
    hi_ = 0;
    lo_ = 0;
    pc_ = 0xBFC00000u;
    next_pc_ = 0xBFC00004u;
    exception_ = Exception::None;
    fault_pc_ = 0;
    bad_vaddr_ = 0;
    halted_ = false;
}

std::uint64_t Cpu::reg(std::uint32_t index) const noexcept {
    return index < gpr_.size() && index != 0 ? gpr_[index] : 0;
}

void Cpu::set_reg(std::uint32_t index, std::uint64_t value) noexcept {
    if (index != 0 && index < gpr_.size())
        gpr_[index] = value;
}

void Cpu::set_pc(std::uint32_t value) noexcept {
    pc_ = value;
    next_pc_ = value + 4u;
    clear_exception();
}

void Cpu::clear_exception() noexcept {
    exception_ = Exception::None;
    fault_pc_ = 0;
    bad_vaddr_ = 0;
    halted_ = false;
}

std::uint32_t Cpu::physical_address(std::uint32_t address) noexcept {
    // KSEG0 and KSEG1 are directly mapped on the R4300. TLB translation for
    // kuseg, ksseg, and kseg3 will be added with COP0.
    if ((address & 0xE0000000u) == 0x80000000u ||
        (address & 0xE0000000u) == 0xA0000000u)
        return address & 0x1FFFFFFFu;
    return address;
}

void Cpu::raise(Exception exception, std::uint32_t bad_address) noexcept {
    exception_ = exception;
    fault_pc_ = current_instruction_pc_;
    bad_vaddr_ = bad_address;
    halted_ = true;
}

bool Cpu::load(std::uint32_t address, unsigned width, std::uint64_t& value, bool sign_extend) {
    if ((width == 2 && (address & 1u)) || (width == 4 && (address & 3u)) ||
        (width == 8 && (address & 7u))) {
        raise(Exception::AddressErrorLoad, address);
        return false;
    }

    const auto physical = physical_address(address);
    switch (width) {
    case 1: value = bus_.read8(physical); break;
    case 2: {
        const auto raw = bus_.read16(physical);
        value = sign_extend ? static_cast<std::uint64_t>(static_cast<std::int64_t>(
                                  std::bit_cast<std::int16_t>(raw))) : raw;
        break;
    }
    case 4: {
        const auto raw = bus_.read32(physical);
        value = sign_extend ? sign_extend32(raw) : raw;
        break;
    }
    case 8: value = bus_.read64(physical); break;
    default: return false;
    }
    if (width == 1 && sign_extend)
        value = static_cast<std::uint64_t>(static_cast<std::int64_t>(
            static_cast<std::int8_t>(value)));
    return true;
}

bool Cpu::store(std::uint32_t address, unsigned width, std::uint64_t value) {
    if ((width == 2 && (address & 1u)) || (width == 4 && (address & 3u)) ||
        (width == 8 && (address & 7u))) {
        raise(Exception::AddressErrorStore, address);
        return false;
    }

    const auto physical = physical_address(address);
    switch (width) {
    case 1: bus_.write8(physical, static_cast<std::uint8_t>(value)); break;
    case 2: bus_.write16(physical, static_cast<std::uint16_t>(value)); break;
    case 4: bus_.write32(physical, static_cast<std::uint32_t>(value)); break;
    case 8: bus_.write64(physical, value); break;
    default: return false;
    }
    return true;
}

bool Cpu::step() {
    if (halted_)
        return false;

    const auto instruction_pc = pc_;
    current_instruction_pc_ = instruction_pc;
    const auto instruction = bus_.read32(physical_address(instruction_pc));
    pc_ = next_pc_;
    next_pc_ += 4u;
    execute(instruction, instruction_pc);
    gpr_[0] = 0;
    return !halted_;
}

void Cpu::execute(std::uint32_t instruction, std::uint32_t instruction_pc) {
    const auto opcode = instruction >> 26;
    const auto rs = (instruction >> 21) & 31u;
    const auto rt = (instruction >> 16) & 31u;
    const auto rd = (instruction >> 11) & 31u;
    const auto shift = (instruction >> 6) & 31u;
    const auto function = instruction & 63u;
    const auto immediate = static_cast<std::uint16_t>(instruction);
    const auto simm = static_cast<std::int32_t>(std::bit_cast<std::int16_t>(immediate));
    const auto lhs = reg(rs);
    const auto rhs = reg(rt);
    const auto effective = static_cast<std::uint32_t>(lhs + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm)));

    switch (opcode) {
    case 0x00: // SPECIAL
        switch (function) {
        case 0x00: set_reg(rd, sign_extend32(static_cast<std::uint32_t>(rhs) << shift)); break; // SLL
        case 0x02: set_reg(rd, sign_extend32(static_cast<std::uint32_t>(rhs) >> shift)); break; // SRL
        case 0x03: set_reg(rd, sign_extend32(static_cast<std::uint32_t>(
                      std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(rhs)) >> shift))); break; // SRA
        case 0x04: set_reg(rd, sign_extend32(static_cast<std::uint32_t>(rhs) << (lhs & 31u))); break; // SLLV
        case 0x06: set_reg(rd, sign_extend32(static_cast<std::uint32_t>(rhs) >> (lhs & 31u))); break; // SRLV
        case 0x07: set_reg(rd, sign_extend32(static_cast<std::uint32_t>(
                      std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(rhs)) >> (lhs & 31u)))); break; // SRAV
        case 0x08: next_pc_ = static_cast<std::uint32_t>(lhs); break; // JR
        case 0x09: set_reg(rd, sign_extend32(instruction_pc + 8u)); next_pc_ = static_cast<std::uint32_t>(lhs); break; // JALR
        case 0x0A: if (rhs == 0) set_reg(rd, lhs); break; // MOVZ
        case 0x0B: if (rhs != 0) set_reg(rd, lhs); break; // MOVN
        case 0x0F: break; // SYNC: ordering is provided by the single-threaded interpreter
        case 0x10: set_reg(rd, hi_); break; // MFHI
        case 0x11: hi_ = lhs; break; // MTHI
        case 0x12: set_reg(rd, lo_); break; // MFLO
        case 0x13: lo_ = lhs; break; // MTLO
        case 0x14: set_reg(rd, rhs << (lhs & 63u)); break; // DSLLV
        case 0x16: set_reg(rd, rhs >> (lhs & 63u)); break; // DSRLV
        case 0x17: set_reg(rd, static_cast<std::uint64_t>(signed64(rhs) >> (lhs & 63u))); break; // DSRAV
        case 0x18: { // MULT
            const auto product = static_cast<std::int64_t>(std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(lhs))) *
                                 static_cast<std::int64_t>(std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(rhs)));
            lo_ = sign_extend32(static_cast<std::uint32_t>(product));
            hi_ = sign_extend32(static_cast<std::uint32_t>(static_cast<std::uint64_t>(product) >> 32));
            break;
        }
        case 0x19: { // MULTU
            const auto product = static_cast<std::uint64_t>(static_cast<std::uint32_t>(lhs)) *
                                 static_cast<std::uint64_t>(static_cast<std::uint32_t>(rhs));
            lo_ = sign_extend32(static_cast<std::uint32_t>(product));
            hi_ = sign_extend32(static_cast<std::uint32_t>(product >> 32));
            break;
        }
        case 0x1A: { // DIV
            const auto a = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(lhs));
            const auto b = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(rhs));
            if (b != 0) {
                if (a == std::numeric_limits<std::int32_t>::min() && b == -1) {
                    lo_ = sign_extend32(static_cast<std::uint32_t>(a));
                    hi_ = 0;
                } else {
                    lo_ = sign_extend32(static_cast<std::uint32_t>(a / b));
                    hi_ = sign_extend32(static_cast<std::uint32_t>(a % b));
                }
            }
            break;
        }
        case 0x1B: { // DIVU
            const auto a = static_cast<std::uint32_t>(lhs);
            const auto b = static_cast<std::uint32_t>(rhs);
            if (b != 0) {
                lo_ = sign_extend32(a / b);
                hi_ = sign_extend32(a % b);
            }
            break;
        }
        case 0x0C: raise(Exception::SystemCall); break; // SYSCALL
        case 0x0D: raise(Exception::Breakpoint); break; // BREAK
        case 0x20: case 0x22: { // ADD / SUB with overflow
            const auto a = static_cast<std::int64_t>(std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(lhs)));
            const auto b = static_cast<std::int64_t>(std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(rhs)));
            const auto result = function == 0x20 ? a + b : a - b;
            if (result < std::numeric_limits<std::int32_t>::min() ||
                result > std::numeric_limits<std::int32_t>::max()) {
                raise(Exception::ArithmeticOverflow);
                break;
            }
            set_reg(rd, sign_extend32(static_cast<std::uint32_t>(result)));
            break;
        }
        case 0x21: set_reg(rd, sign_extend32(static_cast<std::uint32_t>(lhs) + static_cast<std::uint32_t>(rhs))); break; // ADDU
        case 0x23: set_reg(rd, sign_extend32(static_cast<std::uint32_t>(lhs) - static_cast<std::uint32_t>(rhs))); break; // SUBU
        case 0x24: set_reg(rd, lhs & rhs); break;
        case 0x25: set_reg(rd, lhs | rhs); break;
        case 0x26: set_reg(rd, lhs ^ rhs); break;
        case 0x27: set_reg(rd, ~(lhs | rhs)); break;
        case 0x2A: set_reg(rd, signed64(lhs) < signed64(rhs)); break;
        case 0x2B: set_reg(rd, lhs < rhs); break;
        case 0x2D: set_reg(rd, lhs + rhs); break; // DADDU
        case 0x2F: set_reg(rd, lhs - rhs); break; // DSUBU
        case 0x38: set_reg(rd, rhs << shift); break; // DSLL
        case 0x3A: set_reg(rd, rhs >> shift); break; // DSRL
        case 0x3B: set_reg(rd, static_cast<std::uint64_t>(signed64(rhs) >> shift)); break; // DSRA
        case 0x3C: set_reg(rd, rhs << (shift + 32u)); break; // DSLL32
        case 0x3E: set_reg(rd, rhs >> (shift + 32u)); break; // DSRL32
        case 0x3F: set_reg(rd, static_cast<std::uint64_t>(signed64(rhs) >> (shift + 32u))); break; // DSRA32
        default: raise(Exception::ReservedInstruction); break;
        }
        break;

    case 0x01: { // REGIMM branches and branch-and-link variants
        const bool negative = signed64(lhs) < 0;
        const bool likely = (rt == 2u || rt == 3u || rt == 18u || rt == 19u);
        const bool link = (rt == 16u || rt == 17u || rt == 18u || rt == 19u);
        bool valid = true;
        bool take = false;
        switch (rt) {
        case 0: case 2: case 16: case 18: take = negative; break; // BLTZ*
        case 1: case 3: case 17: case 19: take = !negative; break; // BGEZ*
        default: valid = false; break;
        }
        if (!valid) { raise(Exception::ReservedInstruction); break; }
        if (link) set_reg(31, sign_extend32(instruction_pc + 8u));
        if (take) next_pc_ = instruction_pc + 4u + (static_cast<std::uint32_t>(simm) << 2);
        else if (likely) { pc_ = next_pc_; next_pc_ += 4u; }
        break;
    }
    case 0x02: // J
        next_pc_ = ((instruction_pc + 4u) & 0xF0000000u) | ((instruction & 0x03FFFFFFu) << 2);
        break;
    case 0x03: // JAL
        set_reg(31, sign_extend32(instruction_pc + 8u));
        next_pc_ = ((instruction_pc + 4u) & 0xF0000000u) | ((instruction & 0x03FFFFFFu) << 2);
        break;
    case 0x04: if (lhs == rhs) next_pc_ = instruction_pc + 4u + (static_cast<std::uint32_t>(simm) << 2); break;
    case 0x05: if (lhs != rhs) next_pc_ = instruction_pc + 4u + (static_cast<std::uint32_t>(simm) << 2); break;
    case 0x06: if (signed64(lhs) <= 0) next_pc_ = instruction_pc + 4u + (static_cast<std::uint32_t>(simm) << 2); break;
    case 0x07: if (signed64(lhs) > 0) next_pc_ = instruction_pc + 4u + (static_cast<std::uint32_t>(simm) << 2); break;
    case 0x08: { // ADDI: signed 32-bit operation, sign-extended to 64 bits
        const auto a = static_cast<std::int64_t>(
            std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(lhs)));
        const auto result = a + static_cast<std::int64_t>(simm);
        if (result < std::numeric_limits<std::int32_t>::min() ||
            result > std::numeric_limits<std::int32_t>::max()) {
            raise(Exception::ArithmeticOverflow);
            break;
        }
        set_reg(rt, sign_extend32(static_cast<std::uint32_t>(result)));
        break;
    }
    case 0x09: set_reg(rt, sign_extend32(static_cast<std::uint32_t>(lhs) + static_cast<std::uint32_t>(simm))); break; // ADDIU
    case 0x0A: set_reg(rt, signed64(lhs) < simm); break;
    case 0x0B: set_reg(rt, lhs < static_cast<std::uint64_t>(static_cast<std::int64_t>(simm))); break;
    case 0x0C: set_reg(rt, lhs & immediate); break;
    case 0x0D: set_reg(rt, lhs | immediate); break;
    case 0x0E: set_reg(rt, lhs ^ immediate); break;
    case 0x0F: set_reg(rt, sign_extend32(static_cast<std::uint32_t>(immediate) << 16)); break;
    case 0x14: // BEQL: annul the delay slot when not taken
        if (lhs == rhs) next_pc_ = instruction_pc + 4u + (static_cast<std::uint32_t>(simm) << 2);
        else { pc_ = next_pc_; next_pc_ += 4u; }
        break;
    case 0x15: // BNEL
        if (lhs != rhs) next_pc_ = instruction_pc + 4u + (static_cast<std::uint32_t>(simm) << 2);
        else { pc_ = next_pc_; next_pc_ += 4u; }
        break;
    case 0x18: { // DADDI
        const auto a = signed64(lhs);
        const auto b = static_cast<std::int64_t>(simm);
        if ((b > 0 && a > std::numeric_limits<std::int64_t>::max() - b) ||
            (b < 0 && a < std::numeric_limits<std::int64_t>::min() - b))
            raise(Exception::ArithmeticOverflow);
        else set_reg(rt, lhs + static_cast<std::uint64_t>(b));
        break;
    }
    case 0x19: set_reg(rt, lhs + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm))); break; // DADDIU
    case 0x20: { std::uint64_t v{}; if (load(effective, 1, v, true)) set_reg(rt, v); break; }
    case 0x21: { std::uint64_t v{}; if (load(effective, 2, v, true)) set_reg(rt, v); break; }
    case 0x23: { std::uint64_t v{}; if (load(effective, 4, v, true)) set_reg(rt, v); break; }
    case 0x24: { std::uint64_t v{}; if (load(effective, 1, v, false)) set_reg(rt, v); break; }
    case 0x25: { std::uint64_t v{}; if (load(effective, 2, v, false)) set_reg(rt, v); break; }
    case 0x27: { std::uint64_t v{}; if (load(effective, 4, v, false)) set_reg(rt, v); break; } // LWU
    case 0x27: { std::uint64_t v{}; if (load(effective, 4, v, false)) set_reg(rt, v); break; } // LWU
    case 0x2F: break; // CACHE: cache operation is modelled as a timing-neutral hint until cache hardware exists
    case 0x33: break; // PREF: prefetch hint; no architectural register result
    case 0x37: { std::uint64_t v{}; if (load(effective, 8, v, false)) set_reg(rt, v); break; } // LD
    case 0x1A: { // LDL: merge left, big-endian
        const auto aligned = effective & ~7u;
        const auto shift_bytes = effective & 7u;
        const auto memory = bus_.read64(physical_address(aligned));
        const auto keep_bits = shift_bytes * 8u;
        const auto mask = keep_bits == 0 ? 0ull : ((1ull << keep_bits) - 1ull);
        set_reg(rt, (reg(rt) & mask) | (memory << keep_bits));
        break;
    }
    case 0x1B: { // LDR: merge right, big-endian
        const auto aligned = effective & ~7u;
        const auto shift_bytes = effective & 7u;
        const auto memory = bus_.read64(physical_address(aligned));
        const auto bits = (7u - shift_bytes) * 8u;
        const auto mask = bits == 0 ? 0ull : (~0ull << bits);
        set_reg(rt, (reg(rt) & ~mask) | (memory >> bits));
        break;
    }
    case 0x22: { // LWL
        const auto aligned = effective & ~3u;
        const auto memory = bus_.read32(physical_address(aligned));
        const auto shift_bytes = effective & 3u;
        const auto bits = (3u - shift_bytes) * 8u;
        const auto mask = bits == 0 ? 0u : (~0u << bits);
        set_reg(rt, sign_extend32((static_cast<std::uint32_t>(reg(rt)) & ~mask) | (memory << bits)));
        break;
    }
    case 0x26: { // LWR
        const auto aligned = effective & ~3u;
        const auto memory = bus_.read32(physical_address(aligned));
        const auto shift_bytes = effective & 3u;
        const auto bits = shift_bytes * 8u;
        const auto mask = bits == 0 ? 0u : ((1u << bits) - 1u);
        set_reg(rt, sign_extend32((static_cast<std::uint32_t>(reg(rt)) & mask) | (memory >> bits)));
        break;
    }
    case 0x28: store(effective, 1, rhs); break;
    case 0x29: store(effective, 2, rhs); break;
    case 0x2B: store(effective, 4, rhs); break;
    case 0x2A: { // SWL
        const auto aligned = effective & ~3u;
        const auto shift_bytes = effective & 3u;
        const auto bits = (3u - shift_bytes) * 8u;
        const auto mask = bits == 0 ? 0u : (~0u << bits);
        const auto old = bus_.read32(physical_address(aligned));
        const auto merged = (old & ~mask) | (static_cast<std::uint32_t>(rhs) >> bits);
        bus_.write32(physical_address(aligned), merged);
        break;
    }
    case 0x2E: { // SWR
        const auto aligned = effective & ~3u;
        const auto shift_bytes = effective & 3u;
        const auto bits = shift_bytes * 8u;
        const auto mask = bits == 0 ? 0u : ((1u << bits) - 1u);
        const auto old = bus_.read32(physical_address(aligned));
        const auto merged = (old & mask) | (static_cast<std::uint32_t>(rhs) << bits);
        bus_.write32(physical_address(aligned), merged);
        break;
    }
    case 0x2C: { // SDL
        const auto aligned = effective & ~7u;
        const auto shift_bytes = effective & 7u;
        const auto bits = shift_bytes * 8u;
        const auto mask = bits == 0 ? 0ull : (~0ull << bits);
        const auto old = bus_.read64(physical_address(aligned));
        bus_.write64(physical_address(aligned), (old & ~mask) | (rhs >> bits));
        break;
    }
    case 0x2D: { // SDR
        const auto aligned = effective & ~7u;
        const auto shift_bytes = effective & 7u;
        const auto bits = (7u - shift_bytes) * 8u;
        const auto mask = bits == 0 ? 0ull : ((1ull << bits) - 1ull);
        const auto old = bus_.read64(physical_address(aligned));
        bus_.write64(physical_address(aligned), (old & mask) | (rhs << bits));
        break;
    }
    case 0x3F: store(effective, 8, rhs); break; // SD
    default: raise(Exception::ReservedInstruction); break;
    }
}

} // namespace jumbo64::emulation
