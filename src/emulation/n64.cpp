#include "n64.hpp"

#include <stdexcept>

namespace jumbo64::emulation {
namespace {
constexpr std::uint32_t RdramBase = 0x00000000u;
}

N64::N64(std::size_t rdram_size)
    : rdram_(std::make_shared<Ram>(rdram_size)), bus_(memory_map_), cpu_(bus_) {
    if (rdram_size != 4 * 1024 * 1024 && rdram_size != 8 * 1024 * 1024)
        throw std::invalid_argument("N64 RDRAM must be configured as 4 MiB or 8 MiB");
    configure_memory_map();
}

void N64::configure_memory_map() {
    memory_map_.map_device(RdramBase, static_cast<std::uint32_t>(rdram_->size()), rdram_);
}

void N64::power_on() {
    reset();
}

void N64::reset() {
    rdram_->clear();
    scheduler_.reset();
    cpu_.reset();
    bus_.set_open_bus_value(0xFFFFFFFFu);
}

} // namespace jumbo64::emulation
