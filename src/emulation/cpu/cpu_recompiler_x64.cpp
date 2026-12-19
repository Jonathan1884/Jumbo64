#include "cpu_recompiler.hpp"
namespace jumbo64::emulation {
const CpuRecompilerBackend& cpu_recompiler_backend_x64() noexcept {
    static constexpr CpuRecompilerBackend backend{CpuHostArchitecture::X86_64, "x86-64", false};
    return backend;
}}
