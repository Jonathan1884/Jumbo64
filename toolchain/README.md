# Cross-compilation toolchains

This directory contains CMake toolchain files for Linux targets that can be cross-compiled from another Linux host:

- `linux-armhf.cmake`: ARM hard-float, using `arm-linux-gnueabihf-g++`.
- `linux-aarch64.cmake`: 64-bit ARM, using `aarch64-linux-gnu-g++`.
- `linux-ppc64el.cmake`: PowerPC 64-bit little-endian, using `powerpc64le-linux-gnu-g++`.
- `linux-riscv64.cmake`: RISC-V 64-bit, using `riscv64-linux-gnu-g++`.

Matching configure/build presets are defined in the repository-root `CMakePresets.json`. They currently build only `jumbo64_core`; they do not claim to produce a complete Qt desktop application.

## Requirements

Install the matching cross compiler and a target sysroot containing the target C/C++ runtime and development libraries. The compiler executable must be on `PATH`.

The sysroot is optional in the toolchain file because some distributions package a compiler with a configured default sysroot. If you need to specify one, set the corresponding environment variable before configuring:

- `JUMBO64_ARMHF_SYSROOT`
- `JUMBO64_AARCH64_SYSROOT`
- `JUMBO64_PPC64EL_SYSROOT`
- `JUMBO64_RISCV64_SYSROOT`

Example:

```sh
export JUMBO64_RISCV64_SYSROOT=/opt/sysroots/riscv64
cmake --preset linux-riscv64-core
cmake --build --preset linux-riscv64-core
```

Do not reuse a build directory after changing target architectures. Each preset has its own build directory to avoid mixing host and target compiler checks, cached paths, or libraries.

## Qt application builds

Cross-compiling the Qt Widgets frontend requires a Qt 6 build for the exact target architecture, along with all target-side Qt plugins and dependencies. Set `CMAKE_PREFIX_PATH` to that target Qt installation and enable `JUMBO64_BUILD_APP` only after the target Qt kit is available. Host Qt libraries must never be mixed into a cross build.

## Other platforms

Windows ARM64 uses the MSVC ARM64 generator platform and a matching Qt kit. macOS Universal 2 uses Apple's toolchain with both `x86_64` and `arm64` in `CMAKE_OSX_ARCHITECTURES`. FreeBSD targets should be built natively on matching FreeBSD systems unless a complete FreeBSD sysroot and cross toolchain are supplied.
