#include "cpu_recompiler.hpp"
namespace jumbo64::emulation {
const CpuRecompilerBackend& cpu_recompiler_backend_arm32() noexcept {
    static constexpr CpuRecompilerBackend backend{CpuHostArchitecture::Arm32, "ARM32", false};
    return backend;
}}
