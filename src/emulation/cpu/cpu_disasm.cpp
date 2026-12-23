#include "cpu_disasm.hpp"

#include <bit>
#include <iomanip>
#include <sstream>

namespace jumbo64::emulation {
namespace {
const char* fp_format(std::uint32_t fmt) noexcept {
    switch (fmt) {
    case 16: return "S";
    case 17: return "D";
    case 20: return "W";
    case 21: return "L";
    default: return "?";
    }
}
}

std::string CpuDisassembler::disassemble(std::uint32_t ins, std::uint64_t pc) {
    const auto op = ins >> 26;
    const auto rs = (ins >> 21) & 31u;
    const auto rt = (ins >> 16) & 31u;
    const auto rd = (ins >> 11) & 31u;
    const auto fd = (ins >> 6) & 31u;
    const auto sh = (ins >> 6) & 31u;
    const auto fn = ins & 63u;
    const auto imm = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(ins));
    const auto branch_target = pc + 4u + static_cast<std::uint64_t>(static_cast<std::int64_t>(imm) * 4);
    const auto jump_target = ((pc + 4u) & 0xFFFFFFFFF0000000ull) |
                             (static_cast<std::uint64_t>(ins & 0x03FFFFFFu) << 2);
    std::ostringstream out;
    auto r3 = [&](const char* name) { out << name << " r" << rd << ", r" << rs << ", r" << rt; };
    auto i3 = [&](const char* name) { out << name << " r" << rt << ", r" << rs << ", " << imm; };
    auto mem = [&](const char* name) { out << name << " r" << rt << ", " << imm << "(r" << rs << ')'; };
    auto branch = [&](const char* name) { out << name << " r" << rs << ", r" << rt << ", 0x" << std::hex << branch_target; };

    if (op == 0u) {
        switch (fn) {
        case 0x00: out << "SLL r" << rd << ", r" << rt << ", " << sh; break;
        case 0x02: out << "SRL r" << rd << ", r" << rt << ", " << sh; break;
        case 0x03: out << "SRA r" << rd << ", r" << rt << ", " << sh; break;
        case 0x04: r3("SLLV"); break; case 0x06: r3("SRLV"); break; case 0x07: r3("SRAV"); break;
        case 0x08: out << "JR r" << rs; break;
        case 0x09: out << "JALR r" << rd << ", r" << rs; break;
        case 0x0A: out << "MOVZ r" << rd << ", r" << rs << ", r" << rt; break;
        case 0x0B: out << "MOVN r" << rd << ", r" << rs << ", r" << rt; break;
        case 0x0C: out << "SYSCALL"; break; case 0x0D: out << "BREAK"; break;
        case 0x0F: out << "SYNC"; break;
        case 0x10: out << "MFHI r" << rd; break; case 0x11: out << "MTHI r" << rs; break;
        case 0x12: out << "MFLO r" << rd; break; case 0x13: out << "MTLO r" << rs; break;
        case 0x14: r3("DSLLV"); break; case 0x16: r3("DSRLV"); break; case 0x17: r3("DSRAV"); break;
        case 0x18: r3("MULT"); break; case 0x19: r3("MULTU"); break;
        case 0x1A: r3("DIV"); break; case 0x1B: r3("DIVU"); break;
        case 0x1C: r3("DMULT"); break; case 0x1D: r3("DMULTU"); break;
        case 0x1E: r3("DDIV"); break; case 0x1F: r3("DDIVU"); break;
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
        case 0x3C: out << "DSLL32 r" << rd << ", r" << rt << ", " << sh; break;
        case 0x3E: out << "DSRL32 r" << rd << ", r" << rt << ", " << sh; break;
        case 0x3F: out << "DSRA32 r" << rd << ", r" << rt << ", " << sh; break;
        default: out << "SPECIAL 0x" << std::hex << fn; break;
        }
    } else {
        switch (op) {
        case 0x01: {
            const char* name = "REGIMM";
            switch (rt) {
            case 0: name="BLTZ"; break; case 1: name="BGEZ"; break;
            case 2: name="BLTZL"; break; case 3: name="BGEZL"; break;
            case 8: name="TGEI"; break; case 9: name="TGEIU"; break;
            case 10: name="TLTI"; break; case 11: name="TLTIU"; break;
            case 12: name="TEQI"; break; case 14: name="TNEI"; break;
            case 16: name="BLTZAL"; break; case 17: name="BGEZAL"; break;
            case 18: name="BLTZALL"; break; case 19: name="BGEZALL"; break;
            }
            out << name << " r" << rs << ", " << (rt >= 8u && rt <= 14u ? std::to_string(imm) : "0x" + [&] { std::ostringstream v; v << std::hex << branch_target; return v.str(); }());
            break;
        }
        case 0x02: out << "J 0x" << std::hex << jump_target; break;
        case 0x03: out << "JAL 0x" << std::hex << jump_target; break;
        case 0x04: branch("BEQ"); break; case 0x05: branch("BNE"); break;
        case 0x06: out << "BLEZ r" << rs << ", 0x" << std::hex << branch_target; break;
        case 0x07: out << "BGTZ r" << rs << ", 0x" << std::hex << branch_target; break;
        case 0x08: i3("ADDI"); break; case 0x09: i3("ADDIU"); break;
        case 0x0A: i3("SLTI"); break; case 0x0B: i3("SLTIU"); break;
        case 0x0C: out << "ANDI r" << rt << ", r" << rs << ", 0x" << std::hex << (ins & 0xFFFFu); break;
        case 0x0D: out << "ORI r" << rt << ", r" << rs << ", 0x" << std::hex << (ins & 0xFFFFu); break;
        case 0x0E: out << "XORI r" << rt << ", r" << rs << ", 0x" << std::hex << (ins & 0xFFFFu); break;
        case 0x0F: out << "LUI r" << rt << ", 0x" << std::hex << (ins & 0xFFFFu); break;
        case 0x10:
            if (rs == 0u) out << "MFC0 r" << rt << ", c" << rd;
            else if (rs == 1u) out << "DMFC0 r" << rt << ", c" << rd;
            else if (rs == 4u) out << "MTC0 r" << rt << ", c" << rd;
            else if (rs == 5u) out << "DMTC0 r" << rt << ", c" << rd;
            else if (rs == 16u) {
                switch (fn) {
                case 0x01: out << "TLBR"; break; case 0x02: out << "TLBWI"; break;
                case 0x06: out << "TLBWR"; break; case 0x08: out << "TLBP"; break;
                case 0x18: out << "ERET"; break;
                default: out << "COP0 0x" << std::hex << fn; break;
                }
            } else out << "COP0 rs=" << rs;
            break;
        case 0x11: {
            const auto fmt = rs;
            const char* name = nullptr;
            if (fmt == 0u) name = "MFC1"; else if (fmt == 1u) name = "DMFC1";
            else if (fmt == 2u) name = "CFC1"; else if (fmt == 4u) name = "MTC1";
            else if (fmt == 5u) name = "DMTC1"; else if (fmt == 6u) name = "CTC1";
            if (name) out << name << " r" << rt << ", f" << rd;
            else if (fmt == 8u) {
                const bool likely = (rt & 2u) != 0;
                out << "BC1" << ((rt & 1u) ? "T" : "F") << (likely ? "L" : "")
                    << " 0x" << std::hex << branch_target;
            } else {
                static constexpr const char* arithmetic[16] = {
                    "ADD","SUB","MUL","DIV","SQRT","ABS","MOV","NEG",
                    "ROUND.L","TRUNC.L","CEIL.L","FLOOR.L",
                    "ROUND.W","TRUNC.W","CEIL.W","FLOOR.W"
                };
                if (fn < 4u)
                    out << arithmetic[fn] << '.' << fp_format(fmt) << " f" << fd << ", f" << rd << ", f" << rt;
                else if (fn < 16u)
                    out << arithmetic[fn] << '.' << fp_format(fmt) << " f" << fd << ", f" << rd;
                else if (fn == 0x20u) out << "CVT.S." << fp_format(fmt) << " f" << fd << ", f" << rd;
                else if (fn == 0x21u) out << "CVT.D." << fp_format(fmt) << " f" << fd << ", f" << rd;
                else if (fn == 0x24u) out << "CVT.W." << fp_format(fmt) << " f" << fd << ", f" << rd;
                else if (fn == 0x25u) out << "CVT.L." << fp_format(fmt) << " f" << fd << ", f" << rd;
                else if (fn >= 0x30u) {
                    static constexpr const char* predicates[16] = {
                        "F","UN","EQ","UEQ","OLT","ULT","OLE","ULE",
                        "SF","NGLE","SEQ","NGL","LT","NGE","LE","NG"
                    };
                    out << "C." << predicates[fn & 15u] << '.' << fp_format(fmt)
                        << " f" << rd << ", f" << rt;
                } else out << "COP1 fmt=" << fmt << " fn=0x" << std::hex << fn;
            }
            break;
        }
        case 0x12: out << "COP2 (unusable)"; break;
        case 0x13: out << "COP3 (unusable)"; break;
        case 0x14: branch("BEQL"); break; case 0x15: branch("BNEL"); break;
        case 0x16: out << "BLEZL r" << rs << ", 0x" << std::hex << branch_target; break;
        case 0x17: out << "BGTZL r" << rs << ", 0x" << std::hex << branch_target; break;
        case 0x18: i3("DADDI"); break; case 0x19: i3("DADDIU"); break;
        case 0x1A: mem("LDL"); break; case 0x1B: mem("LDR"); break;
        case 0x20: mem("LB"); break; case 0x21: mem("LH"); break; case 0x22: mem("LWL"); break;
        case 0x23: mem("LW"); break; case 0x24: mem("LBU"); break; case 0x25: mem("LHU"); break;
        case 0x26: mem("LWR"); break; case 0x27: mem("LWU"); break;
        case 0x28: mem("SB"); break; case 0x29: mem("SH"); break; case 0x2A: mem("SWL"); break;
        case 0x2B: mem("SW"); break; case 0x2C: mem("SDL"); break; case 0x2D: mem("SDR"); break;
        case 0x2E: mem("SWR"); break; case 0x2F: mem("CACHE"); break;
        case 0x30: mem("LL"); break; case 0x31: mem("LWC1"); break;
        case 0x32: mem("LWC2"); break; case 0x33: mem("PREF"); break;
        case 0x34: mem("LLD"); break; case 0x35: mem("LDC1"); break;
        case 0x36: mem("LDC2"); break; case 0x37: mem("LD"); break;
        case 0x38: mem("SC"); break; case 0x39: mem("SWC1"); break;
        case 0x3A: mem("SWC2"); break; case 0x3C: mem("SCD"); break;
        case 0x3D: mem("SDC1"); break; case 0x3E: mem("SDC2"); break; case 0x3F: mem("SD"); break;
        default: out << "OP 0x" << std::hex << op << " (0x" << ins << ')'; break;
        }
    }
    return out.str();
}
}
