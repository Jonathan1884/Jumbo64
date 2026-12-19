#include "cpu_recompiler.hpp"
namespace jumbo64::emulation {
const CpuRecompilerBackend& cpu_recompiler_backend_ppc64() noexcept {
    static constexpr CpuRecompilerBackend backend{CpuHostArchitecture::PowerPC64LE, "PowerPC64LE", false};
    return backend;
}}
