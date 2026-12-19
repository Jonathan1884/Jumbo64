# Jumbo64

A cross-platform Nintendo 64 emulator project, built with C++20, CMake, and Qt 6 Widgets.

## Layout

- `toolchain/`: CMake cross-compilation toolchains.
- `executable/`: application entry point and Qt resource collection.
- `cmake/`: CMake modules and presets.
- `src/QtWidgets/`: desktop windows, dialogs, and UI components.
- `src/data/`: fonts, runtime libraries, images, localization, and cartridge banners.
- `src/emulation/`: N64 hardware model, independent of the GUI.
- `src/emulation/64DD/`: Nintendo 64 Disk Drive add-on devices and expansion memory.
- `src/emulation/gameboy/`: planned Wide-Boy 64 CGB/AGB subsystem.
- `extra/`: optional portable user data.
- `tests/`: subsystem and integration tests.

## Build target plan

| Platform | Architecture | Build approach |
|---|---|---|
| Windows | x86_64 | Native MSVC |
| Windows | ARM64 | MSVC ARM64 target |
| Linux | amd64 | Native GCC/Clang |
| Linux | armhf | ARM hard-float cross toolchain |
| Linux | aarch64 | Native or cross toolchain |
| Linux | ppc64el | Experimental cross toolchain |
| Linux | riscv64 | Experimental cross toolchain |
| macOS | Intel + Apple Silicon | Universal 2 build |
| FreeBSD | amd64 | Native FreeBSD build |
| FreeBSD | aarch64 | Native FreeBSD build |

Windows x86, Linux i686/s390x, and FreeBSD riscv64 are not planned targets.

The ppc64el and riscv64 configurations currently target the **emulation core only**. A complete Qt desktop build needs a Qt 6 Widgets installation built for the target architecture, plus a matching target sysroot and dependencies. The same requirement applies when cross-building the Linux ARM targets.

## Build on Windows

Install Visual Studio Build Tools with the Desktop development with C++ workload, CMake, and Qt 6 with the Qt Widgets component. Make sure the Qt installation's CMake package files are discoverable (for example, set `CMAKE_PREFIX_PATH` to the Qt installation prefix).

From a Visual Studio Developer PowerShell, build x64:

```powershell
cmake -S . -B build -A x64 -DCMAKE_PREFIX_PATH="C:/Qt/6.x.x/msvc2022_64"
cmake --build build --config Release --parallel
```

For Windows ARM64, use the ARM64 MSVC target and an ARM64 Qt kit:

```powershell
cmake -S . -B build-arm64 -A ARM64 -DCMAKE_PREFIX_PATH="C:/Qt/6.x.x/msvc2022_arm64"
cmake --build build-arm64 --config Release --parallel
```

The application is generated under the build directory (usually `Release/Jumbo64.exe` with the Visual Studio generator). The Qt prefix and generator platform must match the intended architecture.

## Build on Linux

Install a C++20 compiler, CMake, Ninja, and Qt 6 Widgets development files. For a native amd64 build:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Linux ARM cross-compilation

The repository includes CMake toolchains and presets for armhf and aarch64. Install the matching cross compiler and target sysroot, then run:

```sh
cmake --preset linux-armhf-core
cmake --build --preset linux-armhf-core

cmake --preset linux-aarch64-core
cmake --build --preset linux-aarch64-core
```

The presets build the portable emulation core only. To build the Qt application, provide a Qt 6 Widgets installation built for the target architecture and configure with `JUMBO64_BUILD_APP=ON` and the target Qt prefix.

### Experimental Linux ppc64el and riscv64

Install the corresponding GNU cross compiler and a target sysroot. The expected compiler names are:

- ppc64el: `powerpc64le-linux-gnu-g++`
- riscv64: `riscv64-linux-gnu-g++`

Optionally set `JUMBO64_PPC64EL_SYSROOT` or `JUMBO64_RISCV64_SYSROOT` to the absolute sysroot path. Then build the core:

```sh
cmake --preset linux-ppc64el-core
cmake --build --preset linux-ppc64el-core

cmake --preset linux-riscv64-core
cmake --build --preset linux-riscv64-core
```

These experimental presets deliberately disable the Qt application and tests: the host cannot run target binaries, and Qt must be built separately for each target. Run the resulting binaries on matching hardware or under a suitable emulator.

## Build on macOS

Install Xcode command-line tools, CMake, and a Qt 6 Widgets kit. To create a Universal 2 application containing both Intel and Apple Silicon slices:

```sh
cmake -S . -B build-universal -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="x86_64;arm64" \
  -DCMAKE_PREFIX_PATH="/path/to/universal/Qt"
cmake --build build-universal --parallel
```

The Qt installation must itself contain compatible Universal 2 libraries. Build on macOS with Apple's toolchain and SDK.

## Build on FreeBSD

Build natively on FreeBSD amd64 or aarch64 with a C++20 compiler, CMake, and Qt 6 Widgets development files:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Build options

- `JUMBO64_BUILD_APP=ON`: build the Qt desktop application.
- `JUMBO64_BUILD_TESTS=ON`: build and register core tests.
- `JUMBO64_PORTABLE_MODE=OFF`: reserved for portable user-data behavior.

## Hardware development status

The VR4300 interpreter has 64-bit GPR/PC state, CP0 register access, a 32-entry TLB with variable paired-page translation, basic exception state/vector setup, CP0 Count/Compare timing, separate I/D cache components, LL/SC/LLD/SCD reservation handling, integer trap instructions, and VR4300 TagLo/TagHi plus Index_Load_Tag/Index_Store_Tag support. The CPU implementation is now split into cpu_core.cpp, with separate call-stack, disassembly, code-cache metadata, and host-recompiler backend interfaces. The 16 KiB instruction cache and 8 KiB data cache now include functional D-cache writeback, dirty-line eviction, CACHE index/hit invalidate, writeback, tag load/store operations, and CP0 IsC/SwC cache isolation. TLB tests cover paired pages, ASIDs, global mappings, invalid/modified permissions, page masks and probe/readback. These are functional models rather than cycle-accurate hardware. COP1 now includes the VR4300 FPU register formats, S/D arithmetic and comparisons, fixed-point conversions and rounding instructions, FCR31 exception flags/enables, FS result flushing, unimplemented-operation causes, and CP0 FPE entry including delay-slot reporting. The core still needs extensive hardware-test validation, precise reservation invalidation from DMA, complete interrupt timing, cycle-accurate cache/timing behavior and boot integration. The current core is not yet bootable.


The CPU recompiler directory contains host-specific backend selection units for x86-64, ARM32, ARM64, PowerPC64LE, and RISC-V64, matching the planned host build targets. These are currently architecture descriptors and integration scaffolding only: native machine-code generation is disabled, and all execution continues through the interpreter. The code-cache class currently manages basic-block metadata/invalidation; it is not yet a translated-code cache. The call-stack and disassembler utilities are functional debugger foundations.

DuckStation is used as an architectural reference for separating CPU execution, code caching, disassembly, call-stack tracking, and host-specific recompilers. Its implementation is not copied. Its PGXP subsystem is PlayStation-specific (precision tracking for PS1 geometry/GTE-to-GPU data), so a cpu_pgxp.cpp clone would not make sense for the N64 VR4300/RSP pipeline; an N64-specific precision/debug feature should be designed only if a concrete need appears.

The long-term accessory roadmap starts with the developer-only Wide-Boy 64 AGB profile (planned to support GB, GBC, and GBA software); the CGB profile is deferred until later. See `src/emulation/gameboy/README.md`. The Game Boy artwork is registered in the Qt resources, but handheld emulation and Wide-Boy integration have not been implemented.

The desktop frontend currently provides the game-library shell and navigation. The Tools > Test ROMs window can launch a selected test executable, optionally passing a cartridge/test-ROM path as its first argument, and saves the last run log. A ROM-aware external test harness is required to execute cartridge tests; this does not yet launch games through the emulator. Actual game execution, RSP/RDP emulation, and functional video/audio/controller settings are still under development.
