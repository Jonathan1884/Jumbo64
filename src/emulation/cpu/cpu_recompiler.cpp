#include "cpu_recompiler.hpp"
namespace jumbo64::emulation {
const CpuRecompilerBackend& cpu_recompiler_backend_x64() noexcept;
const CpuRecompilerBackend& cpu_recompiler_backend_arm32() noexcept;
const CpuRecompilerBackend& cpu_recompiler_backend_arm64() noexcept;
const CpuRecompilerBackend& cpu_recompiler_backend_ppc64() noexcept;
const CpuRecompilerBackend& cpu_recompiler_backend_riscv64() noexcept;
const CpuRecompilerBackend& cpu_recompiler_backend_generic() noexcept;
const CpuRecompilerBackend& CpuRecompiler::host_backend() noexcept {
#if defined(JUMBO64_RECOMPILER_X64)
    return cpu_recompiler_backend_x64();
#elif defined(JUMBO64_RECOMPILER_ARM32)
    return cpu_recompiler_backend_arm32();
#elif defined(JUMBO64_RECOMPILER_ARM64)
    return cpu_recompiler_backend_arm64();
#elif defined(JUMBO64_RECOMPILER_PPC64)
    return cpu_recompiler_backend_ppc64();
#elif defined(JUMBO64_RECOMPILER_RISCV64)
    return cpu_recompiler_backend_riscv64();
#else
    return cpu_recompiler_backend_generic();
#endif
}
}
