#include "emulator.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace jumbo64::emulation;

int main() {
    Emulator emulator({Region::NTSC, 4 * 1024 * 1024});
    assert(!emulator.is_initialized());
    emulator.initialize();
    assert(emulator.is_initialized());
    assert(emulator.console().rdram_size() == 4 * 1024 * 1024);

    auto& bus = emulator.console().bus();
    bus.write32(0x00000000u, 0x12345678u);
    assert(bus.read32(0x00000000u) == 0x12345678u);
    assert(bus.read8(0x00000000u) == 0x12u);
    assert(bus.read16(0x00000002u) == 0x5678u);

    std::vector<int> order;
    auto& scheduler = emulator.console().scheduler();
    [[maybe_unused]] const auto first_event =
        scheduler.schedule_at(12, [&] { order.push_back(2); });
    [[maybe_unused]] const auto earlier_event =
        scheduler.schedule_at(5, [&] { order.push_back(1); });
    const auto cancelled = scheduler.schedule_at(12, [&] { order.push_back(99); });
    assert(scheduler.cancel(cancelled));
    scheduler.run_until(11);
    assert((order == std::vector<int>{1}));
    scheduler.run_until(12);
    assert((order == std::vector<int>{1, 2}));
    assert(scheduler.now() == 12);

    emulator.reset();
    assert(emulator.console().bus().read32(0) == 0);
    emulator.shutdown();
    assert(!emulator.is_initialized());

    Emulator expanded({Region::PAL, 8 * 1024 * 1024});
    expanded.initialize();
    assert(expanded.console().rdram_size() == 8 * 1024 * 1024);
    return 0;
}
