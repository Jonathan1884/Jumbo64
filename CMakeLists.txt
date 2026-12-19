cmake_minimum_required(VERSION 3.24)
project(Jumbo64 VERSION 0.1.0 DESCRIPTION "Cross-platform Nintendo 64 emulator" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(JUMBO64_BUILD_TESTS "Build Jumbo64 tests" ON)
option(JUMBO64_BUILD_APP "Build the Jumbo64 Qt application" ON)
option(JUMBO64_PORTABLE_MODE "Store user data beside the executable" OFF)

add_library(jumbo64_core
    src/emulation/cpu/cpu.cpp
    src/emulation/emulator.cpp
    src/emulation/n64.cpp
    src/emulation/memory/memory_map.cpp
    src/emulation/memory/ram.cpp
    src/emulation/memory/system_bus.cpp
    src/emulation/misc/device_scheduler.cpp
)

target_include_directories(jumbo64_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/emulation")
target_compile_features(jumbo64_core PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(jumbo64_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(jumbo64_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(JUMBO64_BUILD_APP)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets)

    add_executable(Jumbo64
        executable/main.cpp
        executable/jumbo64.qrc
        src/QtWidgets/main_window.hpp
        src/QtWidgets/main_window.cpp
        src/QtWidgets/about_dialog.hpp
        src/QtWidgets/about_dialog.cpp
    )
    target_include_directories(Jumbo64 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/QtWidgets")
    target_link_libraries(Jumbo64 PRIVATE jumbo64_core Qt6::Widgets)
    target_compile_definitions(Jumbo64 PRIVATE
        JUMBO64_VERSION="0.1.00"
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

    # Deploy the Qt runtime beside the Windows executable. This includes
    # Qt6Core/Gui/Widgets, platform plugins (notably qwindows.dll), and any
    # additional Qt runtime dependencies detected by windeployqt.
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
