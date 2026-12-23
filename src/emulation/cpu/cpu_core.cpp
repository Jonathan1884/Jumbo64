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

struct Product128 { std::uint64_t high; std::uint64_t low; };
Product128 multiply_unsigned64(std::uint64_t a, std::uint64_t b) noexcept {
    const auto a0 = static_cast<std::uint32_t>(a);
    const auto a1 = a >> 32;
    const auto b0 = static_cast<std::uint32_t>(b);
    const auto b1 = b >> 32;
    const auto p0 = static_cast<std::uint64_t>(a0) * b0;
    const auto p1 = a1 * b0;
    const auto p2 = static_cast<std::uint64_t>(a0) * b1;
    const auto p3 = a1 * b1;
    const auto middle = (p0 >> 32) + static_cast<std::uint32_t>(p1) + static_cast<std::uint32_t>(p2);
    return {p3 + (p1 >> 32) + (p2 >> 32) + (middle >> 32),
            (middle << 32) | static_cast<std::uint32_t>(p0)};
}
Product128 multiply_signed64(std::uint64_t a, std::uint64_t b) noexcept {
    const bool negative = ((a >> 63) != 0) != ((b >> 63) != 0);
    const auto magnitude_a = (a >> 63) ? (0ull - a) : a;
    const auto magnitude_b = (b >> 63) ? (0ull - b) : b;
    auto product = multiply_unsigned64(magnitude_a, magnitude_b);
    if (negative) {
        product.low = ~product.low + 1u;
        product.high = ~product.high + (product.low == 0 ? 1u : 0u);
    }
    return product;
}

std::uint16_t byte_swap16(std::uint16_t v) noexcept {
    return static_cast<std::uint16_t>((v << 8) | (v >> 8));
}
std::uint32_t byte_swap32(std::uint32_t v) noexcept {
    return (v << 24) | ((v << 8) & 0x00FF0000u) | ((v >> 8) & 0x0000FF00u) | (v >> 24);
}
std::uint64_t byte_swap64(std::uint64_t v) noexcept {
    return (static_cast<std::uint64_t>(byte_swap32(static_cast<std::uint32_t>(v))) << 32) |
           byte_swap32(static_cast<std::uint32_t>(v >> 32));
}

} // namespace

Cpu::Cpu(SystemBus& bus) noexcept : bus_(bus), cache_(bus) {
    bus_.set_write_observer(this, [](void* context, std::uint32_t address) noexcept {
        auto* cpu = static_cast<Cpu*>(context);
        if (cpu->reservation_valid_ &&
            (address & ~0xFu) == (cpu->reservation_address_ & ~0xFu))
            cpu->reservation_valid_ = false;
    });
    reset();
}

Cpu::~Cpu() {
    bus_.clear_write_observer(this);
}

void Cpu::advance_clock(std::uint64_t cycles) {
    if (clock_callback_) {
        clock_callback_(clock_context_, cycles);
    } else {
        cp0_.advance_master_ticks(cycles * 2u);
    }
}

void Cpu::reset() noexcept {
    gpr_.fill(0);
    hi_ = 0;
    lo_ = 0;
    pc_ = 0xFFFFFFFFBFC00000ull;
    next_pc_ = 0xFFFFFFFFBFC00004ull;
    cp0_.reset();
    cache_.reset();
    fpu_.reset();
    call_stack_.clear();
    reservation_valid_ = false;
    reservation_address_ = 0;
    reservation_width_ = 0;
    current_delay_slot_ = false;
    next_is_delay_slot_ = false;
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

void Cpu::set_pc(std::uint64_t value) noexcept {
    pc_ = value;
    next_pc_ = value + 4u;
    next_is_delay_slot_ = false;
    current_delay_slot_ = false;
    clear_exception();
}

void Cpu::clear_exception() noexcept {
    exception_ = Exception::None;
    fault_pc_ = 0;
    bad_vaddr_ = 0;
    halted_ = false;
}

bool Cpu::translate(std::uint64_t address, CpuRegisters::Access access, std::uint32_t& physical, bool* cacheable) {
    const auto status = cp0_.status();
    cache_.set_isolation((status & (1ull << 16)) != 0, (status & (1ull << 17)) != 0);
    const auto result = cp0_.translate(address, access);
    switch (result.status) {
    case CpuRegisters::Translation::Success: physical = result.physical_address; if (cacheable) *cacheable = result.cacheable; return true;
    case CpuRegisters::Translation::Miss:
        raise(access == CpuRegisters::Access::Write ? Exception::TlbStore : Exception::TlbLoad, address, true, 0, result.extended_address);
        return false;
    case CpuRegisters::Translation::Invalid:
        raise(access == CpuRegisters::Access::Write ? Exception::TlbStore : Exception::TlbLoad, address);
        return false;
    case CpuRegisters::Translation::Modified: raise(Exception::TlbModified, address); return false;
    case CpuRegisters::Translation::AddressError:
        raise(access == CpuRegisters::Access::Fetch ? Exception::AddressErrorFetch :
              access == CpuRegisters::Access::Write ? Exception::AddressErrorStore : Exception::AddressErrorLoad, address);
        return false;
    }
    return false;
}

bool Cpu::load(std::uint64_t address, unsigned width, std::uint64_t& value, bool sign_extend) {
    if ((width == 2 && (address & 1u)) || (width == 4 && (address & 3u)) || (width == 8 && (address & 7u))) {
        raise(Exception::AddressErrorLoad, address); return false;
    }
    std::uint32_t p{};
    bool cached = true;
    if (!translate(address, CpuRegisters::Access::Read, p, &cached)) return false;
    const bool little = cp0_.data_is_little_endian();
    const auto lane = p ^ ((cp0_.reverse_endian_active() && width == 1) ? 3u :
                         (cp0_.reverse_endian_active() && width == 2) ? 2u : 0u);
    switch (width) {
    case 1: value = cached ? cache_.read8(lane) : bus_.read8(lane); break;
    case 2: {
        auto v = cached ? cache_.read16(lane) : bus_.read16(lane);
        if (little) v = byte_swap16(v);
        value = sign_extend ? static_cast<std::uint64_t>(static_cast<std::int64_t>(std::bit_cast<std::int16_t>(v))) : v;
        break;
    }
    case 4: {
        auto v = cached ? cache_.read32(lane) : bus_.read32(lane);
        if (little) v = byte_swap32(v);
        value = sign_extend ? sign_extend32(v) : v;
        break;
    }
    case 8: {
        auto v = cached ? cache_.read64(lane) : bus_.read64(lane);
        if (little) v = byte_swap64(v);
        value = v;
        break;
    }
    default: return false;
    }
    if (width == 1 && sign_extend)
        value = static_cast<std::uint64_t>(static_cast<std::int64_t>(std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(value))));
    return true;
}

bool Cpu::store(std::uint64_t address, unsigned width, std::uint64_t value) {
    if ((width == 2 && (address & 1u)) || (width == 4 && (address & 3u)) || (width == 8 && (address & 7u))) {
        raise(Exception::AddressErrorStore, address); return false;
    }
    std::uint32_t p{};
    bool cached = true;
    if (!translate(address, CpuRegisters::Access::Write, p, &cached)) return false;
    if (reservation_valid_ && ((p & ~0xFu) == (reservation_address_ & ~0xFu))) reservation_valid_ = false;
    const bool little = cp0_.data_is_little_endian();
    const auto lane = p ^ ((cp0_.reverse_endian_active() && width == 1) ? 3u :
                         (cp0_.reverse_endian_active() && width == 2) ? 2u : 0u);
    if (little && width == 2) value = byte_swap16(static_cast<std::uint16_t>(value));
    if (little && width == 4) value = byte_swap32(static_cast<std::uint32_t>(value));
    if (little && width == 8) value = byte_swap64(value);
    switch (width) {
    case 1: if (cached) cache_.write8(lane, static_cast<std::uint8_t>(value)); else bus_.write8(lane, static_cast<std::uint8_t>(value)); break;
    case 2: if (cached) cache_.write16(lane, static_cast<std::uint16_t>(value)); else bus_.write16(lane, static_cast<std::uint16_t>(value)); break;
    case 4: if (cached) cache_.write32(lane, static_cast<std::uint32_t>(value)); else bus_.write32(lane, static_cast<std::uint32_t>(value)); break;
    case 8: if (cached) cache_.write64(lane, value); else bus_.write64(lane, value); break;
    default: return false;
    }
    return true;
}

void Cpu::raise(Exception exception, std::uint64_t bad_address, bool tlb_refill,
                 std::uint8_t coprocessor, bool extended_refill) noexcept {
    // An exception cancels any delay-slot state tentatively scheduled by the
    // instruction decoder. The handler must always begin outside a delay slot.
    next_is_delay_slot_ = false;
    exception_ = exception;
    reservation_valid_ = false;
    fault_pc_ = current_instruction_pc_;
    bad_vaddr_ = bad_address;
    std::uint8_t code = 10;
    switch (exception) {
    case Exception::Interrupt: code=0; break;
    case Exception::TlbModified: code=1; break;
    case Exception::TlbLoad: code=2; break;
    case Exception::TlbStore: code=3; break;
    case Exception::AddressErrorLoad: case Exception::AddressErrorFetch: code=4; break;
    case Exception::AddressErrorStore: code=5; break;
    case Exception::SystemCall: code=8; break;
    case Exception::Breakpoint: code=9; break;
    case Exception::Trap: code=13; break;
    case Exception::ReservedInstruction: code=10; break;
    case Exception::CoprocessorUnusable: code=11; break;
    case Exception::FloatingPoint: code=15; break;
    case Exception::ArithmeticOverflow: code=12; break;
    case Exception::None: return;
    }
    const bool was_exl = cp0_.exception_level();
    cp0_.enter_exception(code, current_instruction_pc_, current_delay_slot_, bad_address, coprocessor);
    const bool refill = tlb_refill && !was_exl;
    const bool bev = (cp0_.status() & (1ull << 22)) != 0;
    const bool kernel_64 = (cp0_.status() & (1ull << 7)) != 0; // Status.KX.
    const auto base = bev ? 0xFFFFFFFFBFC00000ull : 0xFFFFFFFF80000000ull;
    const std::uint64_t vector_offset = refill
        ? (bev ? ((kernel_64 || extended_refill) ? 0x280ull : 0x200ull) : ((kernel_64 || extended_refill) ? 0x80ull : 0x00ull))
        : (bev ? 0x380ull : 0x180ull);
    pc_ = base + vector_offset;
    next_pc_ = pc_ + 4u;
    // Architectural exceptions redirect execution; they do not halt the
    // processor. The caller can inspect exception_ while execution continues
    // at the selected handler vector.
}

bool Cpu::step() {
    if (halted_)
        return false;

    // In 32-bit addressing modes, canonicalize a zero-extended address with
    // bit 31 set to the required 64-bit sign-extended form.
    if (!cp0_.is_64bit_addressing_enabled()) {
        const auto canonicalize = [](std::uint64_t address) noexcept {
            return (address >> 32) == 0 && (address & 0x80000000ull) != 0
                ? sign_extend32(static_cast<std::uint32_t>(address)) : address;
        };
        pc_ = canonicalize(pc_);
        next_pc_ = canonicalize(next_pc_);
        delay_slot_pc_ = canonicalize(delay_slot_pc_);
    }

    const auto instruction_pc = pc_;
    current_instruction_pc_ = instruction_pc;
    current_delay_slot_ = next_is_delay_slot_;
    next_is_delay_slot_ = false;
    if ((instruction_pc & 3u) != 0) {
        raise(Exception::AddressErrorFetch, instruction_pc);
        advance_clock();
        return !halted_;
    }
    if (cp0_.interrupts_enabled() && (cp0_.cause() & cp0_.status() & 0xFF00ull) != 0) {
        raise(Exception::Interrupt);
        advance_clock();
        return !halted_;
    }
    std::uint32_t physical{};
    bool cached = true;
    if (!translate(instruction_pc, CpuRegisters::Access::Fetch, physical, &cached)) {
        advance_clock();
        return !halted_;
    }
    auto instruction = cached ? cache_.fetch32(physical) : bus_.read32(physical);
    if (cp0_.instruction_is_little_endian()) instruction = byte_swap32(instruction);
    pc_ = next_pc_;
    next_pc_ += 4u;
    execute(instruction, instruction_pc);
    advance_clock();
    return !halted_;
}

void Cpu::execute(std::uint32_t instruction, std::uint64_t instruction_pc) {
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
    auto effective = lhs + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm));
    if (!cp0_.is_64bit_addressing_enabled() && (effective >> 32) == 0 &&
        (effective & 0x80000000ull) != 0)
        effective = sign_extend32(static_cast<std::uint32_t>(effective));

    const bool control_transfer =
        (opcode == 0x01u && (rt <= 3u || (rt >= 16u && rt <= 19u))) || opcode == 0x02u || opcode == 0x03u ||
        (opcode >= 0x04u && opcode <= 0x07u) ||
        opcode == 0x14u || opcode == 0x15u || opcode == 0x16u || opcode == 0x17u ||
        (opcode == 0x11u && rs == 8u) ||
        (opcode == 0x00u && (function == 0x08u || function == 0x09u));
    if (control_transfer) next_is_delay_slot_ = true;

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
        case 0x08: call_stack_.on_return(lhs); next_pc_ = lhs; next_is_delay_slot_ = true; break; // JR
        case 0x09: set_reg(rd, instruction_pc + 8u); if (rd != 0u) call_stack_.on_call(instruction_pc, instruction_pc + 8u, lhs); next_pc_ = lhs; break; // JALR
        case 0x0A: if (rhs == 0) set_reg(rd, lhs); break; // MOVZ
        case 0x0B: if (rhs != 0) set_reg(rd, lhs); break; // MOVN
        case 0x0F: break; // SYNC: the core and bus are single-threaded, so no host fence is needed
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
        case 0x30: if (signed64(lhs) >= signed64(rhs)) raise(Exception::Trap); break; // TGE
        case 0x31: if (lhs >= rhs) raise(Exception::Trap); break; // TGEU
        case 0x32: if (signed64(lhs) < signed64(rhs)) raise(Exception::Trap); break; // TLT
        case 0x33: if (lhs < rhs) raise(Exception::Trap); break; // TLTU
        case 0x34: if (lhs == rhs) raise(Exception::Trap); break; // TEQ
        case 0x36: if (lhs != rhs) raise(Exception::Trap); break; // TNE
        case 0x0C: raise(Exception::SystemCall); break; // SYSCALL
        case 0x0D: raise(Exception::Breakpoint); break; // BREAK
        case 0x1C: { const auto p=multiply_signed64(lhs,rhs); hi_=p.high; lo_=p.low; break; } // DMULT
        case 0x1D: { const auto p=multiply_unsigned64(lhs,rhs); hi_=p.high; lo_=p.low; break; } // DMULTU
        case 0x1E: { // DDIV
            const auto a=signed64(lhs), b=signed64(rhs);
            if (b != 0) {
                if (a == std::numeric_limits<std::int64_t>::min() && b == -1) { lo_=static_cast<std::uint64_t>(a); hi_=0; }
                else { lo_=static_cast<std::uint64_t>(a / b); hi_=static_cast<std::uint64_t>(a % b); }
            }
            break;
        }
        case 0x1F: if (rhs != 0) { lo_=lhs/rhs; hi_=lhs%rhs; } break; // DDIVU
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
        case 0x2C: { // DADD
            const auto a=signed64(lhs), b=signed64(rhs);
            if ((b > 0 && a > std::numeric_limits<std::int64_t>::max() - b) ||
                (b < 0 && a < std::numeric_limits<std::int64_t>::min() - b))
                raise(Exception::ArithmeticOverflow);
            else set_reg(rd, lhs + rhs);
            break;
        }
        case 0x2D: set_reg(rd, lhs + rhs); break; // DADDU
        case 0x2E: { // DSUB
            const auto a=signed64(lhs), b=signed64(rhs);
            if ((b < 0 && a > std::numeric_limits<std::int64_t>::max() + b) ||
                (b > 0 && a < std::numeric_limits<std::int64_t>::min() + b))
                raise(Exception::ArithmeticOverflow);
            else set_reg(rd, lhs - rhs);
            break;
        }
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
        case 8: if (signed64(lhs) >= simm) raise(Exception::Trap); break; // TGEI
        case 9: if (lhs >= static_cast<std::uint64_t>(static_cast<std::int64_t>(simm))) raise(Exception::Trap); break; // TGEIU
        case 10: if (signed64(lhs) < simm) raise(Exception::Trap); break; // TLTI
        case 11: if (lhs < static_cast<std::uint64_t>(static_cast<std::int64_t>(simm))) raise(Exception::Trap); break; // TLTIU
        case 12: if (lhs == static_cast<std::uint64_t>(static_cast<std::int64_t>(simm))) raise(Exception::Trap); break; // TEQI
        case 14: if (lhs != static_cast<std::uint64_t>(static_cast<std::int64_t>(simm))) raise(Exception::Trap); break; // TNEI
        default: valid = false; break;
        }
        if (!valid) { raise(Exception::ReservedInstruction); break; }
        if (rt >= 8u && rt <= 14u) break; // Trap-immediate encodings are not branches.
        if (take) {
            if (link) { set_reg(31, instruction_pc + 8u); call_stack_.on_call(instruction_pc, instruction_pc + 8u, instruction_pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm) * 4)); }
            next_pc_ = instruction_pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm) * 4); next_is_delay_slot_ = true;
        } else if (likely) {
            pc_ = next_pc_;
            next_pc_ += 4u;
            next_is_delay_slot_ = false;
        }
        break;
    }
    case 0x02: // J
        next_pc_ = ((instruction_pc + 4u) & 0xFFFFFFFFF0000000ull) | (static_cast<std::uint64_t>(instruction & 0x03FFFFFFu) << 2); next_is_delay_slot_ = true;
        break;
    case 0x03: { // JAL
        set_reg(31, instruction_pc + 8u);
        const auto target = ((instruction_pc + 4u) & 0xFFFFFFFFF0000000ull) | (static_cast<std::uint64_t>(instruction & 0x03FFFFFFu) << 2);
        call_stack_.on_call(instruction_pc, instruction_pc + 8u, target);
        next_pc_ = target; next_is_delay_slot_ = true;
        break;
    }
    case 0x04: if (lhs == rhs) { next_pc_ = instruction_pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm) * 4); next_is_delay_slot_ = true; } break;
    case 0x05: if (lhs != rhs) { next_pc_ = instruction_pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm) * 4); next_is_delay_slot_ = true; } break;
    case 0x06:
        if (rt != 0u) { raise(Exception::ReservedInstruction); break; }
        if (signed64(lhs) <= 0) next_pc_ = instruction_pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm) * 4);
        break;
    case 0x07:
        if (rt != 0u) { raise(Exception::ReservedInstruction); break; }
        if (signed64(lhs) > 0) next_pc_ = instruction_pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm) * 4);
        break;
    case 0x16: // BLEZL: annul the delay slot when not taken
        if (rt != 0u) { raise(Exception::ReservedInstruction); break; }
        if (signed64(lhs) <= 0) next_pc_ = instruction_pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm) * 4);
        else { pc_ = next_pc_; next_pc_ += 4u; next_is_delay_slot_ = false; }
        break;
    case 0x17: // BGTZL
        if (rt != 0u) { raise(Exception::ReservedInstruction); break; }
        if (signed64(lhs) > 0) next_pc_ = instruction_pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm) * 4);
        else { pc_ = next_pc_; next_pc_ += 4u; next_is_delay_slot_ = false; }
        break;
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
    case 0x12: // COP2 is not implemented by the VR4300.
        raise(Exception::CoprocessorUnusable, 0, false, 2);
        break;
    case 0x13: // COP3 is not implemented by the VR4300.
        raise(Exception::CoprocessorUnusable, 0, false, 3);
        break;
    case 0x11: { // COP1: VR4300 floating-point unit
        if ((cp0_.status() & (1ull << 29)) == 0) { raise(Exception::CoprocessorUnusable, 0, false, 1); break; }
        const bool fr = (cp0_.status() & (1ull << 26)) != 0;
        switch (rs) {
        case 0x00: set_reg(rt, sign_extend32(fpu_.read_single(static_cast<std::uint8_t>(rd), fr))); break; // MFC1
        case 0x01: // DMFC1
            if (!fr && (rd & 1u)) raise(Exception::ReservedInstruction);
            else set_reg(rt, fpu_.read_double(static_cast<std::uint8_t>(rd), fr));
            break;
        case 0x02: set_reg(rt, sign_extend32(fpu_.read_control(static_cast<std::uint8_t>(rd)))); break; // CFC1
        case 0x04: fpu_.write_single(static_cast<std::uint8_t>(rd), fr, static_cast<std::uint32_t>(rhs)); break; // MTC1
        case 0x05: // DMTC1
            if (!fr && (rd & 1u)) raise(Exception::ReservedInstruction);
            else fpu_.write_double(static_cast<std::uint8_t>(rd), fr, rhs);
            break;
        case 0x06: // CTC1
            fpu_.write_control(static_cast<std::uint8_t>(rd), static_cast<std::uint32_t>(rhs));
            if (fpu_.exception_enabled()) raise(Exception::FloatingPoint);
            break;
        case 0x08: { // BC1F/T and likely variants
            const bool likely = (rt & 2u) != 0;
            const bool branch_true = (rt & 1u) != 0;
            const bool take = fpu_.condition() == branch_true;
            if (take) { next_pc_ = instruction_pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm) * 4); next_is_delay_slot_ = true; }
            else if (likely) { pc_ = next_pc_; next_pc_ += 4u; next_is_delay_slot_ = false; }
            break;
        }
        case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15:
        case 0x16: case 0x17: case 0x18: case 0x19: case 0x1A: case 0x1B:
        case 0x1C: case 0x1D: case 0x1E: case 0x1F: {
            if (!fpu_.execute(instruction, fr)) {
                raise(Exception::ReservedInstruction);
            } else {
                const bool move = (rs == 0x10u || rs == 0x11u) && function == 0x06u;
                if (!move && fpu_.exception_enabled()) raise(Exception::FloatingPoint);
            }
            break;
        }
        default: raise(Exception::ReservedInstruction); break;
        }
        break;
    }
    case 0x10: { // COP0: system control, TLB and exception return
        const auto cop_rs = rs;
        const auto status = cp0_.status();
        const auto ksu = (status >> 3) & 3u;
        const bool kernel_mode = (status & ((1ull << 1) | (1ull << 2))) != 0 || ksu == 0u;
        const bool cu0 = (status & (1ull << 28)) != 0;
        if (!kernel_mode && !cu0) {
            raise(Exception::CoprocessorUnusable, 0, false, 0);
            break;
        }
        if (cop_rs == 0x00u) { // MFC0
            set_reg(rt, sign_extend32(static_cast<std::uint32_t>(cp0_.read(static_cast<std::uint8_t>(rd)))));
        } else if (cop_rs == 0x01u) { // DMFC0
            set_reg(rt, cp0_.read(static_cast<std::uint8_t>(rd)));
        } else if (cop_rs == 0x04u) { // MTC0
            cp0_.write(static_cast<std::uint8_t>(rd), sign_extend32(static_cast<std::uint32_t>(rhs)));
        } else if (cop_rs == 0x05u) { // DMTC0
            cp0_.write(static_cast<std::uint8_t>(rd), rhs);
        } else if (cop_rs == 0x10u) {
            switch (function) {
            case 0x01: cp0_.tlb_read(); break;       // TLBR
            case 0x02: cp0_.tlb_write_indexed(); break; // TLBWI
            case 0x06: cp0_.tlb_write_random(); break;  // TLBWR
            case 0x08: cp0_.tlb_probe(); break;      // TLBP
            case 0x18: { // ERET
                const auto status = cp0_.read(12);
                if ((status & 4u) != 0) {
                    pc_ = cp0_.read(30);
                    cp0_.write(12, status & ~4ull);
                } else {
                    pc_ = cp0_.epc();
                    cp0_.write(12, status & ~2ull);
                }
                next_pc_ = pc_ + 4u;
                next_is_delay_slot_ = false;
                exception_ = Exception::None;
                halted_ = false;
                break;
            }
            default: raise(Exception::ReservedInstruction); break;
            }
        } else {
            raise(Exception::ReservedInstruction);
        }
        break;
    }
    case 0x14: // BEQL: annul the delay slot when not taken
        if (lhs == rhs) next_pc_ = instruction_pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm) * 4);
        else { pc_ = next_pc_; next_pc_ += 4u; next_is_delay_slot_ = false; }
        break;
    case 0x15: // BNEL
        if (lhs != rhs) next_pc_ = instruction_pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(simm) * 4);
        else { pc_ = next_pc_; next_pc_ += 4u; next_is_delay_slot_ = false; }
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
    case 0x32: // LWC2: report the absent coprocessor, not a generic RI.
    case 0x36: // LDC2
    case 0x3A: // SWC2
    case 0x3E: // SDC2
        raise(Exception::CoprocessorUnusable, 0, false, 2);
        break;
    case 0x31: { // LWC1
        if ((cp0_.status() & (1ull << 29)) == 0) { raise(Exception::CoprocessorUnusable, 0, false, 1); break; }
        std::uint64_t v{}; if (load(effective, 4, v, false)) fpu_.write_single(static_cast<std::uint8_t>(rt), (cp0_.status() & (1ull << 26)) != 0, static_cast<std::uint32_t>(v));
        break;
    }
    case 0x35: { // LDC1
        if ((cp0_.status() & (1ull << 29)) == 0) { raise(Exception::CoprocessorUnusable, 0, false, 1); break; }
        if ((cp0_.status() & (1ull << 26)) == 0 && (rt & 1u)) { raise(Exception::ReservedInstruction); break; }
        std::uint64_t v{}; if (load(effective, 8, v, false)) fpu_.write_double(static_cast<std::uint8_t>(rt), (cp0_.status() & (1ull << 26)) != 0, v);
        break;
    }
    case 0x39: { // SWC1
        if ((cp0_.status() & (1ull << 29)) == 0) { raise(Exception::CoprocessorUnusable, 0, false, 1); break; }
        (void)store(effective, 4, fpu_.read_single(static_cast<std::uint8_t>(rt), (cp0_.status() & (1ull << 26)) != 0)); break;
    }
    case 0x3D: { // SDC1
        if ((cp0_.status() & (1ull << 29)) == 0) { raise(Exception::CoprocessorUnusable, 0, false, 1); break; }
        if ((cp0_.status() & (1ull << 26)) == 0 && (rt & 1u)) { raise(Exception::ReservedInstruction); break; }
        (void)store(effective, 8, fpu_.read_double(static_cast<std::uint8_t>(rt), (cp0_.status() & (1ull << 26)) != 0)); break;
    }
    case 0x30: // LL
    case 0x34: { // LLD
        const unsigned width = opcode == 0x30u ? 4u : 8u;
        std::uint64_t value{};
        if (load(effective, width, value, width == 4u)) {
            std::uint32_t physical{};
            bool cacheable{};
            if (translate(effective, CpuRegisters::Access::Read, physical, &cacheable)) {
                set_reg(rt, value);
                reservation_valid_ = true;
                cp0_.set_lladdr(physical);
                reservation_address_ = physical;
                reservation_width_ = width;
            }
        }
        break;
    }
    case 0x38: // SC
    case 0x3C: { // SCD
        const unsigned width = opcode == 0x38u ? 4u : 8u;
        if ((effective & (width - 1u)) != 0) {
            raise(Exception::AddressErrorStore, effective);
            break;
        }
        std::uint32_t physical{};
        bool cacheable{};
        if (!translate(effective, CpuRegisters::Access::Write, physical, &cacheable)) {
            reservation_valid_ = false;
            break;
        }
        const bool success = reservation_valid_ &&
            reservation_address_ == physical && reservation_width_ == width;
        reservation_valid_ = false;
        if (success && !store(effective, width, rhs)) break;
        set_reg(rt, width == 4u ? sign_extend32(success ? 1u : 0u) : (success ? 1u : 0u));
        break;
    }
    case 0x2F: { // CACHE
        std::uint32_t p{};
        if (translate(effective, CpuRegisters::Access::Read, p)) {
            auto tag_lo = static_cast<std::uint32_t>(cp0_.read(28));
            cache_.operate(static_cast<std::uint8_t>(rt), p, &tag_lo);
            cp0_.write(28, tag_lo);
        }
        break;
    }
    case 0x33: break; // PREF is an implementation-dependent hint; safely ignored until cache prefetch timing exists
    case 0x37: { std::uint64_t v{}; if (load(effective, 8, v, false)) set_reg(rt, v); break; } // LD
    case 0x1A: { // LDL
        const auto aligned = effective & ~7ull;
        std::uint64_t memory{};
        if (load(aligned, 8, memory, false)) {
            const bool little = cp0_.data_is_little_endian();
            const auto offset = static_cast<unsigned>(effective & 7u);
            const auto shift_bits = (little ? 7u - offset : offset) * 8u;
            const auto preserve = shift_bits == 0 ? 0ull : ((1ull << shift_bits) - 1ull);
            set_reg(rt, (reg(rt) & preserve) | (memory << shift_bits));
        }
        break;
    }
    case 0x1B: { // LDR
        const auto aligned = effective & ~7ull;
        std::uint64_t memory{};
        if (load(aligned, 8, memory, false)) {
            const bool little = cp0_.data_is_little_endian();
            const auto offset = static_cast<unsigned>(effective & 7u);
            const auto shift_bits = (little ? offset : 7u - offset) * 8u;
            const auto preserve = shift_bits == 0 ? 0ull : (~0ull << (64u - shift_bits));
            set_reg(rt, (reg(rt) & preserve) | (memory >> shift_bits));
        }
        break;
    }
    case 0x22: { // LWL
        const auto aligned = effective & ~3ull;
        std::uint64_t memory{};
        if (load(aligned, 4, memory, false)) {
            const bool little = cp0_.data_is_little_endian();
            const auto offset = static_cast<unsigned>(effective & 3u);
            const auto shift_bits = (little ? 3u - offset : offset) * 8u;
            const auto preserve = shift_bits == 0 ? 0u : ((1u << shift_bits) - 1u);
            const auto merged = (static_cast<std::uint32_t>(reg(rt)) & preserve) |
                                (static_cast<std::uint32_t>(memory) << shift_bits);
            set_reg(rt, sign_extend32(merged));
        }
        break;
    }
    case 0x26: { // LWR
        const auto aligned = effective & ~3ull;
        std::uint64_t memory{};
        if (load(aligned, 4, memory, false)) {
            const bool little = cp0_.data_is_little_endian();
            const auto offset = static_cast<unsigned>(effective & 3u);
            const auto shift_bits = (little ? offset : 3u - offset) * 8u;
            const auto preserve = shift_bits == 0 ? 0u : (~0u << (32u - shift_bits));
            const auto merged = (static_cast<std::uint32_t>(reg(rt)) & preserve) |
                                (static_cast<std::uint32_t>(memory) >> shift_bits);
            set_reg(rt, sign_extend32(merged));
        }
        break;
    }
    case 0x28: (void)store(effective, 1, rhs); break;
    case 0x29: (void)store(effective, 2, rhs); break;
    case 0x2B: (void)store(effective, 4, rhs); break;
    case 0x2A: { // SWL
        const auto aligned = effective & ~3ull;
        std::uint64_t old{};
        if (load(aligned, 4, old, false)) {
            const bool little = cp0_.data_is_little_endian();
            const auto offset = static_cast<unsigned>(effective & 3u);
            const auto shift_bits = (little ? 3u - offset : offset) * 8u;
            const auto preserve = shift_bits == 0 ? 0u : (~0u << (32u - shift_bits));
            const auto merged = (static_cast<std::uint32_t>(old) & preserve) |
                                (static_cast<std::uint32_t>(rhs) >> shift_bits);
            (void)store(aligned, 4, merged);
        }
        break;
    }
    case 0x2E: { // SWR
        const auto aligned = effective & ~3ull;
        std::uint64_t old{};
        if (load(aligned, 4, old, false)) {
            const bool little = cp0_.data_is_little_endian();
            const auto offset = static_cast<unsigned>(effective & 3u);
            if (little) {
                const auto shift_bits = offset * 8u;
                const auto preserve = shift_bits == 0 ? 0u : ((1u << shift_bits) - 1u);
                const auto merged = (static_cast<std::uint32_t>(old) & preserve) |
                                    (static_cast<std::uint32_t>(rhs) << shift_bits);
                (void)store(aligned, 4, merged);
            } else {
                const auto shift_bits = (3u - offset) * 8u;
                const auto preserve = shift_bits == 0 ? 0u : ((1u << shift_bits) - 1u);
                const auto merged = (static_cast<std::uint32_t>(old) & preserve) |
                                    (static_cast<std::uint32_t>(rhs) << shift_bits);
                (void)store(aligned, 4, merged);
            }
        }
        break;
    }
    case 0x2C: { // SDL
        const auto aligned = effective & ~7ull;
        std::uint64_t old{};
        if (load(aligned, 8, old, false)) {
            const bool little = cp0_.data_is_little_endian();
            const auto offset = static_cast<unsigned>(effective & 7u);
            const auto shift_bits = (little ? 7u - offset : offset) * 8u;
            const auto preserve = shift_bits == 0 ? 0ull : (~0ull << (64u - shift_bits));
            (void)store(aligned, 8, (old & preserve) | (rhs >> shift_bits));
        }
        break;
    }
    case 0x2D: { // SDR
        const auto aligned = effective & ~7ull;
        std::uint64_t old{};
        if (load(aligned, 8, old, false)) {
            const bool little = cp0_.data_is_little_endian();
            const auto offset = static_cast<unsigned>(effective & 7u);
            if (little) {
                const auto shift_bits = offset * 8u;
                const auto preserve = shift_bits == 0 ? 0ull : ((1ull << shift_bits) - 1ull);
                (void)store(aligned, 8, (old & preserve) | (rhs << shift_bits));
            } else {
                const auto shift_bits = (7u - offset) * 8u;
                const auto preserve = shift_bits == 0 ? 0ull : ((1ull << shift_bits) - 1ull);
                (void)store(aligned, 8, (old & preserve) | (rhs << shift_bits));
            }
        }
        break;
    }
    case 0x3F: (void)store(effective, 8, rhs); break; // SD
    default: raise(Exception::ReservedInstruction); break;
    }
}

} // namespace jumbo64::emulation
