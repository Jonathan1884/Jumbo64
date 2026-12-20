@echo off
setlocal EnableExtensions EnableDelayedExpansion
title Jumbo64 All-Target Builder

rem Run this script from any location. The repository root is the script folder.
set "PROJECT=%~dp0"
if "%PROJECT:~-1%"=="\" set "PROJECT=%PROJECT:~0,-1%"
set "FAILURES=0"
set "BUILDS=0"
set "SKIPPED=0"
set "QT_PREFIX=C:\Qt6\6.12.1\msvc2022_64"

echo ============================================================
echo                 JUMBO64 ALL-TARGET BUILDER
echo ============================================================
echo Project: %PROJECT%
echo.

echo [1/5] Updating repository...
git -C "%PROJECT%" pull --ff-only
if errorlevel 1 (
    echo ERROR: Git update failed. Refusing to build a potentially stale checkout.
    exit /b 1
)

echo.
echo [2/5] Checking build tools...
where cmake >nul 2>&1
if errorlevel 1 (
    echo ERROR: CMake was not found on PATH.
    exit /b 1
)
where ninja >nul 2>&1
if errorlevel 1 (
    echo WARNING: Ninja is unavailable. ARM64 and Linux Ninja builds may be skipped.
)

echo.
echo [3/5] Building Windows x64...
cmake -S "%PROJECT%" -B "%PROJECT%\build-win-x64" -A x64 -DCMAKE_PREFIX_PATH="%QT_PREFIX%" -DJUMBO64_BUILD_APP=ON -DJUMBO64_BUILD_TESTS=ON
if errorlevel 1 (
    echo FAILED: Windows x64 configure
    set /a FAILURES+=1
) else (
    cmake --build "%PROJECT%\build-win-x64" --config Release --parallel
    if errorlevel 1 (
        echo FAILED: Windows x64 build
        set /a FAILURES+=1
    ) else (
        set /a BUILDS+=1
        echo PASS: Windows x64 build
        ctest --test-dir "%PROJECT%\build-win-x64" -C Release --output-on-failure
        if errorlevel 1 (
            echo FAILED: Windows x64 tests
            set /a FAILURES+=1
        )
    )
)

echo.
echo Building Windows ARM64 core...
where ninja >nul 2>&1
if errorlevel 1 (
    echo SKIPPED: ARM64 requires Ninja.
    set /a SKIPPED+=1
) else (
    set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
    if not exist "%VSWHERE%" (
        echo SKIPPED: Visual Studio Installer vswhere.exe was not found.
        set /a SKIPPED+=1
    ) else (
        for /f "usebackq tokens=*" %%V in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSINSTALL=%%V"
        if not defined VSINSTALL (
            echo SKIPPED: Visual Studio installation could not be located.
            set /a SKIPPED+=1
        ) else if not exist "!VSINSTALL!\VC\Auxiliary\Build\vcvarsall.bat" (
            echo SKIPPED: Visual Studio C++ build environment is unavailable.
            set /a SKIPPED+=1
        ) else (
            call "!VSINSTALL!\VC\Auxiliary\Build\vcvarsall.bat" x64_arm64
            if errorlevel 1 (
                echo SKIPPED: MSVC ARM64 compiler tools are not installed.
                set /a SKIPPED+=1
            ) else (
                cmake -S "%PROJECT%" -B "%PROJECT%\build-win-arm64-core" -G Ninja -DCMAKE_BUILD_TYPE=Release -DJUMBO64_BUILD_APP=OFF -DJUMBO64_BUILD_TESTS=ON -DCMAKE_CXX_COMPILER=cl
                if errorlevel 1 (
                    echo FAILED: Windows ARM64 core configure
                    set /a FAILURES+=1
                ) else (
                    cmake --build "%PROJECT%\build-win-arm64-core" --parallel
                    if errorlevel 1 (
                        echo FAILED: Windows ARM64 core build
                        set /a FAILURES+=1
                    ) else (
                        set /a BUILDS+=1
                        echo PASS: Windows ARM64 core build
                    )
                )
            )
        )
    )
)

echo.
echo [4/5] Building Linux targets through WSL...
wsl.exe -e bash -lc "true" >nul 2>&1
if errorlevel 1 (
    echo SKIPPED: WSL has no usable installed Linux distribution.
    set /a SKIPPED+=5
) else (
    for /f "usebackq tokens=*" %%P in (`wsl.exe -e wslpath -a "%PROJECT%"`) do set "WSL_PROJECT=%%P"
    if not defined WSL_PROJECT (
        echo FAILED: Could not translate the project path into WSL.
        set /a FAILURES+=1
    ) else (
        call :LinuxNativeAmd64
        call :LinuxPreset linux-armhf-core arm-linux-gnueabihf-g++
        call :LinuxPreset linux-aarch64-core aarch64-linux-gnu-g++
        call :LinuxPreset linux-ppc64el-core powerpc64le-linux-gnu-g++
        call :LinuxPreset linux-riscv64-core riscv64-linux-gnu-g++
    )
)

echo.
echo [5/5] Other operating systems...
echo SKIPPED: macOS Intel + Apple Silicon (requires macOS SDK/runner).
echo SKIPPED: FreeBSD amd64 and aarch64 (requires FreeBSD SDK/runner).
set /a SKIPPED+=3

echo.
echo ============================================================
echo Build summary
echo ============================================================
echo Successful build targets: !BUILDS!
echo Skipped targets:          !SKIPPED!
echo Failed steps/tests:       !FAILURES!
echo.
echo Output directories:
echo   %PROJECT%\build-win-x64
echo   %PROJECT%\build-win-arm64-core
echo   %PROJECT%\out\build
echo.
if not "!FAILURES!"=="0" (
    echo RESULT: FAILED - inspect the errors above.
    pause
    exit /b 1
)
echo RESULT: Completed. Skipped targets still need their required toolchains.
pause
exit /b 0

:LinuxNativeAmd64
wsl.exe -e bash -lc "command -v cmake >/dev/null && command -v ninja >/dev/null"
if errorlevel 1 (
    echo SKIPPED: Linux amd64 requires CMake and Ninja inside WSL.
    set /a SKIPPED+=1
    exit /b 0
)
wsl.exe -e bash -lc "cd '%WSL_PROJECT%' && cmake -S . -B out/build/linux-amd64-core -G Ninja -DCMAKE_BUILD_TYPE=Release -DJUMBO64_BUILD_APP=OFF -DJUMBO64_BUILD_TESTS=OFF && cmake --build out/build/linux-amd64-core --parallel"
if errorlevel 1 (
    echo FAILED: Linux amd64 build
    set /a FAILURES+=1
) else (
    echo PASS: Linux amd64 build
    set /a BUILDS+=1
)
exit /b 0

:LinuxPreset
set "PRESET=%~1"
set "COMPILER=%~2"
wsl.exe -e bash -lc "command -v cmake >/dev/null && command -v ninja >/dev/null && command -v %COMPILER% >/dev/null"
if errorlevel 1 (
    echo SKIPPED: %PRESET% requires CMake, Ninja, and %COMPILER% inside WSL.
    set /a SKIPPED+=1
    exit /b 0
)
wsl.exe -e bash -lc "cd '%WSL_PROJECT%' && cmake --preset %PRESET% && cmake --build --preset %PRESET% --parallel"
if errorlevel 1 (
    echo FAILED: %PRESET%
    set /a FAILURES+=1
) else (
    echo PASS: %PRESET%
    set /a BUILDS+=1
)
exit /b 0
