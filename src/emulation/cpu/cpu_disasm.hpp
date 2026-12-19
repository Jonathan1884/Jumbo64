#pragma once
#include <cstdint>
#include <string>
namespace jumbo64::emulation {
class CpuDisassembler {
public:
    [[nodiscard]] static std::string disassemble(std::uint32_t instruction, std::uint64_t pc = 0);
};
}
