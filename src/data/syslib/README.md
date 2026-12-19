# Runtime system libraries

Deployment location for SDL3, SDL3_ttf, SDL3_image, and Qt runtime libraries. Keep platform-specific binaries in subdirectories such as `windows-x64/`, `linux-x64/`, and `macos-arm64/`. CMake is a build-time dependency and belongs in build tooling, not here.
