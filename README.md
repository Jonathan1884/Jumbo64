# Jumbo64

A cross-platform Nintendo 64 emulator project, built with C++20, CMake, and Qt 6 Widgets.

## Layout

- `toolchain/`: cross-compilation toolchains.
- `executable/`: application entry point and Qt resource collection.
- `cmake/`: CMake modules and presets.
- `src/QtWidgets/`: desktop windows, dialogs, and UI components.
- `src/data/`: fonts, runtime libraries, images, localization, and cartridge banners.
- `src/emulation/`: N64 hardware model, independent of the GUI.
- `extra/`: optional portable user data.
- `tests/`: subsystem and integration tests.

## Build on Windows

Install Visual Studio Build Tools with the Desktop development with C++ workload, CMake, and Qt 6.4 or newer with the Qt Widgets component. Make sure the Qt installation's CMake package files are discoverable (for example, set `CMAKE_PREFIX_PATH` to the Qt installation prefix).

From a Visual Studio Developer PowerShell:

```powershell
cmake -S . -B build -A x64 -DCMAKE_PREFIX_PATH="C:/Qt/6.x.x/msvc2022_64"
cmake --build build --config Release --parallel
```

The application is generated as `build/Release/Jumbo64.exe` with the Visual Studio generator. The exact Qt prefix depends on the installed Qt version and compiler kit.

Run the core tests with:

```powershell
ctest --test-dir build -C Release --output-on-failure
```

## Build options

- `JUMBO64_BUILD_APP=ON`: build the Qt desktop application.
- `JUMBO64_BUILD_TESTS=ON`: build and register core tests.
- `JUMBO64_PORTABLE_MODE=OFF`: reserved for portable user-data behavior.

The desktop frontend currently provides the game-library shell and navigation. Actual game execution, CPU/RSP/RDP emulation, and functional video/audio/controller settings are still under development.
