#include "emulator.hpp"

#include <cassert>
#include <cstdint>
#include <iterator>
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

    // Basic VR4300 integer execution, big-endian RAM loads/stores, and branch delay slots.
    auto& cpu = emulator.console().cpu();
    constexpr std::uint32_t code_base = 0x00001000u;
    constexpr std::uint32_t virtual_code_base = 0x80001000u;
    const std::uint32_t program[] = {
        0x24010005u, // ADDIU r1, r0, 5
        0x24020007u, // ADDIU r2, r0, 7
        0x00221821u, // ADDU  r3, r1, r2
        0x00222024u, // AND   r4, r1, r2
        0xAC030100u, // SW    r3, 0x100(r0)
        0x8C050100u, // LW    r5, 0x100(r0)
        0x10A30002u, // BEQ   r5, r3, target (one instruction skipped after delay slot)
        0x24060001u, // delay slot: ADDIU r6, r0, 1
        0x24070063u, // skipped: ADDIU r7, r0, 99
        0x2408002Au  // target: ADDIU r8, r0, 42
    };
    for (std::size_t i = 0; i < std::size(program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), program[i]);

    cpu.set_pc(virtual_code_base);
    for (int i = 0; i < 8; ++i)
        assert(cpu.step());
    assert(cpu.reg(1) == 5);
    assert(cpu.reg(2) == 7);
    assert(cpu.reg(3) == 12);
    assert(cpu.reg(4) == 5);
    assert(cpu.reg(5) == 12);
    assert(cpu.reg(6) == 1);
    assert(cpu.reg(7) == 0);
    assert(cpu.pc() == virtual_code_base + 9u * 4u);
    assert(cpu.step());
    assert(cpu.reg(8) == 42);

    // ADDI traps on signed 32-bit overflow.
    cpu.reset();
    bus.write32(code_base, 0x3C017FFFu);     // LUI  r1, 0x7FFF
    bus.write32(code_base + 4, 0x3421FFFFu); // ORI  r1, r1, 0xFFFF
    bus.write32(code_base + 8, 0x20220001u); // ADDI r2, r1, 1
    cpu.set_pc(virtual_code_base);
    assert(cpu.step());
    assert(cpu.step());
    assert(!cpu.step());
    assert(cpu.exception() == Cpu::Exception::ArithmeticOverflow);

    // Misaligned halfword accesses must stop with an address-error exception.
    cpu.reset();
    cpu.set_reg(1, 0x101u);
    bus.write32(code_base, 0x84220000u); // LH r2, 0(r1)
    cpu.set_pc(virtual_code_base);
    assert(!cpu.step());
    assert(cpu.exception() == Cpu::Exception::AddressErrorLoad);
    assert(cpu.bad_vaddr() == 0x101u);
    assert(cpu.fault_pc() == virtual_code_base);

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
