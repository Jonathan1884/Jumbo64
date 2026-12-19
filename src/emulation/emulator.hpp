#pragma once

#include "n64.hpp"

#include <cstddef>
#include <memory>

namespace jumbo64::emulation {

enum class Region {
    NTSC,
    PAL,
    MPAL
};

struct EmulatorConfig {
    Region region{Region::NTSC};
    // Native N64 RDRAM is always 4 MiB. The optional 64DD expansion is a
    // separate 4 MiB device on the expansion port.
    std::size_t rdram_size{4 * 1024 * 1024};
    bool attach_64dd{false};
};

class Emulator {
public:
    explicit Emulator(EmulatorConfig config = {});

    void initialize();
    void reset();
    void shutdown() noexcept;

    [[nodiscard]] bool is_initialized() const noexcept { return initialized_; }
    [[nodiscard]] const EmulatorConfig& config() const noexcept { return config_; }
    [[nodiscard]] N64& console();
    [[nodiscard]] const N64& console() const;

private:
    EmulatorConfig config_;
    std::unique_ptr<N64> console_;
    bool initialized_{false};
};

} // namespace jumbo64::emulation
