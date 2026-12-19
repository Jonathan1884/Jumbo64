#include "cpu_recompiler.hpp"
namespace jumbo64::emulation {
const CpuRecompilerBackend& cpu_recompiler_backend_arm64() noexcept {
    static constexpr CpuRecompilerBackend backend{CpuHostArchitecture::Arm64, "ARM64", false};
    return backend;
}}
