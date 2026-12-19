#include "cpu_recompiler.hpp"
namespace jumbo64::emulation {
const CpuRecompilerBackend& cpu_recompiler_backend_generic() noexcept {
    static constexpr CpuRecompilerBackend backend{CpuHostArchitecture::Unsupported, "portable interpreter", false};
    return backend;
}}
