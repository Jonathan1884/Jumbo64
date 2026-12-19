#include "cpu_recompiler.hpp"
namespace jumbo64::emulation {
const CpuRecompilerBackend& cpu_recompiler_backend_riscv64() noexcept {
    static constexpr CpuRecompilerBackend backend{CpuHostArchitecture::RiscV64, "RISC-V64", false};
    return backend;
}}
