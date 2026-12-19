#include "emulator.hpp"

#include <stdexcept>
#include <utility>

namespace jumbo64::emulation {

Emulator::Emulator(EmulatorConfig config) : config_(std::move(config)) {
    if (config_.rdram_size != 4 * 1024 * 1024 && config_.rdram_size != 8 * 1024 * 1024)
        throw std::invalid_argument("Emulator RDRAM must be 4 MiB or 8 MiB");
}

void Emulator::initialize() {
    if (initialized_) return;
    console_ = std::make_unique<N64>(config_.rdram_size);
    console_->power_on();
    initialized_ = true;
}

void Emulator::reset() {
    if (!initialized_) throw std::logic_error("Cannot reset an uninitialized emulator");
    console_->reset();
}

void Emulator::shutdown() noexcept {
    console_.reset();
    initialized_ = false;
}

N64& Emulator::console() {
    if (!initialized_ || !console_) throw std::logic_error("Emulator is not initialized");
    return *console_;
}

const N64& Emulator::console() const {
    if (!initialized_ || !console_) throw std::logic_error("Emulator is not initialized");
    return *console_;
}

} // namespace jumbo64::emulation
