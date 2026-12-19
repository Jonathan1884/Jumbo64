# Jumbo64

A cross-platform Nintendo 64 emulator project.

## Layout

- `toolchain/`: cross-compilation toolchains.
- `executable/`: local build output (ignored by Git).
- `cmake/`: CMake modules and presets.
- `src/QtWidgets/`: Qt UI.
- `src/data/`: fonts, runtime libraries, images, localization, and cartridge banners.
- `src/emulation/`: N64 hardware model.
- `extra/`: optional portable user data.
- `tests/`: subsystem and integration tests.

## Build

CMake and C++20 are used. Configure with `cmake -S . -B build` and build with `cmake --build build`. The initial commit establishes structure; implementation will be added incrementally.
