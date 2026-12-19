#pragma once
#include <string_view>
namespace jumbo64::emulation {
enum class CpuHostArchitecture { X86_64, Arm32, Arm64, PowerPC64LE, RiscV64, Unsupported };
struct CpuRecompilerBackend {
    CpuHostArchitecture architecture;
    std::string_view name;
    bool native_codegen;
};
class CpuRecompiler {
public:
    [[nodiscard]] static const CpuRecompilerBackend& host_backend() noexcept;
};
}
