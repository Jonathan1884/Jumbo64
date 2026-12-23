cmake_minimum_required(VERSION 3.24)
project(Jumbo64 VERSION 0.1.30 DESCRIPTION "Cross-platform Nintendo 64 emulator" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(JUMBO64_BUILD_TESTS "Build Jumbo64 tests" ON)
option(JUMBO64_BUILD_APP "Build the Jumbo64 Qt application" ON)
option(JUMBO64_PORTABLE_MODE "Store user data beside the executable" OFF)

add_library(jumbo64_core
    src/emulation/64DD/64dd.cpp
    src/emulation/cartridge.cpp
    src/emulation/cpu/cpu_core.cpp
    src/emulation/cpu/cpu_fpu.cpp
    src/emulation/cpu/cpu_call_stack.cpp
    src/emulation/cpu/cpu_cache.cpp
    src/emulation/cpu/cpu_code_cache.cpp
    src/emulation/cpu/cpu_disasm.cpp
    src/emulation/cpu/cpu_recompiler.cpp
    src/emulation/cpu/cpu_recompiler_x64.cpp
    src/emulation/cpu/cpu_recompiler_arm32.cpp
    src/emulation/cpu/cpu_recompiler_arm64.cpp
    src/emulation/cpu/cpu_recompiler_ppc64.cpp
    src/emulation/cpu/cpu_recompiler_riscv64.cpp
    src/emulation/cpu/cpu_recompiler_generic.cpp
    src/emulation/cpu/cpu_registers.cpp
    src/emulation/emulator.cpp
    src/emulation/n64.cpp
    src/emulation/reality/mi.cpp
    src/emulation/reality/io_interface.cpp
    src/emulation/reality/serial_interface.cpp
    src/emulation/reality/display/display_processor.cpp
    src/emulation/reality/signal/rsp.cpp
    src/emulation/reality/signal/signal_processor.cpp
    src/emulation/memory/memory_map.cpp
    src/emulation/memory/ram.cpp
    src/emulation/memory/system_bus.cpp
    src/emulation/misc/device_scheduler.cpp
)

target_include_directories(jumbo64_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/emulation")

target_compile_features(jumbo64_core PUBLIC cxx_std_20)

# Select a host backend descriptor. Native code generation is deliberately
# disabled until each architecture has a tested instruction emitter.
set(JUMBO64_HOST_TARGET "${CMAKE_SYSTEM_PROCESSOR}")
if(CMAKE_GENERATOR_PLATFORM)
    set(JUMBO64_HOST_TARGET "${CMAKE_GENERATOR_PLATFORM}")
endif()
string(TOLOWER "${JUMBO64_HOST_TARGET}" JUMBO64_HOST_TARGET)
if(JUMBO64_HOST_TARGET MATCHES "x86_64|amd64|x64")
    target_compile_definitions(jumbo64_core PRIVATE JUMBO64_RECOMPILER_X64=1)
elseif(JUMBO64_HOST_TARGET MATCHES "aarch64|arm64")
    target_compile_definitions(jumbo64_core PRIVATE JUMBO64_RECOMPILER_ARM64=1)
elseif(JUMBO64_HOST_TARGET MATCHES "armv[5-8]|armhf|arm")
    target_compile_definitions(jumbo64_core PRIVATE JUMBO64_RECOMPILER_ARM32=1)
elseif(JUMBO64_HOST_TARGET MATCHES "ppc64le|powerpc64le")
    target_compile_definitions(jumbo64_core PRIVATE JUMBO64_RECOMPILER_PPC64=1)
elseif(JUMBO64_HOST_TARGET MATCHES "riscv64")
    target_compile_definitions(jumbo64_core PRIVATE JUMBO64_RECOMPILER_RISCV64=1)
endif()

if(MSVC)
    target_compile_options(jumbo64_core PRIVATE /W4 /permissive-)
    set_source_files_properties(src/emulation/cpu/cpu_fpu.cpp PROPERTIES COMPILE_OPTIONS "/fp:strict")
else()
    target_compile_options(jumbo64_core PRIVATE -Wall -Wextra -Wpedantic)
    set_source_files_properties(src/emulation/cpu/cpu_fpu.cpp PROPERTIES COMPILE_OPTIONS "-frounding-math;-fno-fast-math")
endif()

if(JUMBO64_BUILD_APP)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets)

    add_executable(Jumbo64
        executable/main.cpp
        executable/jumbo64.qrc
        src/QtWidgets/main_window.hpp
        src/QtWidgets/main_window.cpp
        src/QtWidgets/settings_dialog.hpp
        src/QtWidgets/settings_dialog.cpp
        src/QtWidgets/runtime_api.hpp
        src/QtWidgets/runtime_api.cpp
        src/QtWidgets/about_dialog.hpp
        src/QtWidgets/about_dialog.cpp
    )
    target_include_directories(Jumbo64 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/QtWidgets")
    target_link_libraries(Jumbo64 PRIVATE jumbo64_core Qt6::Widgets)

    # Keep the daily-roll icon collection as real files so newly added PNGs
    # are discovered without maintaining a Qt resource manifest.
    add_custom_command(TARGET Jumbo64 POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:Jumbo64>/data/openicon"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/src/data/openicon"
            "$<TARGET_FILE_DIR:Jumbo64>/data/openicon"
        COMMENT "Deploying daily Open button icon collection"
        VERBATIM
    )
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/src/data/openicon/"
        DESTINATION data/openicon
        FILES_MATCHING PATTERN "*.png")
    # SDL3 and OpenAL Soft are loaded at runtime from the repository's
    # bundled syslib directory; no SDK headers or import libraries are needed.
    if(WIN32)
        target_link_libraries(Jumbo64 PRIVATE dxgi)
        foreach(JUMBO64_RUNTIME_DLL SDL3.dll soft_oal.dll)
            if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/data/syslib/${JUMBO64_RUNTIME_DLL}")
                add_custom_command(TARGET Jumbo64 POST_BUILD
                    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:Jumbo64>/syslib"
                    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                        "${CMAKE_CURRENT_SOURCE_DIR}/src/data/syslib/${JUMBO64_RUNTIME_DLL}"
                        "$<TARGET_FILE_DIR:Jumbo64>/syslib/${JUMBO64_RUNTIME_DLL}"
                    COMMENT "Deploying ${JUMBO64_RUNTIME_DLL}"
                    VERBATIM
                )
            else()
                message(WARNING "Bundled runtime DLL not found: src/data/syslib/${JUMBO64_RUNTIME_DLL}")
            endif()
        endforeach()
    endif()
    target_compile_definitions(Jumbo64 PRIVATE
        JUMBO64_VERSION="0.1.30"
        JUMBO64_OPENICON_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/data/openicon"
    )

    if(JUMBO64_PORTABLE_MODE)
        target_compile_definitions(Jumbo64 PRIVATE JUMBO64_PORTABLE_MODE=1)
    endif()

    if(WIN32)
        set_target_properties(Jumbo64 PROPERTIES WIN32_EXECUTABLE TRUE)
    endif()

    if(MSVC)
        target_compile_options(Jumbo64 PRIVATE /W4 /permissive-)
    else()
        target_compile_options(Jumbo64 PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    install(TARGETS Jumbo64 RUNTIME DESTINATION .)

    if(WIN32)
        get_filename_component(JUMBO64_QT_PREFIX "${Qt6_DIR}/../../.." ABSOLUTE)
        find_program(JUMBO64_WINDEPLOYQT_EXECUTABLE
            NAMES windeployqt
            HINTS "${JUMBO64_QT_PREFIX}/bin"
            REQUIRED
        )

        add_custom_command(TARGET Jumbo64 POST_BUILD
            COMMAND "${JUMBO64_WINDEPLOYQT_EXECUTABLE}"
                --release
                --no-translations
                "$<TARGET_FILE:Jumbo64>"
            WORKING_DIRECTORY "$<TARGET_FILE_DIR:Jumbo64>"
            COMMENT "Deploying Qt runtime libraries and plugins for Jumbo64"
            VERBATIM
        )
    endif()
endif()

if(JUMBO64_BUILD_TESTS)
    enable_testing()
    add_executable(jumbo64_core_tests tests/core/core_tests.cpp)
    target_link_libraries(jumbo64_core_tests PRIVATE jumbo64_core)
    add_test(NAME jumbo64_core_tests COMMAND jumbo64_core_tests)
endif()

message(STATUS "Configuring Jumbo64 ${PROJECT_VERSION}")
message(STATUS "Build application: ${JUMBO64_BUILD_APP}")
message(STATUS "Portable user-data mode: ${JUMBO64_PORTABLE_MODE}")
