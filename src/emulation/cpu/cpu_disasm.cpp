#include "cpu_disasm.hpp"
#include <iomanip>
#include <sstream>
namespace jumbo64::emulation {
std::string CpuDisassembler::disassemble(std::uint32_t ins, std::uint64_t pc) {
    const auto op = ins >> 26, rs = (ins >> 21) & 31u, rt = (ins >> 16) & 31u;
    const auto rd = (ins >> 11) & 31u, sh = (ins >> 6) & 31u, fn = ins & 63u;
    const auto imm = static_cast<std::int16_t>(ins & 0xFFFFu);
    const auto target = ((pc + 4u) & 0xFFFFFFFFF0000000ull) | (static_cast<std::uint64_t>(ins & 0x03FFFFFFu) << 2);
    std::ostringstream out;
    auto r3 = [&](const char* name) { out << name << " r" << rd << ", r" << rs << ", r" << rt; };
    auto i3 = [&](const char* name) { out << name << " r" << rt << ", r" << rs << ", " << imm; };
    if (op == 0) {
        switch (fn) {
        case 0x00: out << "SLL r" << rd << ", r" << rt << ", " << sh; break;
        case 0x02: out << "SRL r" << rd << ", r" << rt << ", " << sh; break;
        case 0x03: out << "SRA r" << rd << ", r" << rt << ", " << sh; break;
        case 0x08: out << "JR r" << rs; break;
        case 0x09: out << "JALR r" << rd << ", r" << rs; break;
        case 0x0C: out << "SYSCALL"; break;
        case 0x0D: out << "BREAK"; break;
        case 0x10: out << "MFHI r" << rd; break;
        case 0x11: out << "MTHI r" << rs; break;
        case 0x12: out << "MFLO r" << rd; break;
        case 0x13: out << "MTLO r" << rs; break;
        case 0x20: r3("ADD"); break; case 0x21: r3("ADDU"); break;
        case 0x22: r3("SUB"); break; case 0x23: r3("SUBU"); break;
        case 0x24: r3("AND"); break; case 0x25: r3("OR"); break;
        case 0x26: r3("XOR"); break; case 0x27: r3("NOR"); break;
        case 0x2A: r3("SLT"); break; case 0x2B: r3("SLTU"); break;
        case 0x2C: r3("DADD"); break; case 0x2D: r3("DADDU"); break;
        case 0x2E: r3("DSUB"); break; case 0x2F: r3("DSUBU"); break;
        case 0x30: r3("TGE"); break; case 0x31: r3("TGEU"); break;
        case 0x32: r3("TLT"); break; case 0x33: r3("TLTU"); break;
        case 0x34: r3("TEQ"); break; case 0x36: r3("TNE"); break;
        case 0x38: out << "DSLL r" << rd << ", r" << rt << ", " << sh; break;
        case 0x3A: out << "DSRL r" << rd << ", r" << rt << ", " << sh; break;
        case 0x3B: out << "DSRA r" << rd << ", r" << rt << ", " << sh; break;
        default: out << "SPECIAL 0x" << std::hex << fn; break;
        }
    } else {
        switch (op) {
        case 0x01: out << "REGIMM r" << rs << ", " << imm; break;
        case 0x02: out << "J 0x" << std::hex << target; break;
        case 0x03: out << "JAL 0x" << std::hex << target; break;
        case 0x04: i3("BEQ"); break; case 0x05: i3("BNE"); break;
        case 0x06: out << "BLEZ r" << rs << ", " << imm; break;
        case 0x07: out << "BGTZ r" << rs << ", " << imm; break;
        case 0x08: i3("ADDI"); break; case 0x09: i3("ADDIU"); break;
        case 0x0A: i3("SLTI"); break; case 0x0B: i3("SLTIU"); break;
        case 0x0C: out << "ANDI r" << rt << ", r" << rs << ", 0x" << std::hex << (ins & 0xFFFFu); break;
        case 0x0D: out << "ORI r" << rt << ", r" << rs << ", 0x" << std::hex << (ins & 0xFFFFu); break;
        case 0x0E: out << "XORI r" << rt << ", r" << rs << ", 0x" << std::hex << (ins & 0xFFFFu); break;
        case 0x0F: out << "LUI r" << rt << ", 0x" << std::hex << (ins & 0xFFFFu); break;
        case 0x20: i3("LB"); break; case 0x21: i3("LH"); break; case 0x23: i3("LW"); break;
        case 0x24: i3("LBU"); break; case 0x25: i3("LHU"); break; case 0x27: i3("LWU"); break;
        case 0x28: i3("SB"); break; case 0x29: i3("SH"); break; case 0x2B: i3("SW"); break;
        case 0x30: i3("LL"); break; case 0x34: i3("LLD"); break;
        case 0x37: i3("LD"); break; case 0x38: i3("SC"); break; case 0x3C: i3("SCD"); break;
        case 0x3F: i3("SD"); break;
        default: out << "OP 0x" << std::hex << op << " (0x" << ins << ')'; break;
        }
    }
    return out.str();
}
}
