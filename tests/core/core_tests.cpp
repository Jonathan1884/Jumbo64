#include "emulator.hpp"
#include "cpu/cpu_call_stack.hpp"
#include "cpu/cpu_code_cache.hpp"
#include "cpu/cpu_disasm.hpp"
#include "cpu/cpu_fpu.hpp"
#include "cpu/cpu_recompiler.hpp"

#include <bit>
#include <cstdint>
#include <iterator>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <utility>

using namespace jumbo64::emulation;

int main() {
    std::size_t checks = 0;
#define CHECK(expression) do { \
    if (!(expression)) { \
        std::cerr << "FAIL: " #expression " at " << __FILE__ << ":" << __LINE__ << '\n'; \
        return 1; \
    } \
    ++checks; \
} while (false)

    std::cout << std::unitbuf << "Jumbo64 core test suite\n";
    Emulator emulator({Region::NTSC, 4 * 1024 * 1024});
    CHECK(!emulator.is_initialized());
    emulator.initialize();
    CHECK(emulator.is_initialized());
    CHECK(emulator.console().rdram_size() == 4 * 1024 * 1024);
    CHECK(!emulator.console().has_64dd());

    auto& bus = emulator.console().bus();
    bus.write32(0x00000000u, 0x12345678u);
    CHECK(bus.read32(0x00000000u) == 0x12345678u);
    CHECK(bus.read8(0x00000000u) == 0x12u);
    CHECK(bus.read16(0x00000002u) == 0x5678u);

    auto& cpu = emulator.console().cpu();

    // Signal Processor local memory, DMA, scalar RSP execution and MI interrupt.
    bus.write32(0x04000000u, 0x10203040u);
    CHECK(bus.read32(0x04000000u) == 0x10203040u);
    bus.write32(0x00000200u, 0x89ABCDEFu);
    bus.write32(0x04040000u, 0u); // SP_MEM_ADDR = DMEM:0.
    bus.write32(0x04040004u, 0x200u); // DRAM_ADDR.
    bus.write32(0x04040008u, 7u); // One 8-byte RDRAM-to-SP DMA.
    CHECK(bus.read32(0x04000000u) == 0x89ABCDEFu);
    bus.write32(0x00000300u, 0xAABBCCDDu);
    bus.write32(0x00000304u, 0x10293847u);
    bus.write32(0x04040000u, 0x10u); // SP_MEM_ADDR.
    bus.write32(0x04040004u, 0x300u); // DRAM_ADDR.
    bus.write32(0x04040008u, 0u); // Zero encodes the minimum 8-byte DMA.
    CHECK(bus.read32(0x04000010u) == 0xAABBCCDDu);
    CHECK(bus.read32(0x04000014u) == 0x10293847u);

    CHECK(bus.read32(0x0404001Cu) == 0u); // Semaphore read returns old value and acquires it.
    CHECK(bus.read32(0x0404001Cu) == 1u);
    bus.write32(0x0404001Cu, 0u); // Any write releases the semaphore.
    CHECK(bus.read32(0x0404001Cu) == 0u);

    bus.write32(0x04080000u, 0x00000100u); // SP_PC register.
    CHECK(bus.read32(0x04080000u) == 0x00000100u);
    bus.write32(0x04080000u, 0u); // Restart at IMEM offset zero.
    bus.write32(0x04001000u, 0x2401002Au); // ADDIU r1,r0,42.
    bus.write32(0x04001004u, 0x2422FFFEu); // ADDIU r2,r1,-2.
    bus.write32(0x04001008u, 0x4A0208D0u); // VADD v3,v1,v2[e=0].
    bus.write32(0x0400100Cu, 0x40032000u); // MFC0 r3, SP_STATUS.
    bus.write32(0x04001010u, 0x48041800u); // MFC2 r4, v3[e=0].
    bus.write32(0x04001014u, 0x0000000Du); // BREAK.
    for (std::uint8_t lane = 0; lane < 8; ++lane) {
        emulator.console().sp().rsp().set_vector_element(1, lane, static_cast<std::uint16_t>(100u + lane));
        emulator.console().sp().rsp().set_vector_element(2, lane, static_cast<std::uint16_t>(10u + lane));
    }
    bus.write32(0x04040010u, 1u << 8); // Interrupt on break.
    bus.write32(0x04040010u, 1u); // Clear HALT and start RSP.
    CHECK(emulator.console().sp().run_rsp(16) == 6u);
    CHECK(emulator.console().sp().rsp().reg(1) == 42u);
    CHECK(emulator.console().sp().rsp().reg(2) == 40u);
    CHECK(emulator.console().sp().rsp().reg(3) == (1u << 6));
    CHECK(emulator.console().sp().rsp().reg(4) == 110u);
    CHECK(emulator.console().sp().rsp().vector_element(3, 0) == 110u);
    CHECK(emulator.console().sp().rsp().vector_element(3, 7) == 124u);
    CHECK(emulator.console().sp().rsp().broke());
    CHECK((bus.read32(0x04040010u) & 3u) == 3u);
    CHECK((bus.read32(0x04300008u) & 1u) != 0);
    bus.write32(0x04040010u, 1u << 3); // Clear SP interrupt.
    CHECK((bus.read32(0x04300008u) & 1u) == 0);
    bus.write32(0x04040010u, 1u << 2); // Clear BROKE.
    CHECK(!emulator.console().sp().rsp().broke());
    bus.write32(0x04080000u, 0u);
    bus.write32(0x04040010u, 1u << 6); // Enable single-step.
    bus.write32(0x04040010u, 1u); // Release HALT.
    CHECK(emulator.console().sp().run_rsp(16) == 1u);
    CHECK(emulator.console().sp().rsp().reg(1) == 42u);
    CHECK((bus.read32(0x04040010u) & 1u) != 0); // Single-step reasserts HALT.


    // Reality Display Processor command FIFO: set image, fill color,
    // fill rectangle, update CURRENT, and assert DP interrupt on FullSync.
    bus.write64(0x00000800u, 0x3F10000300001000ull); // RGBA16, width 4, image at 0x1000.
    bus.write64(0x00000808u, 0x37000000F80107C1ull); // SetFillColor.
    bus.write64(0x00000810u, 0x3600000000100010ull); // Fill rectangle (0,0)-(4,4).
    bus.write64(0x00000818u, 0x2900000000000000ull); // FullSync.
    bus.write32(0x04100000u, 0x00000800u); // DP_START.
    bus.write32(0x04100004u, 0x00000820u); // DP_END starts FIFO processing.
    CHECK(emulator.console().dp().current() == 0x820u);
    CHECK(emulator.console().dp().commands_executed() == 4u);
    CHECK(emulator.console().dp().color_image_address() == 0x1000u);
    CHECK(emulator.console().dp().color_image_width() == 4u);
    CHECK(bus.read16(0x1000u) == 0xF801u);
    CHECK(bus.read16(0x1002u) == 0x07C1u);
    CHECK(bus.read16(0x1006u) == 0x07C1u);
    CHECK((bus.read32(0x04300008u) & (1u << 5)) != 0);

    // XBUS mode consumes the same 64-bit command stream from RSP DMEM.
    emulator.console().mi().set_interrupt(MipsInterface::Interrupt::DisplayProcessor, false);
    const std::uint64_t dmem_fill_color = 0x37000000ABCDEF01ull;
    for (unsigned i = 0; i < 8; ++i)
        emulator.console().sp().rsp().write_dmem(static_cast<std::uint16_t>(0x100u + i),
            static_cast<std::uint8_t>(dmem_fill_color >> ((7u - i) * 8u)));
    bus.write32(0x0410000Cu, 0x00000002u); // Set XBUS_DMEM.
    bus.write32(0x04100000u, 0x00000100u);
    bus.write32(0x04100004u, 0x00000108u);
    CHECK(emulator.console().dp().commands_executed() == 5u);
    CHECK(emulator.console().dp().fill_color() == 0xABCDEF01u);

    // RSP vector multiply/accumulate and compare/clip behavior.
    Rsp vector_rsp;
    vector_rsp.reset();
    const auto encode_vector = [](std::uint8_t fn, std::uint8_t e = 0,
                                  std::uint8_t vt = 2, std::uint8_t vs = 1,
                                  std::uint8_t vd = 3) {
        return (0x12u << 26) | (1u << 25) | (static_cast<std::uint32_t>(e) << 21) |
               (static_cast<std::uint32_t>(vt) << 16) |
               (static_cast<std::uint32_t>(vs) << 11) |
               (static_cast<std::uint32_t>(vd) << 6) | fn;
    };
    const auto execute_vector = [&](std::uint8_t fn, std::uint8_t e = 0,
                                    std::uint8_t vt = 2, std::uint8_t vs = 1,
                                    std::uint8_t vd = 3) {
        const auto op = encode_vector(fn, e, vt, vs, vd);
        vector_rsp.write_imem(0, static_cast<std::uint8_t>(op >> 24));
        vector_rsp.write_imem(1, static_cast<std::uint8_t>(op >> 16));
        vector_rsp.write_imem(2, static_cast<std::uint8_t>(op >> 8));
        vector_rsp.write_imem(3, static_cast<std::uint8_t>(op));
        vector_rsp.set_pc(0);
        vector_rsp.set_halted(false);
        return vector_rsp.run(1) == 1u;
    };
    for (std::uint8_t lane = 0; lane < 8; ++lane) {
        vector_rsp.set_vector_element(1, lane, 0x4000u);
        vector_rsp.set_vector_element(2, lane, 0x4000u);
    }
    CHECK(execute_vector(0x00)); // VMULF: (0.5 * 0.5) rounded to 1.15.
    CHECK(vector_rsp.vector_element(3, 0) == 0x2000u);
    CHECK(execute_vector(0x1D, 1, 0, 0, 4)); // VSAR ACC_MD.
    CHECK(vector_rsp.vector_element(4, 0) == 0x2000u);
    CHECK(execute_vector(0x08)); // VMACF adds another 0.25 without discarding precision.
    CHECK(vector_rsp.vector_element(3, 0) == 0x4000u);
    CHECK(execute_vector(0x1D, 1, 0, 0, 4));
    CHECK(vector_rsp.vector_element(4, 0) == 0x4000u);


    // VSAR uses element 0/1/2 for accumulator HI/MD/LO, respectively.
    CHECK(execute_vector(0x1D, 0, 0, 0, 4));
    CHECK(vector_rsp.vector_element(4, 0) == 0u);
    CHECK(execute_vector(0x1D, 2, 0, 0, 4));
    CHECK(vector_rsp.vector_element(4, 0) == 0x8000u);

    // VABS conditionally negates VT according to the signed VS lane.
    vector_rsp.set_vector_element(1, 0, 0xFFFFu);
    vector_rsp.set_vector_element(2, 0, 0x8000u);
    vector_rsp.set_vector_element(1, 1, 0u);
    vector_rsp.set_vector_element(2, 1, 0x1234u);
    vector_rsp.set_vector_element(1, 2, 1u);
    vector_rsp.set_vector_element(2, 2, 0xFF00u);
    CHECK(execute_vector(0x13)); // VABS.
    CHECK(vector_rsp.vector_element(3, 0) == 0x7FFFu);
    CHECK(vector_rsp.vector_element(3, 1) == 0u);
    CHECK(vector_rsp.vector_element(3, 2) == 0xFF00u);

    // Partial products preserve the distinct signed/unsigned operand formats.
    vector_rsp.set_vector_element(1, 0, 0x0001u);
    vector_rsp.set_vector_element(2, 0, 0x0002u);
    CHECK(execute_vector(0x04)); // VMUDL: unsigned product >> 16.
    CHECK(vector_rsp.vector_element(3, 0) == 0u);
    CHECK(execute_vector(0x1D, 2, 0, 0, 4)); // ACC_LO.
    CHECK(vector_rsp.vector_element(4, 0) == 0u);
    CHECK(execute_vector(0x07)); // VMUDH: signed product shifted into ACC[47:16].
    CHECK(vector_rsp.vector_element(3, 0) == 2u);


    // VMOV uses the element field as a source lane and VS as the destination lane.
    vector_rsp.set_vector_element(2, 5, 0xABCDu);
    vector_rsp.set_vector_element(4, 2, 0x1234u);
    CHECK(execute_vector(0x33, 5, 2, 3, 4)); // VMOV v4[3],v2[5].
    CHECK(vector_rsp.vector_element(4, 3) == 0xABCDu);
    CHECK(vector_rsp.vector_element(4, 2) == 0x1234u);
    CHECK(execute_vector(0x37)); // VNOP.

    // Scalar divider instructions use the RSP's shared reciprocal/rsqrt
    // lookup unit, including its staged high/low 32-bit input path.
    vector_rsp.set_vector_element(2, 0, 0x4000u);
    CHECK(execute_vector(0x30, 0, 2, 3, 4)); // VRCP v4[3],v2[0].
    CHECK(vector_rsp.vector_element(4, 3) == 0xFFFFu);
    CHECK(execute_vector(0x32, 0, 2, 4, 5)); // VRCPH returns previous high half.
    CHECK(vector_rsp.vector_element(5, 4) == 0x0001u);
    vector_rsp.set_vector_element(2, 0, 0x0000u);
    CHECK(execute_vector(0x31, 0, 2, 2, 5)); // VRCPL completes 0x40000000.
    CHECK(vector_rsp.vector_element(5, 2) == 0x0001u);
    vector_rsp.set_vector_element(2, 0, 0x4000u);
    CHECK(execute_vector(0x34, 0, 2, 3, 6)); // VRSQ.
    CHECK(vector_rsp.vector_element(6, 3) == 0xFF80u);
    CHECK(execute_vector(0x36, 0, 2, 4, 7)); // VRSQH.
    CHECK(vector_rsp.vector_element(7, 4) == 0x00FFu);
    vector_rsp.set_vector_element(2, 0, 0x0000u);
    CHECK(execute_vector(0x35, 0, 2, 2, 7)); // VRSQL completes 0x40000000.
    CHECK(vector_rsp.vector_element(7, 2) == 0xFFFFu);
    vector_rsp.set_vector_element(2, 0, 0u);
    CHECK(execute_vector(0x30, 0, 2, 0, 8)); // VRCP(0) saturates to 0x7FFFFFFF.
    CHECK(vector_rsp.vector_element(8, 0) == 0xFFFFu);
    CHECK(execute_vector(0x32, 0, 2, 1, 8));
    CHECK(vector_rsp.vector_element(8, 1) == 0x7FFFu);

    // DIV_IN remains staged across unrelated instructions until the L
    // operation consumes it. Standalone VRCPL sign-extends its 16-bit input.
    vector_rsp.set_vector_element(2, 0, 0x4000u);
    CHECK(execute_vector(0x32, 0, 2, 0, 8));
    CHECK(execute_vector(0x37)); // Independent VNOP between H and L.
    vector_rsp.set_vector_element(2, 0, 0u);
    CHECK(execute_vector(0x31, 0, 2, 0, 8));
    CHECK(vector_rsp.vector_element(8, 0) == 0x0001u);
    vector_rsp.set_vector_element(2, 0, 0xFFFFu);
    CHECK(execute_vector(0x31, 0, 2, 0, 8)); // No H: sign-extended -1.
    CHECK(vector_rsp.vector_element(8, 0) == 0x3FFFu);

    // The single-lane divide operations also copy the selected VT vector into
    // the accumulator low slice.
    for (unsigned lane = 0; lane < 8; ++lane)
        vector_rsp.set_vector_element(2, static_cast<std::uint8_t>(lane),
                                      static_cast<std::uint16_t>(0x1100u + lane));
    CHECK(execute_vector(0x30, 0, 2, 0, 8));
    CHECK(execute_vector(0x1D, 2, 0, 0, 9)); // VSAR ACC_LO.
    for (unsigned lane = 0; lane < 8; ++lane)
        CHECK(vector_rsp.vector_element(9, static_cast<std::uint8_t>(lane)) ==
              static_cast<std::uint16_t>(0x1100u + lane));

    // MPEG DCT round, inverse quantization and accumulator oddification.
    for (unsigned lane = 0; lane < 8; ++lane) {
        vector_rsp.set_vector_element(1, static_cast<std::uint8_t>(lane), 0x0080u);
        vector_rsp.set_vector_element(2, static_cast<std::uint8_t>(lane), 0x0080u);
    }
    CHECK(execute_vector(0x03)); // VMULQ.
    CHECK(vector_rsp.vector_element(3, 0) == 0x2000u);
    CHECK(execute_vector(0x0B)); // VMACQ.
    CHECK((vector_rsp.vector_element(3, 0) & 0x000Fu) == 0u);
    CHECK(execute_vector(0x07)); // Seed a positive accumulator.
    CHECK(execute_vector(0x02, 0, 2, 1, 3)); // VRNDP.
    CHECK(execute_vector(0x0A, 0, 2, 1, 3)); // VRNDN.

    // VRNDP adds VT when ACC is nonnegative, including the zero case.
    for (unsigned lane = 0; lane < 8; ++lane) {
        vector_rsp.set_vector_element(1, static_cast<std::uint8_t>(lane), 0x0080u);
        vector_rsp.set_vector_element(2, static_cast<std::uint8_t>(lane), 0x0080u);
    }
    CHECK(execute_vector(0x04)); // VMUDL clears ACC to zero for these inputs.
    CHECK(execute_vector(0x02, 0, 2, 1, 3)); // VRNDP must add at ACC == 0.
    CHECK(vector_rsp.vector_element(3, 0) == 0x0080u);

    // VLT/VEQ/VNE/VGE select VS or VT and update only VCC_LO.
    const std::uint16_t left_values[8] = {1u, 5u, 7u, 9u, 0xFFFFu, 0u, 10u, 4u};
    const std::uint16_t right_values[8] = {2u, 5u, 6u, 9u, 1u, 1u, 9u, 5u};
    for (unsigned lane = 0; lane < 8; ++lane) {
        vector_rsp.set_vector_element(1, static_cast<std::uint8_t>(lane), left_values[lane]);
        vector_rsp.set_vector_element(2, static_cast<std::uint8_t>(lane), right_values[lane]);
    }
    CHECK(execute_vector(0x20)); // VLT
    CHECK((vector_rsp.vcc() & 0x00FFu) == 0x00B1u);
    CHECK(vector_rsp.vco() == 0u && vector_rsp.vce() == 0u);
    CHECK(vector_rsp.vector_element(3, 0) == 1u && vector_rsp.vector_element(3, 2) == 6u);
    CHECK(execute_vector(0x21)); // VEQ
    CHECK((vector_rsp.vcc() & 0x00FFu) == 0x000Au);
    CHECK(execute_vector(0x22)); // VNE
    CHECK((vector_rsp.vcc() & 0x00FFu) == 0x00F5u);
    CHECK(execute_vector(0x23)); // VGE
    CHECK((vector_rsp.vcc() & 0x00FFu) == 0x004Eu);

    // Broadcast element 8 selects lane zero for all eight operations.
    vector_rsp.set_vector_element(2, 0, 3u);
    for (unsigned lane = 0; lane < 8; ++lane)
        vector_rsp.set_vector_element(1, static_cast<std::uint8_t>(lane), static_cast<std::uint16_t>(lane + 1u));
    CHECK(execute_vector(0x20, 8)); // VLT with VT[0] broadcast.
    CHECK(vector_rsp.vector_element(3, 0) == 1u);
    CHECK(vector_rsp.vector_element(3, 1) == 2u);
    CHECK(vector_rsp.vector_element(3, 3) == 3u);

    // VCH records sign/clip state in VCO, VCC and VCE; VCL consumes it.
    vector_rsp.set_vector_element(1, 0, 0xFFF0u); // -16
    vector_rsp.set_vector_element(2, 0, 0x0010u); // +16
    CHECK(execute_vector(0x25)); // VCH
    CHECK((vector_rsp.vco() & 1u) != 0);
    CHECK((vector_rsp.vcc() & 1u) != 0);
    CHECK(execute_vector(0x24)); // VCL
    CHECK((vector_rsp.vco() & 0xFFFFu) == 0u);
    CHECK((vector_rsp.vce() & 1u) == 0u);

    // VSUBC supplies both borrow and not-equal bits to extended comparisons.
    vector_rsp.set_vector_element(1, 0, 1u);
    vector_rsp.set_vector_element(2, 0, 2u);
    CHECK(execute_vector(0x15)); // VSUBC
    CHECK((vector_rsp.vco() & 0x0101u) == 0x0101u);
    vector_rsp.set_vector_element(1, 0, 2u);
    vector_rsp.set_vector_element(2, 0, 2u);
    CHECK(execute_vector(0x20)); // VLT consumes VCO's extended-precision equality state.
    CHECK((vector_rsp.vcc() & 1u) != 0);

    // VCH's one-bit edge case is carried into VCE for the following VCL.
    vector_rsp.set_vector_element(1, 0, 0xFFEFu); // -17
    vector_rsp.set_vector_element(2, 0, 0x0010u); // +16
    CHECK(execute_vector(0x25)); // VCH: VS == -VT - 1.
    CHECK((vector_rsp.vce() & 1u) != 0);
    CHECK((vector_rsp.vco() & 0x0101u) == 0x0001u);
    CHECK(execute_vector(0x24)); // VCL consumes VCE.
    CHECK((vector_rsp.vce() & 1u) == 0u);

    // CTC2/CFC2-visible flags remain 16-bit values and can be seeded for clips.
    const auto ctc2_vco = (0x12u << 26) | (6u << 21) | (1u << 16);
    vector_rsp.set_reg(1, 0xA55Au);
    vector_rsp.write_imem(0, static_cast<std::uint8_t>(ctc2_vco >> 24));
    vector_rsp.write_imem(1, static_cast<std::uint8_t>(ctc2_vco >> 16));
    vector_rsp.write_imem(2, static_cast<std::uint8_t>(ctc2_vco >> 8));
    vector_rsp.write_imem(3, static_cast<std::uint8_t>(ctc2_vco));
    vector_rsp.set_pc(0);
    vector_rsp.set_halted(false);
    CHECK(vector_rsp.run(1) == 1u);
    CHECK(vector_rsp.vco() == 0xA55Au);



    // Scalar load-use and vector/divider write-after-read hazards consume
    // deterministic RSP cycles without changing the instruction budget.
    Rsp timing_rsp;
    timing_rsp.reset();
    timing_rsp.write_dmem(0, 0x12u);
    timing_rsp.write_dmem(1, 0x34u);
    timing_rsp.write_dmem(2, 0x56u);
    timing_rsp.write_dmem(3, 0x78u);
    const std::uint32_t load_use[] = {0x8C010000u, 0x24220001u}; // LW r1,0(r0); ADDIU r2,r1,1.
    for (unsigned i = 0; i < 2; ++i) {
        const auto instruction = load_use[i];
        for (unsigned byte = 0; byte < 4; ++byte)
            timing_rsp.write_imem(static_cast<std::uint16_t>(i * 4u + byte),
                                  static_cast<std::uint8_t>(instruction >> ((3u - byte) * 8u)));
    }
    timing_rsp.set_pc(0);
    timing_rsp.set_halted(false);
    CHECK(timing_rsp.step());
    CHECK(timing_rsp.step());
    CHECK(timing_rsp.reg(2) == 0x12345679u);
    CHECK(timing_rsp.cycle_count() == 4u);
    CHECK(timing_rsp.stall_cycles() == 2u);

    Rsp load_store_timing_rsp;
    load_store_timing_rsp.reset();
    load_store_timing_rsp.set_reg(2, 0xAABBCCDDu);
    const std::uint32_t load_store_program[] = {
        0x8C010000u, // LW r1,0(r0).
        0x8C030000u, // LW r3,0(r0).
        0xAC020004u  // SW r2,4(r0): two cycles after the first load.
    };
    for (unsigned i = 0; i < 3; ++i) {
        const auto instruction = load_store_program[i];
        for (unsigned byte = 0; byte < 4; ++byte)
            load_store_timing_rsp.write_imem(static_cast<std::uint16_t>(i * 4u + byte),
                static_cast<std::uint8_t>(instruction >> ((3u - byte) * 8u)));
    }
    load_store_timing_rsp.set_pc(0);
    load_store_timing_rsp.set_halted(false);
    CHECK(load_store_timing_rsp.step());
    CHECK(load_store_timing_rsp.step());
    CHECK(load_store_timing_rsp.step());
    CHECK(load_store_timing_rsp.stall_cycles() == 1u);
    CHECK(load_store_timing_rsp.read_dmem(4) == 0xAAu);

    Rsp branch_timing_rsp;
    branch_timing_rsp.reset();
    const std::uint32_t branch_program[] = {
        0x10000001u, // BEQ r0,r0,+1.
        0x24010005u, // Delay slot.
        0x24020006u  // Branch target.
    };
    for (unsigned i = 0; i < 3; ++i) {
        const auto instruction = branch_program[i];
        for (unsigned byte = 0; byte < 4; ++byte)
            branch_timing_rsp.write_imem(static_cast<std::uint16_t>(i * 4u + byte),
                static_cast<std::uint8_t>(instruction >> ((3u - byte) * 8u)));
    }
    branch_timing_rsp.set_pc(0);
    branch_timing_rsp.set_halted(false);
    CHECK(branch_timing_rsp.step());
    CHECK(branch_timing_rsp.step());
    CHECK(branch_timing_rsp.step());
    CHECK(branch_timing_rsp.reg(1) == 5u && branch_timing_rsp.reg(2) == 6u);
    CHECK(branch_timing_rsp.stall_cycles() == 1u);

    Rsp vector_timing_rsp;
    vector_timing_rsp.reset();
    const auto vector_multiply = encode_vector(0x00, 0, 2, 1, 3);
    const auto vector_add = encode_vector(0x10, 0, 2, 3, 4);
    for (unsigned i = 0; i < 2; ++i) {
        const auto instruction = i == 0 ? vector_multiply : vector_add;
        for (unsigned byte = 0; byte < 4; ++byte)
            vector_timing_rsp.write_imem(static_cast<std::uint16_t>(i * 4u + byte),
                static_cast<std::uint8_t>(instruction >> ((3u - byte) * 8u)));
    }
    for (unsigned lane = 0; lane < 8; ++lane) {
        vector_timing_rsp.set_vector_element(1, static_cast<std::uint8_t>(lane), 0x1000u);
        vector_timing_rsp.set_vector_element(2, static_cast<std::uint8_t>(lane), 0x1000u);
    }
    vector_timing_rsp.set_pc(0);
    vector_timing_rsp.set_halted(false);
    CHECK(vector_timing_rsp.step());
    CHECK(vector_timing_rsp.step());
    CHECK(vector_timing_rsp.stall_cycles() == 3u);

    // A device callback can synchronously advance another device on the
    // same timeline. The outer run must not rewind or strand due events.
    DeviceScheduler nested_scheduler;
    unsigned nested_events = 0;
    (void)nested_scheduler.schedule_at(3, [&] {
        ++nested_events;
        (void)nested_scheduler.schedule_after(2, [&] { ++nested_events; });
        nested_scheduler.run_until(9);
    });
    nested_scheduler.run_until(4);
    CHECK(nested_events == 2u);
    CHECK(nested_scheduler.now() == 9u);
    CHECK(nested_scheduler.schedule_after(1, [&] { ++nested_events; }) != 0u);
    nested_scheduler.run_until(10);
    CHECK(nested_events == 3u);

    // RSP instruction and dependency-stall cycles advance the shared
    // RCP scheduler at three master ticks per RSP cycle.
    N64 rsp_clock_console;
    const std::uint32_t rsp_nop = 0u;
    for (unsigned byte = 0; byte < 4; ++byte)
        rsp_clock_console.sp().rsp().write_imem(static_cast<std::uint16_t>(byte),
            static_cast<std::uint8_t>(rsp_nop >> ((3u - byte) * 8u)));
    rsp_clock_console.sp().rsp().set_pc(0);
    rsp_clock_console.sp().rsp().set_halted(false);
    CHECK(rsp_clock_console.sp().run_rsp(1) == 1u);
    CHECK(rsp_clock_console.sp().rsp().cycle_count() == 1u);
    CHECK(rsp_clock_console.scheduler().now() == DeviceScheduler::RcpCycleTicks);

    // RSP REGIMM link variants write the return address only when taken.
    Rsp branch_link_rsp;
    branch_link_rsp.reset();
    const auto rsp_bltzal = (0x01u << 26) | (1u << 21) | (16u << 16) | 1u;
    branch_link_rsp.write_imem(0, static_cast<std::uint8_t>(rsp_bltzal >> 24));
    branch_link_rsp.write_imem(1, static_cast<std::uint8_t>(rsp_bltzal >> 16));
    branch_link_rsp.write_imem(2, static_cast<std::uint8_t>(rsp_bltzal >> 8));
    branch_link_rsp.write_imem(3, static_cast<std::uint8_t>(rsp_bltzal));
    branch_link_rsp.set_reg(1, 0xFFFFFFFFu);
    branch_link_rsp.set_pc(0);
    branch_link_rsp.set_halted(false);
    CHECK(branch_link_rsp.run(1) == 1u);
    CHECK(branch_link_rsp.reg(31) == 8u);
    CHECK(branch_link_rsp.pc() == 4u); // Delay slot remains in place.
    CHECK(branch_link_rsp.run(1) == 1u);
    CHECK(branch_link_rsp.pc() == 8u);

    // RSP LQV/LRV and SQV/SRV combine into complete 128-bit transfers
    // without wrapping bytes inside the vector register.
    const auto run_vector_memory = [&](bool load, std::uint8_t subop, std::uint32_t address,
                                       std::uint8_t element = 0) {
        const auto instruction = ((load ? 0x32u : 0x3Au) << 26) | (1u << 21) |
                                 (2u << 16) | (static_cast<std::uint32_t>(subop) << 11) |
                                 (static_cast<std::uint32_t>(element) << 7);
        vector_rsp.set_reg(1, address);
        vector_rsp.write_imem(0, static_cast<std::uint8_t>(instruction >> 24));
        vector_rsp.write_imem(1, static_cast<std::uint8_t>(instruction >> 16));
        vector_rsp.write_imem(2, static_cast<std::uint8_t>(instruction >> 8));
        vector_rsp.write_imem(3, static_cast<std::uint8_t>(instruction));
        vector_rsp.set_pc(0);
        vector_rsp.set_halted(false);
        return vector_rsp.run(1) == 1u;
    };
    for (unsigned i = 0; i < 8; ++i) {
        vector_rsp.write_dmem(static_cast<std::uint16_t>(0x28u + i), static_cast<std::uint8_t>(0xA0u + i));
        vector_rsp.write_dmem(static_cast<std::uint16_t>(0x30u + i), static_cast<std::uint8_t>(0xB0u + i));
    }
    CHECK(run_vector_memory(true, 4, 0x28u)); // LQV: first aligned-boundary segment.
    CHECK(run_vector_memory(true, 5, 0x38u)); // LRV: remaining segment.
    for (unsigned i = 0; i < 4; ++i)
        CHECK(vector_rsp.vector_element(2, static_cast<std::uint8_t>(i)) ==
              static_cast<std::uint16_t>(((0xA0u + i * 2u) << 8) | (0xA1u + i * 2u)));
    for (unsigned i = 0; i < 4; ++i)
        CHECK(vector_rsp.vector_element(2, static_cast<std::uint8_t>(i + 4u)) ==
              static_cast<std::uint16_t>(((0xB0u + i * 2u) << 8) | (0xB1u + i * 2u)));
    CHECK(run_vector_memory(false, 4, 0x48u)); // SQV.
    CHECK(run_vector_memory(false, 5, 0x58u)); // SRV.
    for (unsigned i = 0; i < 8; ++i) {
        CHECK(vector_rsp.read_dmem(static_cast<std::uint16_t>(0x48u + i)) == static_cast<std::uint8_t>(0xA0u + i));
        CHECK(vector_rsp.read_dmem(static_cast<std::uint16_t>(0x50u + i)) == static_cast<std::uint8_t>(0xB0u + i));
    }


    // LTV/STV transpose a diagonal across an eight-register group; LWV/SWV
    // wrap the vector byte index while transferring a full 16-byte block.
    for (unsigned i = 0; i < 8; ++i) {
        const auto value = static_cast<std::uint16_t>(0x1100u + i);
        vector_rsp.write_dmem(static_cast<std::uint16_t>(0x60u + i * 2u), static_cast<std::uint8_t>(value >> 8));
        vector_rsp.write_dmem(static_cast<std::uint16_t>(0x61u + i * 2u), static_cast<std::uint8_t>(value));
    }
    CHECK(run_vector_memory(true, 11, 0x60u)); // LTV.
    for (unsigned i = 0; i < 8; ++i)
        CHECK(vector_rsp.vector_element(static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i)) ==
              static_cast<std::uint16_t>(0x1100u + i));
    CHECK(run_vector_memory(false, 11, 0x70u)); // STV.
    for (unsigned i = 0; i < 8; ++i) {
        CHECK(vector_rsp.read_dmem(static_cast<std::uint16_t>(0x70u + i * 2u)) == 0x11u);
        CHECK(vector_rsp.read_dmem(static_cast<std::uint16_t>(0x71u + i * 2u)) == static_cast<std::uint8_t>(i));
    }
    for (unsigned i = 0; i < 8; ++i)
        vector_rsp.set_vector_element(2, static_cast<std::uint8_t>(i),
            static_cast<std::uint16_t>(((0x20u + i * 2u) << 8) | (0x21u + i * 2u)));
    CHECK(run_vector_memory(false, 10, 0x80u, 4)); // SWV.
    for (unsigned i = 0; i < 16; ++i) {
        const auto byte_index = static_cast<std::uint8_t>((4u + i) & 15u);
        const auto lane = vector_rsp.vector_element(2, static_cast<std::uint8_t>(byte_index >> 1));
        const auto expected = static_cast<std::uint8_t>((byte_index & 1u) == 0 ? lane >> 8 : lane);
        CHECK(vector_rsp.read_dmem(static_cast<std::uint16_t>(0x80u + i)) == expected);
    }


    CHECK(run_vector_memory(false, 4, 0x98u, 4)); // SQV with a wrapped vector start.
    CHECK(run_vector_memory(false, 5, 0xA8u, 4)); // SRV continues at the prior 16-byte boundary.
    for (unsigned i = 0; i < 8; ++i) {
        const auto first_index = static_cast<std::uint8_t>(4u + i);
        const auto first_lane = vector_rsp.vector_element(2, static_cast<std::uint8_t>(first_index >> 1));
        const auto first_byte = static_cast<std::uint8_t>((first_index & 1u) == 0 ? first_lane >> 8 : first_lane);
        CHECK(vector_rsp.read_dmem(static_cast<std::uint16_t>(0x98u + i)) == first_byte);
        const auto second_index = static_cast<std::uint8_t>((12u + i) & 15u);
        const auto second_lane = vector_rsp.vector_element(2, static_cast<std::uint8_t>(second_index >> 1));
        const auto second_byte = static_cast<std::uint8_t>((second_index & 1u) == 0 ? second_lane >> 8 : second_lane);
        CHECK(vector_rsp.read_dmem(static_cast<std::uint16_t>(0xA0u + i)) == second_byte);
    }

    // The RCP's MIPS Interface aggregates device interrupts onto CPU Cause.IP2.
    CHECK(bus.read32(0x04300004u) == MipsInterface::Version);
    bus.write32(0x0430000Cu, 1u << 11); // Set the VI interrupt mask.
    emulator.console().mi().set_interrupt(MipsInterface::Interrupt::Video, true);
    CHECK(bus.read32(0x04300008u) == (1u << 3));
    CHECK((cpu.cp0().cause() & (1ull << 10)) != 0);
    cpu.cp0().write(12, (1ull << 22) | 1ull | (1ull << 10)); // BEV, IE, IM2.
    bus.write32(0x00001000u, 0u);
    cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::Interrupt);
    cpu.reset();
    bus.write32(0x0430000Cu, 1u << 3); // Clear the VI mask.
    CHECK(!emulator.console().mi().interrupt_pending());
    CHECK((cpu.cp0().cause() & (1ull << 10)) == 0);
    emulator.console().mi().set_interrupt(MipsInterface::Interrupt::Video, false);
    constexpr std::uint32_t code_base = 0x00001000u;
    constexpr std::uint32_t virtual_code_base = 0x80001000u;
    const std::uint32_t program[] = {
        0x24010005u, 0x24020007u, 0x00221821u, 0x00222024u,
        0xAD430000u, 0x8D450000u, 0x10A30002u, 0x24060001u,
        0x24070063u, 0x2408002Au
    };
    for (std::size_t i = 0; i < std::size(program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), program[i]);

    // Data accesses must use a valid virtual segment. KSEG0 is directly mapped;
    // 0x00000100 would be KUSEG and correctly faults without a TLB entry.
    cpu.set_reg(10, 0xFFFFFFFF80000100ull);
    cpu.set_pc(virtual_code_base);
    for (int i = 0; i < 8; ++i)
        CHECK(cpu.step());
    CHECK(cpu.reg(1) == 5 && cpu.reg(2) == 7);
    CHECK(cpu.reg(3) == 12 && cpu.reg(4) == 5 && cpu.reg(5) == 12);
    CHECK(cpu.reg(6) == 1 && cpu.reg(7) == 0);
    CHECK(cpu.pc() == virtual_code_base + 9u * 4u);
    CHECK(cpu.step() && cpu.reg(8) == 42);

    cpu.reset();
    bus.write32(code_base, 0x3C017FFFu);
    bus.write32(code_base + 4, 0x3421FFFFu);
    bus.write32(code_base + 8, 0x20220001u);
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step() && cpu.step());
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::ArithmeticOverflow);

    cpu.reset();
    cpu.set_reg(1, 0x101u);
    bus.write32(code_base, 0x84220000u);
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::AddressErrorLoad);
    CHECK(cpu.bad_vaddr() == 0x101u && cpu.fault_pc() == virtual_code_base);

    cpu.reset();
    cpu.set_pc(virtual_code_base + 2u);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::AddressErrorFetch);
    CHECK(cpu.bad_vaddr() == virtual_code_base + 2u);

    std::vector<int> order;
    auto& scheduler = emulator.console().scheduler();
    const auto scheduler_base = scheduler.now();
    [[maybe_unused]] const auto first_event =
        scheduler.schedule_at(scheduler_base + 12, [&] { order.push_back(2); });
    [[maybe_unused]] const auto earlier_event =
        scheduler.schedule_at(scheduler_base + 5, [&] { order.push_back(1); });
    const auto cancelled = scheduler.schedule_at(scheduler_base + 12, [&] { order.push_back(99); });
    CHECK(scheduler.cancel(cancelled));
    scheduler.run_until(scheduler_base + 11);
    CHECK((order == std::vector<int>{1}));
    scheduler.run_until(scheduler_base + 12);
    CHECK((order == std::vector<int>{1, 2}));
    CHECK(scheduler.now() == scheduler_base + 12);

    emulator.reset();
    CHECK(emulator.console().bus().read32(0) == 0);
    // Additional VR4300 integer operations: HI/LO, multiply/divide,
    // conditional moves, 64-bit arithmetic and REGIMM branch delay slots.
    cpu.reset();
    const std::uint32_t integer_program[] = {
        0x24010006u, // ADDIU r1, r0, 6
        0x24020007u, // ADDIU r2, r0, 7
        0x00220018u, // MULT r1, r2
        0x00001812u, // MFLO r3
        0x00002010u, // MFHI r4
        0x0022001Au, // DIV r1, r2
        0x00002812u, // MFLO r5
        0x00003010u, // MFHI r6
        0x24070001u, // ADDIU r7, r0, 1
        0x00E1400Au, // MOVZ r8, r7, r1 (not moved)
        0x04010002u, // BGEZ r0, target
        0x24090009u, // delay slot
        0x240A000Au, // skipped
        0x640B0005u  // DADDIU r11, r0, 5
    };
    for (std::size_t i = 0; i < std::size(integer_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), integer_program[i]);
    cpu.set_pc(virtual_code_base);
    for (int i = 0; i < 13; ++i)
        CHECK(cpu.step());
    CHECK(cpu.reg(3) == 42 && cpu.reg(4) == 0);
    CHECK(cpu.reg(5) == 0 && cpu.reg(6) == 6);
    CHECK(cpu.reg(8) == 0 && cpu.reg(9) == 9 && cpu.reg(10) == 0);
    CHECK(cpu.reg(11) == 5);

    // Branch-likely instructions execute the delay slot only when taken.
    cpu.reset();
    const std::uint32_t branch_likely_program[] = {
        0x24010000u, // ADDIU r1, r0, 0
        0x58200002u, // BLEZL r1, target
        0x24020002u, // Taken delay slot
        0x24030003u, // Skipped
        0x24040004u, // BLEZL target
        0x5C200002u, // BGTZL r1, target (not taken)
        0x24050006u, // Annulled delay slot
        0x24060007u  // Continues after annulled slot
    };
    for (std::size_t i = 0; i < std::size(branch_likely_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), branch_likely_program[i]);
    cpu.set_pc(virtual_code_base);
    for (int i = 0; i < 6; ++i) CHECK(cpu.step());
    CHECK(cpu.reg(2) == 2 && cpu.reg(3) == 0 && cpu.reg(4) == 4);
    CHECK(cpu.reg(5) == 0 && cpu.reg(6) == 7);

    // VR4300 LL/SC reservation behavior.
    cpu.reset();
    bus.write32(0x00008000u, 0x11223344u);
    cpu.set_reg(2, 0xFFFFFFFF80008000ull);
    const std::uint32_t llsc_program[] = {
        0xC0410000u, // LL r1, 0(r2)
        0x24015678u, // ADDIU r1, r0, 0x5678
        0xE0410000u, // SC r1, 0(r2)
        0x8C430000u  // LW r3, 0(r2)
    };
    for (std::size_t i = 0; i < std::size(llsc_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), llsc_program[i]);
    cpu.set_pc(virtual_code_base);
    for (int i = 0; i < 4; ++i) CHECK(cpu.step());
    CHECK(cpu.reg(1) == 1u && cpu.reg(3) == 0x5678u);
    CHECK(cpu.cp0().read(17) == 0x8000u);
    CHECK(cpu.caches().read32(0x00008000u) == 0x5678u);

    // A write to the reserved granule invalidates the reservation; SC fails.
    cpu.reset();
    bus.write32(0x00008000u, 0x11223344u);
    cpu.set_reg(2, 0xFFFFFFFF80008000ull);
    cpu.set_reg(4, 0xAABBCCDDu);
    const std::uint32_t failed_sc_program[] = {
        0xC0410000u, // LL r1, 0(r2)
        0xAC440000u, // SW r4, 0(r2), invalidates reservation
        0xE0410000u  // SC r1, 0(r2) must fail
    };
    for (std::size_t i = 0; i < std::size(failed_sc_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), failed_sc_program[i]);
    cpu.set_pc(virtual_code_base);
    for (int i = 0; i < 3; ++i) CHECK(cpu.step());
    CHECK(cpu.reg(1) == 0u && cpu.caches().read32(0x00008000u) == 0xAABBCCDDu);

    // Writes from another bus master (e.g. SP DMA) invalidate LL reservations.
    cpu.reset();
    bus.write32(0x00008000u, 0x11223344u);
    cpu.set_reg(2, 0xFFFFFFFF80008000ull);
    const std::uint32_t external_write_program[] = {
        0xC0410000u, // LL r1, 0(r2)
        0xE0410000u  // SC r1, 0(r2)
    };
    for (std::size_t i = 0; i < std::size(external_write_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), external_write_program[i]);
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step());
    cpu.set_reg(1, 0xCAFEBABEu);
    bus.write32(0x00008000u, 0x55667788u); // External DMA/bus-master write.
    CHECK(cpu.step());
    CHECK(cpu.reg(1) == 0u);
    CHECK(bus.read32(0x00008000u) == 0x55667788u);

    // Trap instructions raise the architectural Trap exception (ExcCode 13).
    cpu.reset();
    cpu.set_reg(1, 7);
    cpu.set_reg(2, 7);
    bus.write32(code_base, 0x00220034u); // TEQ r1, r2
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::Trap);
    CHECK(((cpu.cp0().cause() >> 2) & 31u) == 13u);

    // Immediate traps use REGIMM encoding but do not create a branch delay slot.
    cpu.reset();
    cpu.set_reg(1, 10);
    bus.write32(code_base, 0x04280005u); // TGEI r1, 5
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::Trap);
    CHECK((cpu.cp0().cause() & (1ull << 31)) == 0);

    // JAL/JR update the live debugger call stack without changing CPU control flow.
    cpu.reset();
    const std::uint32_t call_program[] = {
        0x0C000404u, // JAL 0x80001010
        0x00000000u, // Delay slot
        0x00000000u, // Fall-through (not executed)
        0x00000000u, // Padding
        0x03E00008u, // JR r31
        0x00000000u  // Return delay slot
    };
    for (std::size_t i = 0; i < std::size(call_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), call_program[i]);
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step() && cpu.call_stack().depth() == 1u);
    CHECK(cpu.step() && cpu.call_stack().depth() == 1u);
    CHECK(cpu.step() && cpu.call_stack().depth() == 0u);

    // Debugger utilities and code-cache bookkeeping are independently testable.
    CHECK(CpuDisassembler::disassemble(0x24010005u) == "ADDIU r1, r0, 5");
    CHECK(CpuDisassembler::disassemble(0x40026000u) == "MFC0 r2, c12");
    CHECK(CpuDisassembler::disassemble(0x88220001u) == "LWL r2, 1(r1)");
    CHECK(CpuDisassembler::disassemble(0x460208C0u) == "ADD.S f3, f1, f2");
    CHECK(CpuDisassembler::disassemble(0x45010001u) == "BC1T 0x8");
    CpuCallStack call_stack;
    call_stack.on_call(0x1000u, 0x1008u, 0x2000u);
    call_stack.on_call(0x2000u, 0x2008u, 0x3000u);
    CHECK(call_stack.depth() == 2u);
    call_stack.on_return(0x2008u);
    CHECK(call_stack.depth() == 1u);
    CpuCodeCache code_cache;
    code_cache.insert({0x80001000u, 0x1000u, {0x24010005u, 0x24020007u}, 0});
    CHECK(code_cache.find(0x80001000u) != nullptr);
    code_cache.invalidate_physical(0x1004u, 4u);
    CHECK(code_cache.find(0x80001000u) == nullptr);
    CHECK(!CpuRecompiler::host_backend().name.empty());
    CHECK(!CpuRecompiler::host_backend().native_codegen);

    // MIPS III 64-bit HI/LO arithmetic.
    cpu.reset();
    cpu.set_reg(1, 0xFFFFFFFFFFFFFFFFull);
    cpu.set_reg(2, 2);
    const std::uint32_t wide_program[] = {
        0x0022001Du, // DMULTU r1, r2
        0x00001812u, // MFLO r3
        0x00002010u, // MFHI r4
        0x24010064u, // ADDIU r1, r0, 100
        0x24020009u, // ADDIU r2, r0, 9
        0x0022001Fu, // DDIVU r1, r2
        0x00002812u, // MFLO r5
        0x00003010u, // MFHI r6
        0x2401FFFEu, // ADDIU r1, r0, -2
        0x24020003u, // ADDIU r2, r0, 3
        0x0022001Cu, // DMULT r1, r2
        0x00003812u, // MFLO r7
        0x00004010u, // MFHI r8
        0x0022001Eu, // DDIV r1, r2
        0x00004812u, // MFLO r9
        0x00005010u  // MFHI r10
    };
    for (std::size_t i = 0; i < std::size(wide_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), wide_program[i]);
    cpu.set_pc(virtual_code_base);
    for (int i = 0; i < 16; ++i) CHECK(cpu.step());
    CHECK(cpu.reg(3) == 0xFFFFFFFFFFFFFFFEull);
    CHECK(cpu.reg(4) == 1);
    CHECK(cpu.reg(5) == 11 && cpu.reg(6) == 1);
    CHECK(cpu.reg(7) == 0xFFFFFFFFFFFFFFFAull);
    CHECK(cpu.reg(8) == 0xFFFFFFFFFFFFFFFFull);
    CHECK(cpu.reg(9) == 0 && cpu.reg(10) == 0xFFFFFFFFFFFFFFFEull);

    // Direct TLB validation: paired pages, ASIDs, global entries, permissions,
    // variable page masks, probe/readback, and fault classification.
    CpuRegisters tlb_validation;
    tlb_validation.reset();
    tlb_validation.write(10, 0x00400011u); // VPN + ASID 0x11
    tlb_validation.write(2, 0x000000C6u);  // PFN 3, V/D (ASID-specific)
    tlb_validation.write(3, 0x00000106u);  // PFN 4, V/D (ASID-specific)
    tlb_validation.tlb_write_indexed();
    auto even_page = tlb_validation.translate(0x00400123u, CpuRegisters::Access::Read);
    auto odd_page = tlb_validation.translate(0x00401123u, CpuRegisters::Access::Read);
    CHECK(even_page.status == CpuRegisters::Translation::Success && even_page.physical_address == 0x3123u);
    CHECK(odd_page.status == CpuRegisters::Translation::Success &&
          odd_page.physical_address == 0x4123u);
    CHECK(tlb_validation.translate(0x00404123u, CpuRegisters::Access::Read).status == CpuRegisters::Translation::Miss);
    tlb_validation.write(10, 0x00400022u);
    CHECK(tlb_validation.translate(0x00400123u, CpuRegisters::Access::Read).status == CpuRegisters::Translation::Miss);
    tlb_validation.write(10, 0x00400011u);
    tlb_validation.tlb_probe();
    CHECK((tlb_validation.read(0) & 0x80000000ull) == 0);
    CHECK((tlb_validation.read(0) & 31u) == 0);
    tlb_validation.write(0, 0);
    tlb_validation.tlb_read();
    CHECK(tlb_validation.read(10) == 0x00400011u);
    CHECK(tlb_validation.read(2) == 0xC6u && tlb_validation.read(3) == 0x106u);

    tlb_validation.write(2, 0x000000C2u); // Valid, not dirty, ASID-specific
    tlb_validation.tlb_write_indexed();
    CHECK(tlb_validation.translate(0x00400123u, CpuRegisters::Access::Read).status == CpuRegisters::Translation::Success);
    CHECK(tlb_validation.translate(0x00400123u, CpuRegisters::Access::Write).status == CpuRegisters::Translation::Modified);
    tlb_validation.write(2, 0x000000C4u); // Dirty, invalid, ASID-specific
    tlb_validation.tlb_write_indexed();
    CHECK(tlb_validation.translate(0x00400123u, CpuRegisters::Access::Read).status == CpuRegisters::Translation::Invalid);

    tlb_validation.write(10, 0x00800011u);
    tlb_validation.write(5, 0x00006000u); // 16 KiB pages (32 KiB pair)
    tlb_validation.write(2, 0x00000807u); // PFN 0x20, G/V/D
    tlb_validation.write(3, 0x00000907u); // PFN 0x24, G/V/D
    tlb_validation.tlb_write_indexed();
    auto large_even = tlb_validation.translate(0x00801234u, CpuRegisters::Access::Read);
    auto large_odd = tlb_validation.translate(0x00805234u, CpuRegisters::Access::Read);
    CHECK(large_even.status == CpuRegisters::Translation::Success && large_even.physical_address == 0x21234u);
    CHECK(large_odd.status == CpuRegisters::Translation::Success && large_odd.physical_address == 0x25234u);
    tlb_validation.write(10, 0x00800077u); // Both G bits allow any ASID
    CHECK(tlb_validation.translate(0x00801234u, CpuRegisters::Access::Read).status == CpuRegisters::Translation::Success);

    // Compatibility-segment permissions and direct-mapped cache attributes.
    tlb_validation.reset();
    tlb_validation.write(12, 2ull << 3); // KSU=10: User mode.
    CHECK(tlb_validation.translate(0x80000000u, CpuRegisters::Access::Read).status ==
           CpuRegisters::Translation::AddressError);
    CHECK(tlb_validation.translate(0xA0000000u, CpuRegisters::Access::Read).status ==
           CpuRegisters::Translation::AddressError);
    CHECK(tlb_validation.translate(0xC0000000u, CpuRegisters::Access::Read).status ==
           CpuRegisters::Translation::AddressError);
    tlb_validation.write(12, 1ull << 3); // KSU=01: Supervisor mode.
    CHECK(tlb_validation.translate(0xC0000000u, CpuRegisters::Access::Read).status ==
           CpuRegisters::Translation::Miss); // KSEG2 is supervisor-accessible via TLB
    CHECK(tlb_validation.translate(0xE0000000u, CpuRegisters::Access::Read).status ==
           CpuRegisters::Translation::AddressError);
    tlb_validation.write(12, 0); // Kernel mode
    const auto cached_kseg0 = tlb_validation.translate(0x80001234u, CpuRegisters::Access::Read);
    const auto uncached_kseg1 = tlb_validation.translate(0xA0001234u, CpuRegisters::Access::Read);
    CHECK(cached_kseg0.status == CpuRegisters::Translation::Success &&
           cached_kseg0.physical_address == 0x1234u && cached_kseg0.cacheable);
    CHECK(uncached_kseg1.status == CpuRegisters::Translation::Success &&
           uncached_kseg1.physical_address == 0x1234u && !uncached_kseg1.cacheable);

    // CP0 setup and TLB translation: VA 0x00400000 -> PA 0x00003000.
    cpu.reset();
    cpu.set_reg(1, 0x00400000u); // EntryHi
    cpu.set_reg(2, 0x000000C7u); // EntryLo0: PFN 3, G/V/D
    cpu.set_reg(3, 0x00000107u); // EntryLo1: PFN 4, G/V/D
    bus.write32(0x00003000u, 0x1234ABCDu);
    const std::uint32_t tlb_program[] = {
        0x40815000u, // MTC0 r1, EntryHi
        0x40821000u, // MTC0 r2, EntryLo0
        0x40831800u, // MTC0 r3, EntryLo1
        0x42000002u, // TLBWI
        0x3C050040u, // LUI r5, 0x0040
        0x8CA40000u  // LW r4, 0(r5)
    };
    for (std::size_t i = 0; i < std::size(tlb_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), tlb_program[i]);
    cpu.set_pc(virtual_code_base);
    for (int i = 0; i < 6; ++i) CHECK(cpu.step());
    CHECK(cpu.reg(4) == 0x1234ABCDu);
    CHECK(cpu.cp0().read(10) == 0x00400000u);

    // An unmapped kuseg access must report a TLB load exception and BadVAddr.
    cpu.reset();
    cpu.set_pc(0x00400000u);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::TlbLoad);
    CHECK(cpu.cp0().read(8) == 0x00400000u);
    CHECK(cpu.cp0().read(14) == 0x00400000u);
    CHECK(cpu.pc() == 0xFFFFFFFFBFC00200ull); // BEV TLB-refill vector

    // CP0 Count/Compare raises the timer interrupt when enabled.
    cpu.reset();
    cpu.cp0().write(11, 2); // Compare
    cpu.cp0().write(12, (1ull << 22) | 1ull | (1ull << 15)); // BEV, IE, IM7
    bus.write32(code_base, 0); // NOP
    bus.write32(code_base + 4, 0); // NOP
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step());
    CHECK(cpu.step());
    CHECK(cpu.step());
    CHECK(cpu.step());
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::Interrupt);
    CHECK(cpu.cp0().epc() == virtual_code_base + 16u);

    // VR4300 Config reset value and writable-field behavior. K0=2 disables
    // KSEG0 caching; fixed implementation fields cannot be overwritten.
    cpu.reset();
    CHECK(cpu.cp0().read(15) == 0x00000B22u);
    CHECK(cpu.cp0().read(16) == 0x7006E463u);
    cpu.cp0().write(16, 0x0F000000u | (1u << 15) | (1u << 3) | 2u);
    CHECK(cpu.cp0().read(16) == 0x7F06E46Au);
    const auto uncached_kseg0 = cpu.cp0().translate(0xFFFFFFFF80001000ull, CpuRegisters::Access::Read);
    CHECK(uncached_kseg0.status == CpuRegisters::Translation::Success);
    CHECK(!uncached_kseg0.cacheable);
    cpu.cp0().write(16, 3u);
    CHECK(cpu.cp0().translate(0xFFFFFFFF80001000ull, CpuRegisters::Access::Read).cacheable);

    // Count advances once per two CPU cycles, while Random advances each
    // cycle. Writing Count resets the half-rate phase.
    cpu.reset();
    cpu.cp0().write(9, 10u);
    cpu.cp0().tick();
    CHECK(cpu.cp0().read(9) == 10u);
    cpu.cp0().tick();
    CHECK(cpu.cp0().read(9) == 11u);
    cpu.cp0().write(9, 20u);
    cpu.cp0().tick();
    CHECK(cpu.cp0().read(9) == 20u);
    cpu.cp0().tick();
    CHECK(cpu.cp0().read(9) == 21u);

    // MIPS64 KX/SX/UX extended segments use the full virtual address in
    // the TLB and distinguish XTLB refill misses from 32-bit TLB misses.
    CpuRegisters extended_mmu;
    extended_mmu.reset();
    extended_mmu.write(12, (1ull << 5) | (2ull << 3)); // UX + User.
    extended_mmu.write(10, 0u);
    extended_mmu.write(2, 0x47u); // PA 0x1000, G/V/D.
    extended_mmu.write(3, 0x87u); // PA 0x2000, G/V/D.
    extended_mmu.tlb_write_indexed();
    const auto xuseg_hit = extended_mmu.translate(0x0000000000000234ull, CpuRegisters::Access::Read);
    CHECK(xuseg_hit.status == CpuRegisters::Translation::Success);
    CHECK(xuseg_hit.physical_address == 0x1234u && xuseg_hit.extended_address);
    const auto xuseg_miss = extended_mmu.translate(0x0000000000003000ull, CpuRegisters::Access::Read);
    CHECK(xuseg_miss.status == CpuRegisters::Translation::Miss && xuseg_miss.extended_address);

    extended_mmu.reset();
    extended_mmu.write(12, (1ull << 6) | (1ull << 3)); // SX + Supervisor.
    extended_mmu.write(10, 0x4000000000000000ull);
    extended_mmu.write(2, 0x47u);
    extended_mmu.write(3, 0x87u);
    extended_mmu.tlb_write_indexed();
    const auto xsseg_hit = extended_mmu.translate(0x4000000000000234ull, CpuRegisters::Access::Read);
    CHECK(xsseg_hit.status == CpuRegisters::Translation::Success && xsseg_hit.extended_address);
    CHECK(xsseg_hit.physical_address == 0x1234u);

    extended_mmu.reset();
    extended_mmu.write(12, 1ull << 7); // KX + Kernel.
    extended_mmu.write(10, 0xC000000000000000ull);
    extended_mmu.write(2, 0x47u);
    extended_mmu.write(3, 0x87u);
    extended_mmu.tlb_write_indexed();
    const auto xkseg_hit = extended_mmu.translate(0xC000000000000234ull, CpuRegisters::Access::Read);
    CHECK(xkseg_hit.status == CpuRegisters::Translation::Success && xkseg_hit.physical_address == 0x1234u);
    const auto xkphys_hit = extended_mmu.translate(0x8000000000001234ull, CpuRegisters::Access::Read);
    CHECK(xkphys_hit.status == CpuRegisters::Translation::Success && xkphys_hit.physical_address == 0x1234u);
    extended_mmu.write(12, 0); // KX disabled.
    CHECK(extended_mmu.translate(0xC000000000000234ull, CpuRegisters::Access::Read).status ==
          CpuRegisters::Translation::AddressError);
    CHECK(extended_mmu.translate(0x0000010000000000ull, CpuRegisters::Access::Read).status ==
          CpuRegisters::Translation::AddressError);

    // Config.BE controls native instruction/data byte order. Status.RE
    // reverses data accesses in User mode without reversing instruction fetch.
    cpu.reset();
    cpu.cp0().write(16, cpu.cp0().read(16) & ~(1ull << 15)); // Config.BE=0.
    bus.write32(0x00002000u, 0x11223344u);
    bus.write32(0x00001000u, 0x0000228Cu); // Little-endian LW r2,0(r1).
    bus.write32(0x00001004u, 0x00002390u); // Little-endian LBU r3,0(r1).
    cpu.set_reg(1, 0xFFFFFFFF80002000ull);
    cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(cpu.step());
    CHECK(cpu.reg(2) == 0x44332211u);
    CHECK(cpu.step());
    CHECK(cpu.reg(3) == 0x11u); // Native little-endian byte zero has no RE lane swap.

    cpu.reset();
    cpu.cp0().write(10, 0u);
    cpu.cp0().write(2, 0x47u);
    cpu.cp0().write(3, 0x87u);
    cpu.cp0().tlb_write_indexed();
    cpu.cp0().write(12, (2ull << 3) | (1ull << 25)); // User + RE, native BE.
    bus.write32(0x00001000u, 0x8C220000u); // Big-endian instruction fetch.
    bus.write32(0x00001004u, 0x90230000u); // LBU r3,0(r1).
    bus.write32(0x00001008u, 0x84240000u); // LH r4,0(r1).
    bus.write32(0x0000100Cu, 0xA0250000u); // SB r5,0(r1).
    bus.write32(0x00001010u, 0xA0260000u); // SH r6,0(r1).
    bus.write32(0x00002000u, 0x11223344u);
    cpu.set_reg(1, 0x0000000000001000ull);
    cpu.set_reg(5, 0xAAu);
    cpu.set_reg(6, 0xBEEFu);
    cpu.set_pc(0x0000000000000000ull);
    CHECK(cpu.step());
    CHECK(cpu.reg(2) == 0x44332211u);
    CHECK(cpu.step());
    CHECK(cpu.reg(3) == 0x44u); // RE reverses byte lane 0 to physical lane 3.
    CHECK(cpu.step());
    CHECK(cpu.reg(4) == 0x4433u); // RE reverses the halfword lane and byte order.
    CHECK(cpu.step());
    CHECK(bus.read8(0x00002003u) == 0xAAu);
    CHECK(cpu.step());
    CHECK(bus.read16(0x00002002u) == 0xEFBEu);

    // CP0 Count is driven by the actual shared master clock, not by
    // interpreter instruction count: advancing time while the CPU is idle
    // still advances Count and can assert the Compare interrupt.
    N64 clock_console;
    clock_console.cpu().cp0().write(9, 0u);
    clock_console.cpu().cp0().write(11, 2u);
    clock_console.scheduler().run_until(8u); // Four CPU cycles, two Count ticks.
    CHECK(clock_console.cpu().cp0().read(9) == 2u);
    CHECK((clock_console.cpu().cp0().cause() & (1ull << 15)) != 0u);
    clock_console.reset();
    clock_console.bus().write32(0x00001000u, 0u);
    clock_console.cpu().cp0().write(9, 0u);
    clock_console.cpu().set_pc(0xFFFFFFFF80001000ull);
    CHECK(clock_console.cpu().step());
    CHECK(clock_console.cpu().step());
    CHECK(clock_console.scheduler().now() == 4u);
    CHECK(clock_console.cpu().cp0().read(9) == 1u);

    // Context only accepts PTEBase writes; BadVPN2 is updated by BadVAddr.
    cpu.cp0().write(4, 0xFF800000u);
    cpu.cp0().set_bad_vaddr(0x12345000u);
    CHECK(cpu.cp0().read(4) == (0xFF800000u | ((0x12345000u >> 9) & 0x007FFFF0u)));
    cpu.cp0().write(4, 0x0000000Fu);
    CHECK((cpu.cp0().read(4) & 0xFu) == 0u);

    // An unusable COP1 branch must not leak a phantom delay slot into the
    // exception handler. A second exception there must have BD clear.
    cpu.reset();
    cpu.cp0().write(12, 0); // Kernel mode, BEV clear, CU1 disabled.
    bus.write32(0x00001000u, 0x45000001u); // BC1F +1, raises Coprocessor Unusable.
    bus.write32(0x00000180u, 0x0000000Cu); // SYSCALL at the general exception vector.
    cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 28) & 3u) == 1u);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::SystemCall);
    CHECK((cpu.cp0().cause() & (1ull << 31)) == 0u);

    // Absent COP2 operations raise Coprocessor Unusable with CE=2,
    // including vector load/store encodings.
    cpu.reset();
    bus.write32(0x00001000u, 0x48400000u); // COP2.
    cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 28) & 3u) == 2u);
    cpu.reset();
    bus.write32(0x00001000u, 0xC8220000u); // LWC2 r2,0(r1).
    cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 28) & 3u) == 2u);
    cpu.reset();
    bus.write32(0x00001000u, 0x4C000000u); // COP3.
    cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 28) & 3u) == 3u);

    // User-mode CP0 access without CU0 raises Coprocessor Unusable (CE=0).
    cpu.reset();
    cpu.cp0().write(12, 2ull << 3); // KSU=10 (user), CU0 clear.
    cpu.cp0().write(2, 0x47u); // EntryLo0: physical page 0x1000, V+D+G.
    cpu.cp0().write(3, 0x47u);
    cpu.cp0().write(10, 0u);
    cpu.cp0().write(0, 0u);
    cpu.cp0().tlb_write_indexed();
    bus.write32(0x00001000u, 0x40026000u); // MFC0 r2, Status.
    cpu.set_pc(0x00000000u);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 28) & 3u) == 0u);
    bus.write32(0x00000180u, 0x24030007u); // ADDIU r3,r0,7 in kernel handler.
    CHECK(cpu.step());
    CHECK(cpu.reg(3) == 7u);
    CHECK(cpu.pc() == 0xFFFFFFFF80000184ull);

    // CP0 Status IsC/SwC bits control isolation through normal CPU loads/stores.
    cpu.reset();
    bus.write32(0x00008000u, 0x12345678u);
    CHECK(cpu.caches().read32(0x00008000u) == 0x12345678u); // Prime the D-cache tag.
    cpu.set_reg(1, 0x80008000u);
    cpu.set_reg(2, 0x00410000u); // BEV + IsC, SwC=0 selects D-cache
    cpu.set_reg(3, 0xCAFED00Du);
    cpu.set_reg(4, 0x00400000u); // Clear IsC
    const std::uint32_t isolation_program[] = {
        0x40826000u, // MTC0 r2, Status
        0xAC230000u, // SW r3, 0(r1) while isolated
        0x40846000u, // MTC0 r4, Status
        0x8C250000u  // LW r5, 0(r1) from the modified cache line
    };
    for (std::size_t i = 0; i < std::size(isolation_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), isolation_program[i]);
    cpu.set_pc(virtual_code_base);
    for (int i = 0; i < 4; ++i) CHECK(cpu.step());
    CHECK(bus.read32(0x00008000u) == 0x12345678u);
    // LW sign-extends bit 31 into the VR4300's 64-bit GPR.
    CHECK(cpu.reg(5) == 0xFFFFFFFFCAFED00Dull);

    // VR4300 CACHE Index_Load_Tag / Index_Store_Tag and CP0 TagLo/TagHi.
    cpu.caches().reset();
    bus.write32(0x0010C000u, 0x10203040u);
    CHECK(cpu.caches().fetch32(0x0010C000u) == 0x10203040u);
    std::uint32_t tag_lo = 0;
    cpu.caches().operate(0x04u, 0x0010C000u, &tag_lo);
    CHECK(tag_lo == (((0x0010C000u >> 4) & 0x0FFFFF00u) | 0x80u));
    tag_lo = ((0x00110000u >> 4) & 0x0FFFFF00u) | 0x80u;
    cpu.caches().operate(0x08u, 0x0010C000u, &tag_lo);
    tag_lo = 0;
    cpu.caches().operate(0x04u, 0x0010C000u, &tag_lo);
    CHECK(tag_lo == (((0x00110000u >> 4) & 0x0FFFFF00u) | 0x80u));

    cpu.caches().reset();
    bus.write32(0x0010E000u, 0x55667788u);
    CHECK(cpu.caches().read32(0x0010E000u) == 0x55667788u);
    tag_lo = 0;
    cpu.caches().operate(0x05u, 0x0010E000u, &tag_lo);
    CHECK(tag_lo == (((0x0010E000u >> 4) & 0x0FFFFF00u) | 0xC0u));
    tag_lo = ((0x00110000u >> 4) & 0x0FFFFF00u) | 0xC0u;
    cpu.caches().operate(0x09u, 0x0010E000u, &tag_lo);
    tag_lo = 0;
    cpu.caches().operate(0x05u, 0x0010E000u, &tag_lo);
    CHECK(tag_lo == (((0x00110000u >> 4) & 0x0FFFFF00u) | 0xC0u));

    CpuRegisters tag_registers;
    tag_registers.reset();
    tag_registers.write(28, 0xFFFFFFFFu);
    tag_registers.write(29, 0xFFFFFFFFu);
    CHECK(tag_registers.read(28) == 0x0FFFFFC0u);
    CHECK(tag_registers.read(29) == 0u);
    CHECK(tag_registers.read(26) == 0u && tag_registers.read(27) == 0u);

    // VR4300 cache geometries differ: I-cache lines are 32 bytes while
    // D-cache lines are 16 bytes. External writes within a cached line remain
    // invisible until invalidation; writes to the next line are fetched fresh.
    cpu.caches().reset();
    bus.write32(0x00010000u, 0x11223344u);
    bus.write32(0x0001001Cu, 0x55667788u);
    CHECK(cpu.caches().fetch32(0x00010000u) == 0x11223344u);
    bus.write32(0x0001001Cu, 0xAABBCCDDu);
    bus.write32(0x00010020u, 0xDEADBEEFu);
    CHECK(cpu.caches().fetch32(0x0001001Cu) == 0x55667788u);
    CHECK(cpu.caches().fetch32(0x00010020u) == 0xDEADBEEFu);

    cpu.caches().reset();
    bus.write32(0x00012000u, 0x01020304u);
    bus.write32(0x0001200Cu, 0x11121314u);
    bus.write32(0x00012010u, 0x21222324u);
    CHECK(cpu.caches().read32(0x00012000u) == 0x01020304u);
    bus.write32(0x0001200Cu, 0xA1A2A3A4u);
    bus.write32(0x00012010u, 0xB1B2B3B4u);
    CHECK(cpu.caches().read32(0x0001200Cu) == 0x11121314u);
    CHECK(cpu.caches().read32(0x00012010u) == 0xB1B2B3B4u);

    // D-cache is write-back: bus memory is updated on explicit writeback
    // or dirty-line eviction, not immediately on every cached store.
    cpu.caches().reset();
    bus.write32(0x00002000u, 0x11111111u);
    cpu.caches().write32(0x00002000u, 0xAABBCCDDu);
    CHECK(bus.read32(0x00002000u) == 0x11111111u);
    cpu.caches().operate(0x19u, 0x00002000u); // Hit writeback
    CHECK(bus.read32(0x00002000u) == 0xAABBCCDDu);
    cpu.caches().write32(0x00002000u, 0x55667788u);
    cpu.caches().operate(0x15u, 0x00002000u); // Hit writeback invalidate
    CHECK(bus.read32(0x00002000u) == 0x55667788u);
    CHECK(cpu.caches().read32(0x00002000u) == 0x55667788u);

    // Dirty eviction writes the old line back before reusing its direct-map slot.
    cpu.caches().reset();
    bus.write32(0x00004000u, 0x01020304u);
    cpu.caches().write32(0x00004000u, 0xDEADBEEFu);
    cpu.caches().read32(0x00006000u); // Same D-cache index, different tag
    CHECK(bus.read32(0x00004000u) == 0xDEADBEEFu);

    // Isolated D-cache accesses modify cache data only; they never touch RDRAM.
    cpu.caches().reset();
    bus.write32(0x00008000u, 0x12345678u);
    CHECK(cpu.caches().read32(0x00008000u) == 0x12345678u); // Preserve a valid tag.
    cpu.caches().set_isolation(true, false);
    cpu.caches().write32(0x00008000u, 0xCAFEBABEu);
    CHECK(bus.read32(0x00008000u) == 0x12345678u);
    CHECK(cpu.caches().read32(0x00008000u) == 0xCAFEBABEu);
    cpu.caches().set_isolation(false, false);
    CHECK(cpu.caches().read32(0x00008000u) == 0xCAFEBABEu); // Existing valid tag remains intact.
    cpu.caches().operate(0x15u, 0x00008000u);
    CHECK(bus.read32(0x00008000u) == 0x12345678u); // Isolated writes were not dirty.

    // SwC selects the instruction-cache array while IsC is active.
    cpu.caches().reset();
    bus.write32(0x00009000u, 0x0BADF00Du);
    CHECK(cpu.caches().fetch32(0x00009000u) == 0x0BADF00Du); // Prime the I-cache tag.
    cpu.caches().set_isolation(true, true);
    cpu.caches().write32(0x00009000u, 0x13579BDFu);
    CHECK(cpu.caches().read32(0x00009000u) == 0x13579BDFu);
    CHECK(bus.read32(0x00009000u) == 0x0BADF00Du);
    cpu.caches().set_isolation(false, false);
    CHECK(cpu.caches().fetch32(0x00009000u) == 0x13579BDFu); // Existing valid tag remains intact.

    // I-cache remains stale until its line is explicitly invalidated.
    cpu.caches().reset();
    bus.write32(0x0000A000u, 0x11223344u);
    CHECK(cpu.caches().fetch32(0x0000A000u) == 0x11223344u);
    bus.write32(0x0000A000u, 0xA1B2C3D4u);
    CHECK(cpu.caches().fetch32(0x0000A000u) == 0x11223344u);
    cpu.caches().operate(0x10u, 0x0000A000u);
    CHECK(cpu.caches().fetch32(0x0000A000u) == 0xA1B2C3D4u);

    // Hit invalidate/fill must discard a stale I-cache line and fetch fresh data.
    cpu.caches().reset();
    bus.write32(0x0000B000u, 0x01020304u);
    CHECK(cpu.caches().fetch32(0x0000B000u) == 0x01020304u);
    bus.write32(0x0000B000u, 0xAABBCCDDu);
    cpu.caches().operate(0x14u, 0x0000B000u);
    CHECK(cpu.caches().fetch32(0x0000B000u) == 0xAABBCCDDu);

    // CPU COP1 transfer and arithmetic opcodes are wired to the FPU register file.
    cpu.reset();
    cpu.cp0().write(12, (1ull << 29) | (1ull << 22)); // CU1 + BEV.
    cpu.set_reg(1, std::bit_cast<std::uint32_t>(1.5f));
    cpu.set_reg(2, std::bit_cast<std::uint32_t>(2.25f));
    const std::uint32_t cpu_cop1_program[] = {
        (0x11u << 26) | (4u << 21) | (1u << 16) | (1u << 11), // MTC1 r1,f1
        (0x11u << 26) | (4u << 21) | (2u << 16) | (2u << 11), // MTC1 r2,f2
        (0x11u << 26) | (16u << 21) | (2u << 16) | (1u << 11) | (3u << 6), // ADD.S f3,f1,f2
        (0x11u << 26) | (3u << 16) | (3u << 11) // MFC1 r3,f3
    };
    for (std::size_t i = 0; i < std::size(cpu_cop1_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), cpu_cop1_program[i]);
    cpu.set_pc(virtual_code_base);
    for (std::size_t i = 0; i < std::size(cpu_cop1_program); ++i) CHECK(cpu.step());
    CHECK(cpu.reg(3) == std::bit_cast<std::uint32_t>(3.75f));

    // A floating-point exception in a branch delay slot records the branch PC and BD bit.
    cpu.reset();
    cpu.cp0().write(12, (1ull << 29) | (1ull << 22)); // CU1 + BEV.
    cpu.fpu().write_control(31, 1u << 11); // Enable Invalid Operation.
    cpu.fpu().write_single(1, false, 0u);
    cpu.fpu().write_single(2, false, 0u);
    const auto cpu_div_s = (0x11u << 26) | (16u << 21) | (2u << 16) |
                           (1u << 11) | (3u << 6) | 0x03u;
    bus.write32(code_base, 0x10000001u); // BEQ r0,r0,+1
    bus.write32(code_base + 4u, cpu_div_s);
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step());
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::FloatingPoint);
    CHECK(cpu.cp0().epc() == virtual_code_base);
    CHECK((cpu.cp0().cause() & (1ull << 31)) != 0); // BD
    CHECK((cpu.cp0().cause() & (31ull << 2)) == (15ull << 2)); // ExcCode FPE
    CHECK(cpu.fpu().exception_enabled());

    // CTC1 writing a pending enabled cause immediately enters the FPE handler.
    cpu.reset();
    cpu.cp0().write(12, (1ull << 29) | (1ull << 22));
    cpu.set_reg(1, (1ull << 16) | (1ull << 11)); // Invalid Cause + Invalid Enable.
    const auto ctc1_pending = (0x11u << 26) | (0x06u << 21) | (1u << 16) | (31u << 11);
    bus.write32(code_base, ctc1_pending);
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::FloatingPoint);
    CHECK(((cpu.cp0().cause() >> 2) & 31u) == 15u);
    CHECK((cpu.fpu().read_control(31) & (1u << 16)) != 0);

    // COP1 is unusable when Status.CU1 is clear.
    cpu.reset();
    cpu.cp0().write(12, 1ull << 22); // BEV, CU1 disabled.
    bus.write32(code_base, cpu_div_s);
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 2) & 31u) == 11u);

    emulator.shutdown();
    CHECK(!emulator.is_initialized());

    // VR4300 COP1 register formats, arithmetic and condition-code comparisons.
    CpuFpu fpu;
    fpu.reset();
    fpu.write_single(1, false, std::bit_cast<std::uint32_t>(1.5f));
    fpu.write_single(2, false, std::bit_cast<std::uint32_t>(2.25f));
    const auto cop1_add_s = (0x11u << 26) | (16u << 21) | (2u << 16) |
                            (1u << 11) | (3u << 6) | 0x00u;
    CHECK(fpu.execute(cop1_add_s, false));
    CHECK(std::bit_cast<float>(fpu.read_single(3, false)) == 3.75f);
    const auto cop1_cmp_lt_s = (0x11u << 26) | (16u << 21) | (2u << 16) |
                               (1u << 11) | 0x34u;
    CHECK(fpu.execute(cop1_cmp_lt_s, false));
    CHECK(fpu.condition());
    fpu.write_double(4, false, std::bit_cast<std::uint64_t>(12.5));
    CHECK(std::bit_cast<double>(fpu.read_double(4, false)) == 12.5);
    // FR=0 double-precision destinations must use an even FGR.
    const auto cvt_d_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (6u << 6) | 0x21u;
    CHECK(fpu.execute(cvt_d_s, false));
    CHECK(std::bit_cast<double>(fpu.read_double(6, false)) == 1.5);
    const auto cvt_s_d = (0x11u << 26) | (17u << 21) | (4u << 11) | (6u << 6) | 0x20u;
    CHECK(fpu.execute(cvt_s_d, false));
    CHECK(std::bit_cast<float>(fpu.read_single(6, false)) == 12.5f);
    fpu.write_control(31, (1u << 24) | (1u << 25)); // FS is bit 24; bit 25 is reserved.
    CHECK((fpu.read_control(31) & (1u << 24)) != 0);
    CHECK((fpu.read_control(31) & (1u << 25)) == 0);
    CHECK(fpu.read_control(0) == 0x00000B00u && fpu.read_control(1) == 0);

    // FR=0 double values are assembled from even/odd FGR low words.
    fpu.reset();
    const std::uint64_t paired_value = 0x4029000000000000ull;
    fpu.write_double(4, false, paired_value);
    CHECK(static_cast<std::uint32_t>(fpu.read_fpr(4)) == 0x00000000u);
    CHECK(static_cast<std::uint32_t>(fpu.read_fpr(5)) == 0x40290000u);
    CHECK(fpu.read_double(4, false) == paired_value);
    fpu.write_double(5, true, 0x4004000000000000ull);
    CHECK(fpu.read_double(5, true) == 0x4004000000000000ull);

    // Complete fixed-point conversion family: CVT, ROUND, TRUNC, CEIL, FLOOR.
    fpu.reset();
    fpu.write_single(1, false, std::bit_cast<std::uint32_t>(2.75f));
    const auto cvt_w_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (7u << 6) | 0x24u;
    CHECK(fpu.execute(cvt_w_s, false));
    CHECK(fpu.read_single(7, false) == 3u); // RN, ties-to-even.
    const auto trunc_w_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (8u << 6) | 0x0Du;
    CHECK(fpu.execute(trunc_w_s, false));
    CHECK(fpu.read_single(8, false) == 2u);
    const auto ceil_w_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (9u << 6) | 0x0Eu;
    CHECK(fpu.execute(ceil_w_s, false));
    CHECK(fpu.read_single(9, false) == 3u);
    const auto floor_w_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (10u << 6) | 0x0Fu;
    CHECK(fpu.execute(floor_w_s, false));
    CHECK(fpu.read_single(10, false) == 2u);
    const auto round_l_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (12u << 6) | 0x08u;
    CHECK(fpu.execute(round_l_s, false));
    CHECK(fpu.read_double(12, false) == 3u);

    // CVT.S.S and CVT.D.D are reserved-format combinations on the VR4300.
    fpu.reset();
    const auto cvt_s_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (2u << 6) | 0x20u;
    CHECK(fpu.execute(cvt_s_s, false));
    CHECK((fpu.read_control(31) & (1u << 17)) != 0);

    // ROUND.W uses round-to-nearest-even regardless of the FCR31 RM setting.
    fpu.reset();
    fpu.write_control(31, 1u); // RM=round toward zero.
    fpu.write_single(1, false, std::bit_cast<std::uint32_t>(2.5f));
    const auto round_w_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (2u << 6) | 0x0Cu;
    CHECK(fpu.execute(round_w_s, false));
    CHECK(fpu.read_single(2, false) == 2u); // Exact tie to even.

    // Integer-format sources convert to both IEEE formats.
    fpu.write_single(13, false, 42u);
    const auto cvt_s_w = (0x11u << 26) | (20u << 21) | (13u << 11) | (15u << 6) | 0x20u;
    CHECK(fpu.execute(cvt_s_w, false));
    CHECK(std::bit_cast<float>(fpu.read_single(15, false)) == 42.0f);
    fpu.write_double(14, false, 1234567890123ull);
    const auto cvt_d_l = (0x11u << 26) | (21u << 21) | (14u << 11) | (16u << 6) | 0x21u;
    CHECK(fpu.execute(cvt_d_l, false));
    CHECK(std::bit_cast<double>(fpu.read_double(16, false)) == 1234567890123.0);

    // Masked exceptions set sticky Flags; enabled exceptions trap and suppress the destination write.
    fpu.reset();
    fpu.write_single(1, false, 0u);
    fpu.write_single(2, false, 0u);
    fpu.write_single(3, false, 0xDEADBEEFu);
    const auto div_s = (0x11u << 26) | (16u << 21) | (2u << 16) |
                       (1u << 11) | (3u << 6) | 0x03u;
    CHECK(fpu.execute(div_s, false));
    CHECK((fpu.read_control(31) & (1u << 16)) != 0); // Invalid Cause.
    CHECK((fpu.read_control(31) & (1u << 6)) != 0);  // Sticky Invalid Flag.
    CHECK(!fpu.exception_enabled());
    fpu.write_single(1, false, std::bit_cast<std::uint32_t>(1.0f));
    fpu.write_single(2, false, std::bit_cast<std::uint32_t>(1.0f));
    const auto add_valid_s = (0x11u << 26) | (16u << 21) | (2u << 16) |
                             (1u << 11) | (4u << 6) | 0x00u;
    CHECK(fpu.execute(add_valid_s, false));
    CHECK((fpu.read_control(31) & 0x0003F000u) == 0); // Cause is per-operation.
    CHECK((fpu.read_control(31) & (1u << 6)) != 0); // Flags remain sticky.
    fpu.write_control(31, 1u << 11); // Enable Invalid.
    fpu.write_single(1, false, 0u);
    fpu.write_single(2, false, 0u); // 0.0 / 0.0 raises Invalid.
    fpu.write_single(3, false, 0xDEADBEEFu);
    CHECK(fpu.execute(div_s, false));
    CHECK(fpu.exception_enabled());
    CHECK((fpu.read_control(31) & (1u << 16)) != 0);
    CHECK(fpu.read_single(3, false) == 0xDEADBEEFu); // Trapped op did not commit.
    fpu.write_control(31, 0);
    CHECK(!fpu.exception_enabled());

    // FS flushes denormal results to the directed-rounding minimum normal or signed zero.
    fpu.reset();
    fpu.write_control(31, 1u << 24);
    fpu.write_single(1, false, 0x00800000u); // Smallest positive normal.
    fpu.write_single(2, false, std::bit_cast<std::uint32_t>(0.5f));
    const auto multiply_subnormal = (0x11u << 26) | (16u << 21) | (2u << 16) |
                                    (1u << 11) | (3u << 6) | 0x02u;
    CHECK(fpu.execute(multiply_subnormal, false));
    CHECK(fpu.read_single(3, false) == 0u);
    CHECK((fpu.read_control(31) & (1u << 13)) != 0);
    CHECK((fpu.read_control(31) & (1u << 12)) != 0);

    // Unsupported COP1 operations use the VR4300 Unimplemented Operation cause.
    fpu.reset();
    const auto unsupported = (0x11u << 26) | (16u << 21) | (1u << 11) | 0x1Fu;
    CHECK(fpu.execute(unsupported, false));
    CHECK((fpu.read_control(31) & (1u << 17)) != 0);
    CHECK(fpu.exception_enabled());

    // Quiet NaNs and denormal operands follow the VR4300 unimplemented-operation rules.
    fpu.reset();
    fpu.write_single(1, false, 0x7FC00000u); // Quiet NaN.
    fpu.write_single(2, false, std::bit_cast<std::uint32_t>(1.0f));
    const auto compare_unordered = (0x11u << 26) | (16u << 21) | (2u << 16) |
                                   (1u << 11) | 0x31u; // C.UN.S
    CHECK(fpu.execute(compare_unordered, false));
    CHECK(fpu.condition());
    CHECK((fpu.read_control(31) & (1u << 17)) == 0);
    const auto compare_ordered_less = (0x11u << 26) | (16u << 21) | (2u << 16) |
                                      (1u << 11) | 0x34u; // C.OLT.S
    CHECK(fpu.execute(compare_ordered_less, false));
    CHECK((fpu.read_control(31) & (1u << 16)) != 0);
    CHECK((fpu.read_control(31) & (1u << 17)) == 0);

    fpu.reset();
    fpu.write_single(1, false, 1u); // Denormal source.
    fpu.write_single(2, false, 0u);
    fpu.write_single(3, false, 0xDEADBEEFu);
    const auto add_denormal_input = (0x11u << 26) | (16u << 21) | (2u << 16) |
                                    (1u << 11) | (3u << 6) | 0x00u;
    CHECK(fpu.execute(add_denormal_input, false));
    CHECK((fpu.read_control(31) & (1u << 17)) != 0);
    CHECK(fpu.read_single(3, false) == 0xDEADBEEFu);

    // Integer conversion overflow is an unimplemented operation on the VR4300.
    fpu.reset();
    fpu.write_single(1, false, std::bit_cast<std::uint32_t>(2147483648.0f));
    CHECK(fpu.execute(cvt_w_s, false));
    CHECK((fpu.read_control(31) & (1u << 17)) != 0);

    // Cartridge normalization, physical ROM mapping and experimental HLE entry.
    std::vector<std::uint8_t> synthetic_rom(0x2000u, 0u);
    synthetic_rom[0] = 0x80u; synthetic_rom[1] = 0x37u;
    synthetic_rom[2] = 0x12u; synthetic_rom[3] = 0x40u;
    const char synthetic_title[] = "JUMBO64 BOOT TEST";
    for (std::size_t i = 0; i < sizeof(synthetic_title) - 1; ++i)
        synthetic_rom[0x20u + i] = static_cast<std::uint8_t>(synthetic_title[i]);
    synthetic_rom[0x3Eu] = 'E';
    synthetic_rom[0x10u] = 0x12u;
    synthetic_rom[0x11u] = 0x34u;
    synthetic_rom[0x12u] = 0x56u;
    synthetic_rom[0x13u] = 0x78u;
    synthetic_rom[0x1000u] = 0x24u; // ADDIU r1,r0,42 in the second-stage boot image.
    synthetic_rom[0x1001u] = 0x01u;
    synthetic_rom[0x1002u] = 0x00u;
    synthetic_rom[0x1003u] = 0x2Au;
    N64 cartridge_console;
    cartridge_console.load_cartridge(synthetic_rom);
    CHECK(cartridge_console.cartridge_loaded());
    CHECK(cartridge_console.cartridge().size() == 0x2000u);
    CHECK(cartridge_console.cartridge().title() == "JUMBO64 BOOT TEST");
    CHECK(cartridge_console.cartridge().country_code() == 'E');
    CHECK(cartridge_console.cartridge().crc1() == 0x12345678u);
    CHECK(cartridge_console.bus().read32(Cartridge::BaseAddress) == 0x80371240u);
    CHECK(cartridge_console.bus().read32(Cartridge::BaseAddress + 0x1000u) == 0x2401002Au);
    cartridge_console.boot_cartridge_hle();
    CHECK(cartridge_console.cpu().pc() == 0xFFFFFFFF80000400ull);
    CHECK(cartridge_console.bus().read32(0x00000400u) == 0x2401002Au);
    CHECK(cartridge_console.cpu().step());
    CHECK(cartridge_console.cpu().reg(1) == 42u);

    auto v64_image = synthetic_rom;
    for (std::size_t i = 0; i + 1 < v64_image.size(); i += 2)
        std::swap(v64_image[i], v64_image[i + 1]);
    N64 v64_console;
    v64_console.load_cartridge(std::move(v64_image));
    CHECK(v64_console.bus().read32(Cartridge::BaseAddress) == 0x80371240u);
    auto n64_image = synthetic_rom;
    for (std::size_t i = 0; i + 3 < n64_image.size(); i += 4) {
        std::swap(n64_image[i], n64_image[i + 3]);
        std::swap(n64_image[i + 1], n64_image[i + 2]);
    }
    N64 n64_console;
    n64_console.load_cartridge(std::move(n64_image));
    CHECK(n64_console.bus().read32(Cartridge::BaseAddress) == 0x80371240u);
    cartridge_console.eject_cartridge();
    CHECK(!cartridge_console.cartridge_loaded());

    // PIF window exposes writable PIF RAM while the absent boot ROM remains open bus.
    N64 pif_console;
    CHECK(pif_console.bus().read8(0x1FC00000u) == 0xFFu);
    CHECK(!pif_console.io().boot_rom_available());
    CHECK(pif_console.bus().read8(0x1FC007C0u) == 0u);
    pif_console.bus().write8(0x1FC007C0u, 0x5Au);
    CHECK(pif_console.bus().read8(0x1FC007C0u) == 0x5Au);
    pif_console.bus().write8(0x1FC007FFu, 0xA5u);
    CHECK(pif_console.bus().read8(0x1FC007FFu) == 0xA5u);
    pif_console.reset();
    CHECK(pif_console.bus().read8(0x1FC007C0u) == 0u);


    // SI DMA moves exactly 64 bytes between RDRAM and PIF RAM and raises
    // the Serial interrupt when the transfer completes.
    for (std::uint32_t i = 0; i < SerialInterface::PifRamSize; ++i)
        pif_console.bus().write8(0x00002000u + i, static_cast<std::uint8_t>(i ^ 0x5Au));
    pif_console.bus().write32(0x04800000u, 0x00002000u); // SI_DRAM_ADDR.
    pif_console.bus().write32(0x04800010u, SerialInterface::PifRamAddress); // DRAM -> PIF.
    for (std::uint32_t i = 0; i < SerialInterface::PifRamSize; ++i)
        CHECK(pif_console.io().ram(static_cast<std::uint8_t>(i)) == static_cast<std::uint8_t>(i ^ 0x5Au));
    CHECK((pif_console.si().status() & 0x1000u) != 0);
    CHECK((pif_console.bus().read32(0x04300008u) & (1u << 1)) != 0);
    pif_console.bus().write32(0x04800018u, 0x1000u); // Clear SI interrupt.
    CHECK((pif_console.si().status() & 0x1000u) == 0);
    CHECK((pif_console.bus().read32(0x04300008u) & (1u << 1)) == 0);

    for (std::uint32_t i = 0; i < SerialInterface::PifRamSize; ++i)
        pif_console.bus().write8(0x1FC007C0u + i, static_cast<std::uint8_t>(0xA0u + i));
    pif_console.bus().write32(0x04800000u, 0x00002100u);
    pif_console.bus().write32(0x04800004u, SerialInterface::PifRamAddress); // PIF -> DRAM.
    for (std::uint32_t i = 0; i < SerialInterface::PifRamSize; ++i)
        CHECK(pif_console.bus().read8(0x00002100u + i) == static_cast<std::uint8_t>(0xA0u + i));
    CHECK((pif_console.bus().read32(0x04300008u) & (1u << 1)) != 0);
    pif_console.bus().write32(0x04800018u, 0x1000u);

    pif_console.bus().write32(0x04800004u, 0x1FC00000u); // Invalid PIF address.
    CHECK((pif_console.si().status() & (1u << 3)) != 0);
    pif_console.bus().write32(0x04800018u, 1u << 3); // Clear DMA error.
    CHECK((pif_console.si().status() & (1u << 3)) == 0);
    pif_console.bus().write32(0x04800018u, 0x1000u);


    // MI_MODE uses write-one set/clear commands, and its DP acknowledge bit
    // lowers the shared Display Processor interrupt line.
    N64 mi_mode_console;
    auto& mi_mode_bus = mi_mode_console.bus();
    mi_mode_bus.write32(0x04300000u, 0x00000055u);
    CHECK((mi_mode_bus.read32(0x04300000u) & 0x7Fu) == 0x55u);
    mi_mode_bus.write32(0x04300000u, 1u << 8); // Set INIT_MODE (read bit 7).
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 7)) != 0);
    mi_mode_bus.write32(0x04300000u, 1u << 7); // Clear INIT_MODE.
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 7)) == 0);
    mi_mode_bus.write32(0x04300000u, 1u << 10); // Set EBUS_TEST_MODE.
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 8)) != 0);
    mi_mode_bus.write32(0x04300000u, 1u << 9); // Clear EBUS_TEST_MODE.
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 8)) == 0);
    mi_mode_bus.write32(0x04300000u, 1u << 13); // Set RDRAM_REG_MODE.
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 9)) != 0);
    mi_mode_bus.write32(0x04300000u, 1u << 12); // Clear RDRAM_REG_MODE.
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 9)) == 0);
    mi_mode_console.mi().set_interrupt(MipsInterface::Interrupt::DisplayProcessor, true);
    CHECK((mi_mode_bus.read32(0x04300008u) & (1u << 5)) != 0);
    mi_mode_bus.write32(0x04300000u, 1u << 11); // MI_MODE lowers DP interrupt.
    CHECK((mi_mode_bus.read32(0x04300008u) & (1u << 5)) == 0);


    // BEV selects the uncached exception vectors; TLB refill vectors differ
    // between 32-bit compatibility and 64-bit kernel addressing.
    N64 vector_console;
    auto& vector_cpu = vector_console.cpu();
    vector_cpu.set_pc(0x00002000u); // KUSEG VPN not covered by reset's zeroed TLB entries.
    CHECK(vector_cpu.step());
    CHECK(vector_cpu.exception() == Cpu::Exception::TlbLoad);
    CHECK(vector_cpu.pc() == 0xFFFFFFFFBFC00200ull);
    vector_cpu.reset();
    vector_cpu.cp0().write(12, (1ull << 22) | (1ull << 7)); // BEV + KX.
    vector_cpu.set_pc(0x00002000u);
    CHECK(vector_cpu.step());
    CHECK(vector_cpu.pc() == 0xFFFFFFFFBFC00280ull);
    vector_cpu.reset();
    vector_console.bus().write32(0x00001000u, 0x0000000Cu); // SYSCALL.
    vector_cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(vector_cpu.step());
    CHECK(vector_cpu.pc() == 0xFFFFFFFFBFC00380ull);

    // The 64DD RAM is a separate add-on memory range, not native RDRAM.
    Emulator with_64dd({Region::PAL, 4 * 1024 * 1024, true});
    with_64dd.initialize();
    CHECK(with_64dd.console().rdram_size() == 4 * 1024 * 1024);
    CHECK(with_64dd.console().has_64dd());
    CHECK(with_64dd.console().disk_drive()->expansion_ram_size() == 4 * 1024 * 1024);
    with_64dd.console().bus().write32(0x00400000u, 0xA1B2C3D4u);
    CHECK(with_64dd.console().bus().read32(0x00400000u) == 0xA1B2C3D4u);
    CHECK(with_64dd.console().bus().read32(0x00000000u) == 0);
    with_64dd.reset();
    CHECK(with_64dd.console().bus().read32(0x00400000u) == 0);
    with_64dd.shutdown();

    bool rejected_8mb_native = false;
    try {
        Emulator invalid({Region::NTSC, 8 * 1024 * 1024});
    } catch (const std::invalid_argument&) {
        rejected_8mb_native = true;
    }
    CHECK(rejected_8mb_native);

    // Shared-bus open-bus reads preserve the big-endian byte lane.
    N64 open_bus_console;
    open_bus_console.bus().write32(0x00000100u, 0x12345678u);
    CHECK(open_bus_console.bus().read32(0x05000000u) == 0x12345678u);
    open_bus_console.bus().write8(0x00000101u, 0xABu);
    CHECK(open_bus_console.bus().read8(0x05000001u) == 0xABu);

    // RSP scalar LW/SW are byte-addressed and wrap at the 4 KiB DMEM boundary.
    Rsp unaligned_rsp;
    unaligned_rsp.reset();
    unaligned_rsp.write_dmem(0x0FFFu, 0x11u);
    unaligned_rsp.write_dmem(0x0000u, 0x22u);
    unaligned_rsp.write_dmem(0x0001u, 0x33u);
    unaligned_rsp.write_dmem(0x0002u, 0x44u);
    const auto rsp_lw_unaligned = (0x23u << 26) | (1u << 21) | (2u << 16);
    unaligned_rsp.write_imem(0, static_cast<std::uint8_t>(rsp_lw_unaligned >> 24));
    unaligned_rsp.write_imem(1, static_cast<std::uint8_t>(rsp_lw_unaligned >> 16));
    unaligned_rsp.write_imem(2, static_cast<std::uint8_t>(rsp_lw_unaligned >> 8));
    unaligned_rsp.write_imem(3, static_cast<std::uint8_t>(rsp_lw_unaligned));
    unaligned_rsp.set_reg(1, 0x0FFFu);
    unaligned_rsp.set_pc(0);
    unaligned_rsp.set_halted(false);
    CHECK(unaligned_rsp.run(1) == 1u);
    CHECK(unaligned_rsp.reg(2) == 0x11223344u);
    const auto rsp_sw_unaligned = (0x2Bu << 26) | (1u << 21) | (2u << 16);
    unaligned_rsp.write_imem(4, static_cast<std::uint8_t>(rsp_sw_unaligned >> 24));
    unaligned_rsp.write_imem(5, static_cast<std::uint8_t>(rsp_sw_unaligned >> 16));
    unaligned_rsp.write_imem(6, static_cast<std::uint8_t>(rsp_sw_unaligned >> 8));
    unaligned_rsp.write_imem(7, static_cast<std::uint8_t>(rsp_sw_unaligned));
    unaligned_rsp.set_reg(1, 0x0FFEu);
    unaligned_rsp.set_pc(4);
    unaligned_rsp.set_halted(false);
    CHECK(unaligned_rsp.run(1) == 1u);
    CHECK(unaligned_rsp.read_dmem(0x0FFEu) == 0x11u);
    CHECK(unaligned_rsp.read_dmem(0x0FFFu) == 0x22u);
    CHECK(unaligned_rsp.read_dmem(0x0000u) == 0x33u);
    CHECK(unaligned_rsp.read_dmem(0x0001u) == 0x44u);

    // VMULU saturates to the full unsigned 16-bit range, and VGE equality
    // is false when either VCO carry/not-equal flag is set.
    for (std::uint8_t lane = 0; lane < 8; ++lane) {
        vector_rsp.set_vector_element(1, lane, 0x8000u);
        vector_rsp.set_vector_element(2, lane, 0x8000u);
    }
    CHECK(execute_vector(0x01)); // VMULU: (-1.0 * -1.0) -> unsigned 0x8000.
    CHECK(vector_rsp.vector_element(3, 0) == 0x8000u);
    vector_rsp.set_vector_element(1, 0, 10u);
    vector_rsp.set_vector_element(2, 0, 10u);
    vector_rsp.set_reg(1, 1u);
    const auto ctc2_vco_low = (0x12u << 26) | (6u << 21) | (1u << 16);
    vector_rsp.write_imem(0, static_cast<std::uint8_t>(ctc2_vco_low >> 24));
    vector_rsp.write_imem(1, static_cast<std::uint8_t>(ctc2_vco_low >> 16));
    vector_rsp.write_imem(2, static_cast<std::uint8_t>(ctc2_vco_low >> 8));
    vector_rsp.write_imem(3, static_cast<std::uint8_t>(ctc2_vco_low));
    vector_rsp.set_pc(0);
    vector_rsp.set_halted(false);
    CHECK(vector_rsp.run(1) == 1u);
    CHECK((vector_rsp.vco() & 1u) != 0);
    CHECK(execute_vector(0x23)); // VGE must not select VS for equality with VCO_LO set.
    CHECK((vector_rsp.vcc() & 1u) == 0u);

    // Texture rectangle commands are 16 bytes; the second word must not be
    // interpreted as a new opcode, or the following FullSync is lost.
    N64 rdp_console;
    auto& rdp_bus = rdp_console.bus();
    rdp_bus.write64(0x00000900u, 0x2400000000000000ull);
    rdp_bus.write64(0x00000908u, 0x0000000000000000ull);
    rdp_bus.write64(0x00000910u, 0x2900000000000000ull);
    rdp_bus.write32(0x0410000Cu, 1u); // Clear XBUS_DMEM and use RDRAM.
    const auto commands_before_rect = rdp_console.dp().commands_executed();
    rdp_bus.write32(0x04100000u, 0x00000900u);
    rdp_bus.write32(0x04100004u, 0x00000918u);
    CHECK(rdp_console.dp().current() == 0x918u);
    CHECK(rdp_console.dp().commands_executed() == commands_before_rect + 2u);
    CHECK((rdp_bus.read32(0x04300008u) & (1u << 5)) != 0);


    // DPC_END is exclusive: an incomplete 64-bit command remains queued
    // until the rest of its packet becomes available.
    rdp_bus.write64(0x00000A00u, 0x0000000000000000ull); // NoOp.
    const auto commands_before_partial = rdp_console.dp().commands_executed();
    rdp_bus.write32(0x04100000u, 0x00000A00u);
    rdp_bus.write32(0x04100004u, 0x00000A04u);
    CHECK(rdp_console.dp().current() == 0xA00u);
    CHECK(rdp_console.dp().commands_executed() == commands_before_partial);
    rdp_bus.write32(0x04100004u, 0x00000A08u);
    CHECK(rdp_console.dp().current() == 0xA08u);
    CHECK(rdp_console.dp().commands_executed() == commands_before_partial + 1u);

    // VR4300 unaligned loads leave their destination untouched on a TLB fault.
    N64 unaligned_cpu_console;
    auto& unaligned_cpu = unaligned_cpu_console.cpu();
    auto& unaligned_bus = unaligned_cpu_console.bus();
    unaligned_bus.write32(0x00000200u, 0x11223344u);
    unaligned_cpu.set_reg(1, 0xFFFFFFFF80000201ull);
    unaligned_cpu.set_reg(2, 0xAABBCCDDu);
    unaligned_bus.write32(0x00001000u, 0x88220000u); // LWL r2,0(r1).
    unaligned_cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.reg(2) == 0x223344DDu);
    unaligned_cpu.reset();
    unaligned_cpu.set_reg(1, 0xFFFFFFFF80000201ull);
    unaligned_cpu.set_reg(2, 0xAABBCCDDu);
    unaligned_bus.write32(0x00001000u, 0x98220000u); // LWR r2,0(r1).
    unaligned_cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.reg(2) == 0xFFFFFFFFAABB1122ull);
    unaligned_cpu.reset();
    unaligned_cpu.set_reg(1, 0x00000100u); // Unmapped KUSEG address.
    unaligned_cpu.set_reg(2, 0xCAFEBABEull);
    unaligned_bus.write32(0x00001000u, 0x88220000u);
    unaligned_cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.exception() == Cpu::Exception::TlbLoad);
    CHECK(unaligned_cpu.reg(2) == 0xCAFEBABEull);

    // SWL/SWR/SDL/SDR share the ordinary store path so they invalidate an
    // overlapping LL reservation and cannot bypass cache/translation faults.
    unaligned_cpu.reset();
    unaligned_bus.write32(0x00000200u, 0x01020304u);
    unaligned_cpu.set_reg(1, 0xFFFFFFFF80000200ull);
    unaligned_cpu.set_reg(3, 0xAABBCCDDu);
    const std::uint32_t unaligned_store_program[] = {
        0xC0220000u, // LL r2,0(r1).
        0xA8230001u, // SWL r3,1(r1).
        0xE0240000u  // SC r4,0(r1): reservation was invalidated.
    };
    for (std::size_t i=0;i<std::size(unaligned_store_program);++i)
        unaligned_bus.write32(0x00001000u+static_cast<std::uint32_t>(i*4u),unaligned_store_program[i]);
    unaligned_cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.reg(4) == 0u);


    // A synchronous exception reports once, then the CPU continues at the
    // architectural exception vector and can return with ERET.
    N64 exception_console;
    auto& exception_cpu = exception_console.cpu();
    auto& exception_bus = exception_console.bus();
    exception_cpu.cp0().write(12, 1u); // Clear BEV; keep interrupts enabled.
    exception_bus.write32(0x00001000u, 0x0000000Cu); // SYSCALL.
    exception_bus.write32(0x00000180u, 0x42000018u); // ERET at general vector.
    constexpr std::uint64_t syscall_pc = 0xFFFFFFFF80001000ull;
    exception_cpu.set_pc(syscall_pc);
    CHECK(exception_cpu.step());
    CHECK(exception_cpu.exception() == Cpu::Exception::SystemCall);
    CHECK(exception_cpu.pc() == 0xFFFFFFFF80000180ull);
    CHECK(exception_cpu.step()); // Execute the exception handler's ERET.
    CHECK(exception_cpu.pc() == syscall_pc);
    CHECK(exception_cpu.exception() == Cpu::Exception::None);

    std::cout << "\nPASS: " << checks << " checks completed.\n";
#undef CHECK
    return 0;
}    // Context only accepts PTEBase writes; BadVPN2 is updated by BadVAddr.
    cpu.cp0().write(4, 0xFF800000u);
    cpu.cp0().set_bad_vaddr(0x12345000u);
    CHECK(cpu.cp0().read(4) == (0xFF800000u | ((0x12345000u >> 9) & 0x007FFFF0u)));
    cpu.cp0().write(4, 0x0000000Fu);
    CHECK((cpu.cp0().read(4) & 0xFu) == 0u);

    // An unusable COP1 branch must not leak a phantom delay slot into the
    // exception handler. A second exception there must have BD clear.
    cpu.reset();
    cpu.cp0().write(12, 0); // Kernel mode, BEV clear, CU1 disabled.
    bus.write32(0x00001000u, 0x45000001u); // BC1F +1, raises Coprocessor Unusable.
    bus.write32(0x00000180u, 0x0000000Cu); // SYSCALL at the general exception vector.
    cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 28) & 3u) == 1u);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::SystemCall);
    CHECK((cpu.cp0().cause() & (1ull << 31)) == 0u);

    // Absent COP2 operations raise Coprocessor Unusable with CE=2,
    // including vector load/store encodings.
    cpu.reset();
    bus.write32(0x00001000u, 0x48400000u); // COP2.
    cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 28) & 3u) == 2u);
    cpu.reset();
    bus.write32(0x00001000u, 0xC8220000u); // LWC2 r2,0(r1).
    cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 28) & 3u) == 2u);
    cpu.reset();
    bus.write32(0x00001000u, 0x4C000000u); // COP3.
    cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 28) & 3u) == 3u);

    // User-mode CP0 access without CU0 raises Coprocessor Unusable (CE=0).
    cpu.reset();
    cpu.cp0().write(12, 2ull << 3); // KSU=10 (user), CU0 clear.
    cpu.cp0().write(2, 0x47u); // EntryLo0: physical page 0x1000, V+D+G.
    cpu.cp0().write(3, 0x47u);
    cpu.cp0().write(10, 0u);
    cpu.cp0().write(0, 0u);
    cpu.cp0().tlb_write_indexed();
    bus.write32(0x00001000u, 0x40026000u); // MFC0 r2, Status.
    cpu.set_pc(0x00000000u);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 28) & 3u) == 0u);
    bus.write32(0x00000180u, 0x24030007u); // ADDIU r3,r0,7 in kernel handler.
    CHECK(cpu.step());
    CHECK(cpu.reg(3) == 7u);
    CHECK(cpu.pc() == 0xFFFFFFFF80000184ull);

    // CP0 Status IsC/SwC bits control isolation through normal CPU loads/stores.
    cpu.reset();
    bus.write32(0x00008000u, 0x12345678u);
    CHECK(cpu.caches().read32(0x00008000u) == 0x12345678u); // Prime the D-cache tag.
    cpu.set_reg(1, 0x80008000u);
    cpu.set_reg(2, 0x00410000u); // BEV + IsC, SwC=0 selects D-cache
    cpu.set_reg(3, 0xCAFED00Du);
    cpu.set_reg(4, 0x00400000u); // Clear IsC
    const std::uint32_t isolation_program[] = {
        0x40826000u, // MTC0 r2, Status
        0xAC230000u, // SW r3, 0(r1) while isolated
        0x40846000u, // MTC0 r4, Status
        0x8C250000u  // LW r5, 0(r1) from the modified cache line
    };
    for (std::size_t i = 0; i < std::size(isolation_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), isolation_program[i]);
    cpu.set_pc(virtual_code_base);
    for (int i = 0; i < 4; ++i) CHECK(cpu.step());
    CHECK(bus.read32(0x00008000u) == 0x12345678u);
    // LW sign-extends bit 31 into the VR4300's 64-bit GPR.
    CHECK(cpu.reg(5) == 0xFFFFFFFFCAFED00Dull);

    // VR4300 CACHE Index_Load_Tag / Index_Store_Tag and CP0 TagLo/TagHi.
    cpu.caches().reset();
    bus.write32(0x0010C000u, 0x10203040u);
    CHECK(cpu.caches().fetch32(0x0010C000u) == 0x10203040u);
    std::uint32_t tag_lo = 0;
    cpu.caches().operate(0x04u, 0x0010C000u, &tag_lo);
    CHECK(tag_lo == (((0x0010C000u >> 4) & 0x0FFFFF00u) | 0x80u));
    tag_lo = ((0x00110000u >> 4) & 0x0FFFFF00u) | 0x80u;
    cpu.caches().operate(0x08u, 0x0010C000u, &tag_lo);
    tag_lo = 0;
    cpu.caches().operate(0x04u, 0x0010C000u, &tag_lo);
    CHECK(tag_lo == (((0x00110000u >> 4) & 0x0FFFFF00u) | 0x80u));

    cpu.caches().reset();
    bus.write32(0x0010E000u, 0x55667788u);
    CHECK(cpu.caches().read32(0x0010E000u) == 0x55667788u);
    tag_lo = 0;
    cpu.caches().operate(0x05u, 0x0010E000u, &tag_lo);
    CHECK(tag_lo == (((0x0010E000u >> 4) & 0x0FFFFF00u) | 0xC0u));
    tag_lo = ((0x00110000u >> 4) & 0x0FFFFF00u) | 0xC0u;
    cpu.caches().operate(0x09u, 0x0010E000u, &tag_lo);
    tag_lo = 0;
    cpu.caches().operate(0x05u, 0x0010E000u, &tag_lo);
    CHECK(tag_lo == (((0x00110000u >> 4) & 0x0FFFFF00u) | 0xC0u));

    CpuRegisters tag_registers;
    tag_registers.reset();
    tag_registers.write(28, 0xFFFFFFFFu);
    tag_registers.write(29, 0xFFFFFFFFu);
    CHECK(tag_registers.read(28) == 0x0FFFFFC0u);
    CHECK(tag_registers.read(29) == 0u);
    CHECK(tag_registers.read(26) == 0u && tag_registers.read(27) == 0u);

    // VR4300 cache geometries differ: I-cache lines are 32 bytes while
    // D-cache lines are 16 bytes. External writes within a cached line remain
    // invisible until invalidation; writes to the next line are fetched fresh.
    cpu.caches().reset();
    bus.write32(0x00010000u, 0x11223344u);
    bus.write32(0x0001001Cu, 0x55667788u);
    CHECK(cpu.caches().fetch32(0x00010000u) == 0x11223344u);
    bus.write32(0x0001001Cu, 0xAABBCCDDu);
    bus.write32(0x00010020u, 0xDEADBEEFu);
    CHECK(cpu.caches().fetch32(0x0001001Cu) == 0x55667788u);
    CHECK(cpu.caches().fetch32(0x00010020u) == 0xDEADBEEFu);

    cpu.caches().reset();
    bus.write32(0x00012000u, 0x01020304u);
    bus.write32(0x0001200Cu, 0x11121314u);
    bus.write32(0x00012010u, 0x21222324u);
    CHECK(cpu.caches().read32(0x00012000u) == 0x01020304u);
    bus.write32(0x0001200Cu, 0xA1A2A3A4u);
    bus.write32(0x00012010u, 0xB1B2B3B4u);
    CHECK(cpu.caches().read32(0x0001200Cu) == 0x11121314u);
    CHECK(cpu.caches().read32(0x00012010u) == 0xB1B2B3B4u);

    // D-cache is write-back: bus memory is updated on explicit writeback
    // or dirty-line eviction, not immediately on every cached store.
    cpu.caches().reset();
    bus.write32(0x00002000u, 0x11111111u);
    cpu.caches().write32(0x00002000u, 0xAABBCCDDu);
    CHECK(bus.read32(0x00002000u) == 0x11111111u);
    cpu.caches().operate(0x19u, 0x00002000u); // Hit writeback
    CHECK(bus.read32(0x00002000u) == 0xAABBCCDDu);
    cpu.caches().write32(0x00002000u, 0x55667788u);
    cpu.caches().operate(0x15u, 0x00002000u); // Hit writeback invalidate
    CHECK(bus.read32(0x00002000u) == 0x55667788u);
    CHECK(cpu.caches().read32(0x00002000u) == 0x55667788u);

    // Dirty eviction writes the old line back before reusing its direct-map slot.
    cpu.caches().reset();
    bus.write32(0x00004000u, 0x01020304u);
    cpu.caches().write32(0x00004000u, 0xDEADBEEFu);
    cpu.caches().read32(0x00006000u); // Same D-cache index, different tag
    CHECK(bus.read32(0x00004000u) == 0xDEADBEEFu);

    // Isolated D-cache accesses modify cache data only; they never touch RDRAM.
    cpu.caches().reset();
    bus.write32(0x00008000u, 0x12345678u);
    CHECK(cpu.caches().read32(0x00008000u) == 0x12345678u); // Preserve a valid tag.
    cpu.caches().set_isolation(true, false);
    cpu.caches().write32(0x00008000u, 0xCAFEBABEu);
    CHECK(bus.read32(0x00008000u) == 0x12345678u);
    CHECK(cpu.caches().read32(0x00008000u) == 0xCAFEBABEu);
    cpu.caches().set_isolation(false, false);
    CHECK(cpu.caches().read32(0x00008000u) == 0xCAFEBABEu); // Existing valid tag remains intact.
    cpu.caches().operate(0x15u, 0x00008000u);
    CHECK(bus.read32(0x00008000u) == 0x12345678u); // Isolated writes were not dirty.

    // SwC selects the instruction-cache array while IsC is active.
    cpu.caches().reset();
    bus.write32(0x00009000u, 0x0BADF00Du);
    CHECK(cpu.caches().fetch32(0x00009000u) == 0x0BADF00Du); // Prime the I-cache tag.
    cpu.caches().set_isolation(true, true);
    cpu.caches().write32(0x00009000u, 0x13579BDFu);
    CHECK(cpu.caches().read32(0x00009000u) == 0x13579BDFu);
    CHECK(bus.read32(0x00009000u) == 0x0BADF00Du);
    cpu.caches().set_isolation(false, false);
    CHECK(cpu.caches().fetch32(0x00009000u) == 0x13579BDFu); // Existing valid tag remains intact.

    // I-cache remains stale until its line is explicitly invalidated.
    cpu.caches().reset();
    bus.write32(0x0000A000u, 0x11223344u);
    CHECK(cpu.caches().fetch32(0x0000A000u) == 0x11223344u);
    bus.write32(0x0000A000u, 0xA1B2C3D4u);
    CHECK(cpu.caches().fetch32(0x0000A000u) == 0x11223344u);
    cpu.caches().operate(0x10u, 0x0000A000u);
    CHECK(cpu.caches().fetch32(0x0000A000u) == 0xA1B2C3D4u);

    // Hit invalidate/fill must discard a stale I-cache line and fetch fresh data.
    cpu.caches().reset();
    bus.write32(0x0000B000u, 0x01020304u);
    CHECK(cpu.caches().fetch32(0x0000B000u) == 0x01020304u);
    bus.write32(0x0000B000u, 0xAABBCCDDu);
    cpu.caches().operate(0x14u, 0x0000B000u);
    CHECK(cpu.caches().fetch32(0x0000B000u) == 0xAABBCCDDu);

    // CPU COP1 transfer and arithmetic opcodes are wired to the FPU register file.
    cpu.reset();
    cpu.cp0().write(12, (1ull << 29) | (1ull << 22)); // CU1 + BEV.
    cpu.set_reg(1, std::bit_cast<std::uint32_t>(1.5f));
    cpu.set_reg(2, std::bit_cast<std::uint32_t>(2.25f));
    const std::uint32_t cpu_cop1_program[] = {
        (0x11u << 26) | (4u << 21) | (1u << 16) | (1u << 11), // MTC1 r1,f1
        (0x11u << 26) | (4u << 21) | (2u << 16) | (2u << 11), // MTC1 r2,f2
        (0x11u << 26) | (16u << 21) | (2u << 16) | (1u << 11) | (3u << 6), // ADD.S f3,f1,f2
        (0x11u << 26) | (3u << 16) | (3u << 11) // MFC1 r3,f3
    };
    for (std::size_t i = 0; i < std::size(cpu_cop1_program); ++i)
        bus.write32(code_base + static_cast<std::uint32_t>(i * 4), cpu_cop1_program[i]);
    cpu.set_pc(virtual_code_base);
    for (std::size_t i = 0; i < std::size(cpu_cop1_program); ++i) CHECK(cpu.step());
    CHECK(cpu.reg(3) == std::bit_cast<std::uint32_t>(3.75f));

    // A floating-point exception in a branch delay slot records the branch PC and BD bit.
    cpu.reset();
    cpu.cp0().write(12, (1ull << 29) | (1ull << 22)); // CU1 + BEV.
    cpu.fpu().write_control(31, 1u << 11); // Enable Invalid Operation.
    cpu.fpu().write_single(1, false, 0u);
    cpu.fpu().write_single(2, false, 0u);
    const auto cpu_div_s = (0x11u << 26) | (16u << 21) | (2u << 16) |
                           (1u << 11) | (3u << 6) | 0x03u;
    bus.write32(code_base, 0x10000001u); // BEQ r0,r0,+1
    bus.write32(code_base + 4u, cpu_div_s);
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step());
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::FloatingPoint);
    CHECK(cpu.cp0().epc() == virtual_code_base);
    CHECK((cpu.cp0().cause() & (1ull << 31)) != 0); // BD
    CHECK((cpu.cp0().cause() & (31ull << 2)) == (15ull << 2)); // ExcCode FPE
    CHECK(cpu.fpu().exception_enabled());

    // CTC1 writing a pending enabled cause immediately enters the FPE handler.
    cpu.reset();
    cpu.cp0().write(12, (1ull << 29) | (1ull << 22));
    cpu.set_reg(1, (1ull << 16) | (1ull << 11)); // Invalid Cause + Invalid Enable.
    const auto ctc1_pending = (0x11u << 26) | (0x06u << 21) | (1u << 16) | (31u << 11);
    bus.write32(code_base, ctc1_pending);
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::FloatingPoint);
    CHECK(((cpu.cp0().cause() >> 2) & 31u) == 15u);
    CHECK((cpu.fpu().read_control(31) & (1u << 16)) != 0);

    // COP1 is unusable when Status.CU1 is clear.
    cpu.reset();
    cpu.cp0().write(12, 1ull << 22); // BEV, CU1 disabled.
    bus.write32(code_base, cpu_div_s);
    cpu.set_pc(virtual_code_base);
    CHECK(cpu.step());
    CHECK(cpu.exception() == Cpu::Exception::CoprocessorUnusable);
    CHECK(((cpu.cp0().cause() >> 2) & 31u) == 11u);

    emulator.shutdown();
    CHECK(!emulator.is_initialized());

    // VR4300 COP1 register formats, arithmetic and condition-code comparisons.
    CpuFpu fpu;
    fpu.reset();
    fpu.write_single(1, false, std::bit_cast<std::uint32_t>(1.5f));
    fpu.write_single(2, false, std::bit_cast<std::uint32_t>(2.25f));
    const auto cop1_add_s = (0x11u << 26) | (16u << 21) | (2u << 16) |
                            (1u << 11) | (3u << 6) | 0x00u;
    CHECK(fpu.execute(cop1_add_s, false));
    CHECK(std::bit_cast<float>(fpu.read_single(3, false)) == 3.75f);
    const auto cop1_cmp_lt_s = (0x11u << 26) | (16u << 21) | (2u << 16) |
                               (1u << 11) | 0x34u;
    CHECK(fpu.execute(cop1_cmp_lt_s, false));
    CHECK(fpu.condition());
    fpu.write_double(4, false, std::bit_cast<std::uint64_t>(12.5));
    CHECK(std::bit_cast<double>(fpu.read_double(4, false)) == 12.5);
    // FR=0 double-precision destinations must use an even FGR.
    const auto cvt_d_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (6u << 6) | 0x21u;
    CHECK(fpu.execute(cvt_d_s, false));
    CHECK(std::bit_cast<double>(fpu.read_double(6, false)) == 1.5);
    const auto cvt_s_d = (0x11u << 26) | (17u << 21) | (4u << 11) | (6u << 6) | 0x20u;
    CHECK(fpu.execute(cvt_s_d, false));
    CHECK(std::bit_cast<float>(fpu.read_single(6, false)) == 12.5f);
    fpu.write_control(31, (1u << 24) | (1u << 25)); // FS is bit 24; bit 25 is reserved.
    CHECK((fpu.read_control(31) & (1u << 24)) != 0);
    CHECK((fpu.read_control(31) & (1u << 25)) == 0);
    CHECK(fpu.read_control(0) == 0x00000B00u && fpu.read_control(1) == 0);

    // FR=0 double values are assembled from even/odd FGR low words.
    fpu.reset();
    const std::uint64_t paired_value = 0x4029000000000000ull;
    fpu.write_double(4, false, paired_value);
    CHECK(static_cast<std::uint32_t>(fpu.read_fpr(4)) == 0x00000000u);
    CHECK(static_cast<std::uint32_t>(fpu.read_fpr(5)) == 0x40290000u);
    CHECK(fpu.read_double(4, false) == paired_value);
    fpu.write_double(5, true, 0x4004000000000000ull);
    CHECK(fpu.read_double(5, true) == 0x4004000000000000ull);

    // Complete fixed-point conversion family: CVT, ROUND, TRUNC, CEIL, FLOOR.
    fpu.reset();
    fpu.write_single(1, false, std::bit_cast<std::uint32_t>(2.75f));
    const auto cvt_w_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (7u << 6) | 0x24u;
    CHECK(fpu.execute(cvt_w_s, false));
    CHECK(fpu.read_single(7, false) == 3u); // RN, ties-to-even.
    const auto trunc_w_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (8u << 6) | 0x0Du;
    CHECK(fpu.execute(trunc_w_s, false));
    CHECK(fpu.read_single(8, false) == 2u);
    const auto ceil_w_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (9u << 6) | 0x0Eu;
    CHECK(fpu.execute(ceil_w_s, false));
    CHECK(fpu.read_single(9, false) == 3u);
    const auto floor_w_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (10u << 6) | 0x0Fu;
    CHECK(fpu.execute(floor_w_s, false));
    CHECK(fpu.read_single(10, false) == 2u);
    const auto round_l_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (12u << 6) | 0x08u;
    CHECK(fpu.execute(round_l_s, false));
    CHECK(fpu.read_double(12, false) == 3u);

    // CVT.S.S and CVT.D.D are reserved-format combinations on the VR4300.
    fpu.reset();
    const auto cvt_s_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (2u << 6) | 0x20u;
    CHECK(fpu.execute(cvt_s_s, false));
    CHECK((fpu.read_control(31) & (1u << 17)) != 0);

    // ROUND.W uses round-to-nearest-even regardless of the FCR31 RM setting.
    fpu.reset();
    fpu.write_control(31, 1u); // RM=round toward zero.
    fpu.write_single(1, false, std::bit_cast<std::uint32_t>(2.5f));
    const auto round_w_s = (0x11u << 26) | (16u << 21) | (1u << 11) | (2u << 6) | 0x0Cu;
    CHECK(fpu.execute(round_w_s, false));
    CHECK(fpu.read_single(2, false) == 2u); // Exact tie to even.

    // Integer-format sources convert to both IEEE formats.
    fpu.write_single(13, false, 42u);
    const auto cvt_s_w = (0x11u << 26) | (20u << 21) | (13u << 11) | (15u << 6) | 0x20u;
    CHECK(fpu.execute(cvt_s_w, false));
    CHECK(std::bit_cast<float>(fpu.read_single(15, false)) == 42.0f);
    fpu.write_double(14, false, 1234567890123ull);
    const auto cvt_d_l = (0x11u << 26) | (21u << 21) | (14u << 11) | (16u << 6) | 0x21u;
    CHECK(fpu.execute(cvt_d_l, false));
    CHECK(std::bit_cast<double>(fpu.read_double(16, false)) == 1234567890123.0);

    // Masked exceptions set sticky Flags; enabled exceptions trap and suppress the destination write.
    fpu.reset();
    fpu.write_single(1, false, 0u);
    fpu.write_single(2, false, 0u);
    fpu.write_single(3, false, 0xDEADBEEFu);
    const auto div_s = (0x11u << 26) | (16u << 21) | (2u << 16) |
                       (1u << 11) | (3u << 6) | 0x03u;
    CHECK(fpu.execute(div_s, false));
    CHECK((fpu.read_control(31) & (1u << 16)) != 0); // Invalid Cause.
    CHECK((fpu.read_control(31) & (1u << 6)) != 0);  // Sticky Invalid Flag.
    CHECK(!fpu.exception_enabled());
    fpu.write_single(1, false, std::bit_cast<std::uint32_t>(1.0f));
    fpu.write_single(2, false, std::bit_cast<std::uint32_t>(1.0f));
    const auto add_valid_s = (0x11u << 26) | (16u << 21) | (2u << 16) |
                             (1u << 11) | (4u << 6) | 0x00u;
    CHECK(fpu.execute(add_valid_s, false));
    CHECK((fpu.read_control(31) & 0x0003F000u) == 0); // Cause is per-operation.
    CHECK((fpu.read_control(31) & (1u << 6)) != 0); // Flags remain sticky.
    fpu.write_control(31, 1u << 11); // Enable Invalid.
    fpu.write_single(1, false, 0u);
    fpu.write_single(2, false, 0u); // 0.0 / 0.0 raises Invalid.
    fpu.write_single(3, false, 0xDEADBEEFu);
    CHECK(fpu.execute(div_s, false));
    CHECK(fpu.exception_enabled());
    CHECK((fpu.read_control(31) & (1u << 16)) != 0);
    CHECK(fpu.read_single(3, false) == 0xDEADBEEFu); // Trapped op did not commit.
    fpu.write_control(31, 0);
    CHECK(!fpu.exception_enabled());

    // FS flushes denormal results to the directed-rounding minimum normal or signed zero.
    fpu.reset();
    fpu.write_control(31, 1u << 24);
    fpu.write_single(1, false, 0x00800000u); // Smallest positive normal.
    fpu.write_single(2, false, std::bit_cast<std::uint32_t>(0.5f));
    const auto multiply_subnormal = (0x11u << 26) | (16u << 21) | (2u << 16) |
                                    (1u << 11) | (3u << 6) | 0x02u;
    CHECK(fpu.execute(multiply_subnormal, false));
    CHECK(fpu.read_single(3, false) == 0u);
    CHECK((fpu.read_control(31) & (1u << 13)) != 0);
    CHECK((fpu.read_control(31) & (1u << 12)) != 0);

    // Unsupported COP1 operations use the VR4300 Unimplemented Operation cause.
    fpu.reset();
    const auto unsupported = (0x11u << 26) | (16u << 21) | (1u << 11) | 0x1Fu;
    CHECK(fpu.execute(unsupported, false));
    CHECK((fpu.read_control(31) & (1u << 17)) != 0);
    CHECK(fpu.exception_enabled());

    // Quiet NaNs and denormal operands follow the VR4300 unimplemented-operation rules.
    fpu.reset();
    fpu.write_single(1, false, 0x7FC00000u); // Quiet NaN.
    fpu.write_single(2, false, std::bit_cast<std::uint32_t>(1.0f));
    const auto compare_unordered = (0x11u << 26) | (16u << 21) | (2u << 16) |
                                   (1u << 11) | 0x31u; // C.UN.S
    CHECK(fpu.execute(compare_unordered, false));
    CHECK(fpu.condition());
    CHECK((fpu.read_control(31) & (1u << 17)) == 0);
    const auto compare_ordered_less = (0x11u << 26) | (16u << 21) | (2u << 16) |
                                      (1u << 11) | 0x34u; // C.OLT.S
    CHECK(fpu.execute(compare_ordered_less, false));
    CHECK((fpu.read_control(31) & (1u << 16)) != 0);
    CHECK((fpu.read_control(31) & (1u << 17)) == 0);

    fpu.reset();
    fpu.write_single(1, false, 1u); // Denormal source.
    fpu.write_single(2, false, 0u);
    fpu.write_single(3, false, 0xDEADBEEFu);
    const auto add_denormal_input = (0x11u << 26) | (16u << 21) | (2u << 16) |
                                    (1u << 11) | (3u << 6) | 0x00u;
    CHECK(fpu.execute(add_denormal_input, false));
    CHECK((fpu.read_control(31) & (1u << 17)) != 0);
    CHECK(fpu.read_single(3, false) == 0xDEADBEEFu);

    // Integer conversion overflow is an unimplemented operation on the VR4300.
    fpu.reset();
    fpu.write_single(1, false, std::bit_cast<std::uint32_t>(2147483648.0f));
    CHECK(fpu.execute(cvt_w_s, false));
    CHECK((fpu.read_control(31) & (1u << 17)) != 0);

    // Cartridge normalization, physical ROM mapping and experimental HLE entry.
    std::vector<std::uint8_t> synthetic_rom(0x2000u, 0u);
    synthetic_rom[0] = 0x80u; synthetic_rom[1] = 0x37u;
    synthetic_rom[2] = 0x12u; synthetic_rom[3] = 0x40u;
    const char synthetic_title[] = "JUMBO64 BOOT TEST";
    for (std::size_t i = 0; i < sizeof(synthetic_title) - 1; ++i)
        synthetic_rom[0x20u + i] = static_cast<std::uint8_t>(synthetic_title[i]);
    synthetic_rom[0x3Eu] = 'E';
    synthetic_rom[0x10u] = 0x12u;
    synthetic_rom[0x11u] = 0x34u;
    synthetic_rom[0x12u] = 0x56u;
    synthetic_rom[0x13u] = 0x78u;
    synthetic_rom[0x1000u] = 0x24u; // ADDIU r1,r0,42 in the second-stage boot image.
    synthetic_rom[0x1001u] = 0x01u;
    synthetic_rom[0x1002u] = 0x00u;
    synthetic_rom[0x1003u] = 0x2Au;
    N64 cartridge_console;
    cartridge_console.load_cartridge(synthetic_rom);
    CHECK(cartridge_console.cartridge_loaded());
    CHECK(cartridge_console.cartridge().size() == 0x2000u);
    CHECK(cartridge_console.cartridge().title() == "JUMBO64 BOOT TEST");
    CHECK(cartridge_console.cartridge().country_code() == 'E');
    CHECK(cartridge_console.cartridge().crc1() == 0x12345678u);
    CHECK(cartridge_console.bus().read32(Cartridge::BaseAddress) == 0x80371240u);
    CHECK(cartridge_console.bus().read32(Cartridge::BaseAddress + 0x1000u) == 0x2401002Au);
    cartridge_console.boot_cartridge_hle();
    CHECK(cartridge_console.cpu().pc() == 0xFFFFFFFF80000400ull);
    CHECK(cartridge_console.bus().read32(0x00000400u) == 0x2401002Au);
    CHECK(cartridge_console.cpu().step());
    CHECK(cartridge_console.cpu().reg(1) == 42u);

    auto v64_image = synthetic_rom;
    for (std::size_t i = 0; i + 1 < v64_image.size(); i += 2)
        std::swap(v64_image[i], v64_image[i + 1]);
    N64 v64_console;
    v64_console.load_cartridge(std::move(v64_image));
    CHECK(v64_console.bus().read32(Cartridge::BaseAddress) == 0x80371240u);
    auto n64_image = synthetic_rom;
    for (std::size_t i = 0; i + 3 < n64_image.size(); i += 4) {
        std::swap(n64_image[i], n64_image[i + 3]);
        std::swap(n64_image[i + 1], n64_image[i + 2]);
    }
    N64 n64_console;
    n64_console.load_cartridge(std::move(n64_image));
    CHECK(n64_console.bus().read32(Cartridge::BaseAddress) == 0x80371240u);
    cartridge_console.eject_cartridge();
    CHECK(!cartridge_console.cartridge_loaded());

    // PIF window exposes writable PIF RAM while the absent boot ROM remains open bus.
    N64 pif_console;
    CHECK(pif_console.bus().read8(0x1FC00000u) == 0xFFu);
    CHECK(!pif_console.io().boot_rom_available());
    CHECK(pif_console.bus().read8(0x1FC007C0u) == 0u);
    pif_console.bus().write8(0x1FC007C0u, 0x5Au);
    CHECK(pif_console.bus().read8(0x1FC007C0u) == 0x5Au);
    pif_console.bus().write8(0x1FC007FFu, 0xA5u);
    CHECK(pif_console.bus().read8(0x1FC007FFu) == 0xA5u);
    pif_console.reset();
    CHECK(pif_console.bus().read8(0x1FC007C0u) == 0u);


    // SI DMA moves exactly 64 bytes between RDRAM and PIF RAM and raises
    // the Serial interrupt when the transfer completes.
    for (std::uint32_t i = 0; i < SerialInterface::PifRamSize; ++i)
        pif_console.bus().write8(0x00002000u + i, static_cast<std::uint8_t>(i ^ 0x5Au));
    pif_console.bus().write32(0x04800000u, 0x00002000u); // SI_DRAM_ADDR.
    pif_console.bus().write32(0x04800010u, SerialInterface::PifRamAddress); // DRAM -> PIF.
    for (std::uint32_t i = 0; i < SerialInterface::PifRamSize; ++i)
        CHECK(pif_console.io().ram(static_cast<std::uint8_t>(i)) == static_cast<std::uint8_t>(i ^ 0x5Au));
    CHECK((pif_console.si().status() & 0x1000u) != 0);
    CHECK((pif_console.bus().read32(0x04300008u) & (1u << 1)) != 0);
    pif_console.bus().write32(0x04800018u, 0x1000u); // Clear SI interrupt.
    CHECK((pif_console.si().status() & 0x1000u) == 0);
    CHECK((pif_console.bus().read32(0x04300008u) & (1u << 1)) == 0);

    for (std::uint32_t i = 0; i < SerialInterface::PifRamSize; ++i)
        pif_console.bus().write8(0x1FC007C0u + i, static_cast<std::uint8_t>(0xA0u + i));
    pif_console.bus().write32(0x04800000u, 0x00002100u);
    pif_console.bus().write32(0x04800004u, SerialInterface::PifRamAddress); // PIF -> DRAM.
    for (std::uint32_t i = 0; i < SerialInterface::PifRamSize; ++i)
        CHECK(pif_console.bus().read8(0x00002100u + i) == static_cast<std::uint8_t>(0xA0u + i));
    CHECK((pif_console.bus().read32(0x04300008u) & (1u << 1)) != 0);
    pif_console.bus().write32(0x04800018u, 0x1000u);

    pif_console.bus().write32(0x04800004u, 0x1FC00000u); // Invalid PIF address.
    CHECK((pif_console.si().status() & (1u << 3)) != 0);
    pif_console.bus().write32(0x04800018u, 1u << 3); // Clear DMA error.
    CHECK((pif_console.si().status() & (1u << 3)) == 0);
    pif_console.bus().write32(0x04800018u, 0x1000u);


    // MI_MODE uses write-one set/clear commands, and its DP acknowledge bit
    // lowers the shared Display Processor interrupt line.
    N64 mi_mode_console;
    auto& mi_mode_bus = mi_mode_console.bus();
    mi_mode_bus.write32(0x04300000u, 0x00000055u);
    CHECK((mi_mode_bus.read32(0x04300000u) & 0x7Fu) == 0x55u);
    mi_mode_bus.write32(0x04300000u, 1u << 8); // Set INIT_MODE (read bit 7).
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 7)) != 0);
    mi_mode_bus.write32(0x04300000u, 1u << 7); // Clear INIT_MODE.
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 7)) == 0);
    mi_mode_bus.write32(0x04300000u, 1u << 10); // Set EBUS_TEST_MODE.
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 8)) != 0);
    mi_mode_bus.write32(0x04300000u, 1u << 9); // Clear EBUS_TEST_MODE.
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 8)) == 0);
    mi_mode_bus.write32(0x04300000u, 1u << 13); // Set RDRAM_REG_MODE.
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 9)) != 0);
    mi_mode_bus.write32(0x04300000u, 1u << 12); // Clear RDRAM_REG_MODE.
    CHECK((mi_mode_bus.read32(0x04300000u) & (1u << 9)) == 0);
    mi_mode_console.mi().set_interrupt(MipsInterface::Interrupt::DisplayProcessor, true);
    CHECK((mi_mode_bus.read32(0x04300008u) & (1u << 5)) != 0);
    mi_mode_bus.write32(0x04300000u, 1u << 11); // MI_MODE lowers DP interrupt.
    CHECK((mi_mode_bus.read32(0x04300008u) & (1u << 5)) == 0);


    // BEV selects the uncached exception vectors; TLB refill vectors differ
    // between 32-bit compatibility and 64-bit kernel addressing.
    N64 vector_console;
    auto& vector_cpu = vector_console.cpu();
    vector_cpu.set_pc(0x00002000u); // KUSEG VPN not covered by reset's zeroed TLB entries.
    CHECK(vector_cpu.step());
    CHECK(vector_cpu.exception() == Cpu::Exception::TlbLoad);
    CHECK(vector_cpu.pc() == 0xFFFFFFFFBFC00200ull);
    vector_cpu.reset();
    vector_cpu.cp0().write(12, (1ull << 22) | (1ull << 7)); // BEV + KX.
    vector_cpu.set_pc(0x00002000u);
    CHECK(vector_cpu.step());
    CHECK(vector_cpu.pc() == 0xFFFFFFFFBFC00280ull);
    vector_cpu.reset();
    vector_console.bus().write32(0x00001000u, 0x0000000Cu); // SYSCALL.
    vector_cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(vector_cpu.step());
    CHECK(vector_cpu.pc() == 0xFFFFFFFFBFC00380ull);

    // The 64DD RAM is a separate add-on memory range, not native RDRAM.
    Emulator with_64dd({Region::PAL, 4 * 1024 * 1024, true});
    with_64dd.initialize();
    CHECK(with_64dd.console().rdram_size() == 4 * 1024 * 1024);
    CHECK(with_64dd.console().has_64dd());
    CHECK(with_64dd.console().disk_drive()->expansion_ram_size() == 4 * 1024 * 1024);
    with_64dd.console().bus().write32(0x00400000u, 0xA1B2C3D4u);
    CHECK(with_64dd.console().bus().read32(0x00400000u) == 0xA1B2C3D4u);
    CHECK(with_64dd.console().bus().read32(0x00000000u) == 0);
    with_64dd.reset();
    CHECK(with_64dd.console().bus().read32(0x00400000u) == 0);
    with_64dd.shutdown();

    bool rejected_8mb_native = false;
    try {
        Emulator invalid({Region::NTSC, 8 * 1024 * 1024});
    } catch (const std::invalid_argument&) {
        rejected_8mb_native = true;
    }
    CHECK(rejected_8mb_native);

    // Shared-bus open-bus reads preserve the big-endian byte lane.
    N64 open_bus_console;
    open_bus_console.bus().write32(0x00000100u, 0x12345678u);
    CHECK(open_bus_console.bus().read32(0x05000000u) == 0x12345678u);
    open_bus_console.bus().write8(0x00000101u, 0xABu);
    CHECK(open_bus_console.bus().read8(0x05000001u) == 0xABu);

    // RSP scalar LW/SW are byte-addressed and wrap at the 4 KiB DMEM boundary.
    Rsp unaligned_rsp;
    unaligned_rsp.reset();
    unaligned_rsp.write_dmem(0x0FFFu, 0x11u);
    unaligned_rsp.write_dmem(0x0000u, 0x22u);
    unaligned_rsp.write_dmem(0x0001u, 0x33u);
    unaligned_rsp.write_dmem(0x0002u, 0x44u);
    const auto rsp_lw_unaligned = (0x23u << 26) | (1u << 21) | (2u << 16);
    unaligned_rsp.write_imem(0, static_cast<std::uint8_t>(rsp_lw_unaligned >> 24));
    unaligned_rsp.write_imem(1, static_cast<std::uint8_t>(rsp_lw_unaligned >> 16));
    unaligned_rsp.write_imem(2, static_cast<std::uint8_t>(rsp_lw_unaligned >> 8));
    unaligned_rsp.write_imem(3, static_cast<std::uint8_t>(rsp_lw_unaligned));
    unaligned_rsp.set_reg(1, 0x0FFFu);
    unaligned_rsp.set_pc(0);
    unaligned_rsp.set_halted(false);
    CHECK(unaligned_rsp.run(1) == 1u);
    CHECK(unaligned_rsp.reg(2) == 0x11223344u);
    const auto rsp_sw_unaligned = (0x2Bu << 26) | (1u << 21) | (2u << 16);
    unaligned_rsp.write_imem(4, static_cast<std::uint8_t>(rsp_sw_unaligned >> 24));
    unaligned_rsp.write_imem(5, static_cast<std::uint8_t>(rsp_sw_unaligned >> 16));
    unaligned_rsp.write_imem(6, static_cast<std::uint8_t>(rsp_sw_unaligned >> 8));
    unaligned_rsp.write_imem(7, static_cast<std::uint8_t>(rsp_sw_unaligned));
    unaligned_rsp.set_reg(1, 0x0FFEu);
    unaligned_rsp.set_pc(4);
    unaligned_rsp.set_halted(false);
    CHECK(unaligned_rsp.run(1) == 1u);
    CHECK(unaligned_rsp.read_dmem(0x0FFEu) == 0x11u);
    CHECK(unaligned_rsp.read_dmem(0x0FFFu) == 0x22u);
    CHECK(unaligned_rsp.read_dmem(0x0000u) == 0x33u);
    CHECK(unaligned_rsp.read_dmem(0x0001u) == 0x44u);

    // VMULU saturates to the full unsigned 16-bit range, and VGE equality
    // is false when either VCO carry/not-equal flag is set.
    for (std::uint8_t lane = 0; lane < 8; ++lane) {
        vector_rsp.set_vector_element(1, lane, 0x8000u);
        vector_rsp.set_vector_element(2, lane, 0x8000u);
    }
    CHECK(execute_vector(0x01)); // VMULU: (-1.0 * -1.0) -> unsigned 0x8000.
    CHECK(vector_rsp.vector_element(3, 0) == 0x8000u);
    vector_rsp.set_vector_element(1, 0, 10u);
    vector_rsp.set_vector_element(2, 0, 10u);
    vector_rsp.set_reg(1, 1u);
    const auto ctc2_vco_low = (0x12u << 26) | (6u << 21) | (1u << 16);
    vector_rsp.write_imem(0, static_cast<std::uint8_t>(ctc2_vco_low >> 24));
    vector_rsp.write_imem(1, static_cast<std::uint8_t>(ctc2_vco_low >> 16));
    vector_rsp.write_imem(2, static_cast<std::uint8_t>(ctc2_vco_low >> 8));
    vector_rsp.write_imem(3, static_cast<std::uint8_t>(ctc2_vco_low));
    vector_rsp.set_pc(0);
    vector_rsp.set_halted(false);
    CHECK(vector_rsp.run(1) == 1u);
    CHECK((vector_rsp.vco() & 1u) != 0);
    CHECK(execute_vector(0x23)); // VGE must not select VS for equality with VCO_LO set.
    CHECK((vector_rsp.vcc() & 1u) == 0u);

    // Texture rectangle commands are 16 bytes; the second word must not be
    // interpreted as a new opcode, or the following FullSync is lost.
    N64 rdp_console;
    auto& rdp_bus = rdp_console.bus();
    rdp_bus.write64(0x00000900u, 0x2400000000000000ull);
    rdp_bus.write64(0x00000908u, 0x0000000000000000ull);
    rdp_bus.write64(0x00000910u, 0x2900000000000000ull);
    rdp_bus.write32(0x0410000Cu, 1u); // Clear XBUS_DMEM and use RDRAM.
    const auto commands_before_rect = rdp_console.dp().commands_executed();
    rdp_bus.write32(0x04100000u, 0x00000900u);
    rdp_bus.write32(0x04100004u, 0x00000918u);
    CHECK(rdp_console.dp().current() == 0x918u);
    CHECK(rdp_console.dp().commands_executed() == commands_before_rect + 2u);
    CHECK((rdp_bus.read32(0x04300008u) & (1u << 5)) != 0);


    // DPC_END is exclusive: an incomplete 64-bit command remains queued
    // until the rest of its packet becomes available.
    rdp_bus.write64(0x00000A00u, 0x0000000000000000ull); // NoOp.
    const auto commands_before_partial = rdp_console.dp().commands_executed();
    rdp_bus.write32(0x04100000u, 0x00000A00u);
    rdp_bus.write32(0x04100004u, 0x00000A04u);
    CHECK(rdp_console.dp().current() == 0xA00u);
    CHECK(rdp_console.dp().commands_executed() == commands_before_partial);
    rdp_bus.write32(0x04100004u, 0x00000A08u);
    CHECK(rdp_console.dp().current() == 0xA08u);
    CHECK(rdp_console.dp().commands_executed() == commands_before_partial + 1u);

    // VR4300 unaligned loads leave their destination untouched on a TLB fault.
    N64 unaligned_cpu_console;
    auto& unaligned_cpu = unaligned_cpu_console.cpu();
    auto& unaligned_bus = unaligned_cpu_console.bus();
    unaligned_bus.write32(0x00000200u, 0x11223344u);
    unaligned_cpu.set_reg(1, 0xFFFFFFFF80000201ull);
    unaligned_cpu.set_reg(2, 0xAABBCCDDu);
    unaligned_bus.write32(0x00001000u, 0x88220000u); // LWL r2,0(r1).
    unaligned_cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.reg(2) == 0x223344DDu);
    unaligned_cpu.reset();
    unaligned_cpu.set_reg(1, 0xFFFFFFFF80000201ull);
    unaligned_cpu.set_reg(2, 0xAABBCCDDu);
    unaligned_bus.write32(0x00001000u, 0x98220000u); // LWR r2,0(r1).
    unaligned_cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.reg(2) == 0xFFFFFFFFAABB1122ull);
    unaligned_cpu.reset();
    unaligned_cpu.set_reg(1, 0x00000100u); // Unmapped KUSEG address.
    unaligned_cpu.set_reg(2, 0xCAFEBABEull);
    unaligned_bus.write32(0x00001000u, 0x88220000u);
    unaligned_cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.exception() == Cpu::Exception::TlbLoad);
    CHECK(unaligned_cpu.reg(2) == 0xCAFEBABEull);

    // SWL/SWR/SDL/SDR share the ordinary store path so they invalidate an
    // overlapping LL reservation and cannot bypass cache/translation faults.
    unaligned_cpu.reset();
    unaligned_bus.write32(0x00000200u, 0x01020304u);
    unaligned_cpu.set_reg(1, 0xFFFFFFFF80000200ull);
    unaligned_cpu.set_reg(3, 0xAABBCCDDu);
    const std::uint32_t unaligned_store_program[] = {
        0xC0220000u, // LL r2,0(r1).
        0xA8230001u, // SWL r3,1(r1).
        0xE0240000u  // SC r4,0(r1): reservation was invalidated.
    };
    for (std::size_t i=0;i<std::size(unaligned_store_program);++i)
        unaligned_bus.write32(0x00001000u+static_cast<std::uint32_t>(i*4u),unaligned_store_program[i]);
    unaligned_cpu.set_pc(0xFFFFFFFF80001000ull);
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.step());
    CHECK(unaligned_cpu.reg(4) == 0u);


    // A synchronous exception reports once, then the CPU continues at the
    // architectural exception vector and can return with ERET.
    N64 exception_console;
    auto& exception_cpu = exception_console.cpu();
    auto& exception_bus = exception_console.bus();
    exception_cpu.cp0().write(12, 1u); // Clear BEV; keep interrupts enabled.
    exception_bus.write32(0x00001000u, 0x0000000Cu); // SYSCALL.
    exception_bus.write32(0x00000180u, 0x42000018u); // ERET at general vector.
    constexpr std::uint64_t syscall_pc = 0xFFFFFFFF80001000ull;
    exception_cpu.set_pc(syscall_pc);
    CHECK(exception_cpu.step());
    CHECK(exception_cpu.exception() == Cpu::Exception::SystemCall);
    CHECK(exception_cpu.pc() == 0xFFFFFFFF80000180ull);
    CHECK(exception_cpu.step()); // Execute the exception handler's ERET.
    CHECK(exception_cpu.pc() == syscall_pc);
    CHECK(exception_cpu.exception() == Cpu::Exception::None);

    std::cout << "\nPASS: " << checks << " checks completed.\n";
#undef CHECK
    return 0;
}
