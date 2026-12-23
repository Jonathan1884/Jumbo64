# VR4300 CPU

The N64's NEC VR4300 is a MIPS III-compatible 64-bit processor. Jumbo64 uses a portable instruction interpreter with separate CP0/TLB and cache components.

## Implemented foundations

- 64-bit general-purpose registers, HI/LO, and 64-bit program-counter state.
- CP0 register access through MFC0/MTC0 and DMFC0/DMTC0.
- CP0 Index, Random, EntryLo0/1, Context, XContext, PageMask, Wired, BadVAddr, Count, EntryHi, Compare, Status, Cause, EPC, PRId, Config, LLAddr, TagLo, reserved TagHi/PErr/CacheErr readback, and ErrorEPC state. Count advances at half the CPU clock from shared master-clock events; Random advances at the full CPU clock. Config.BE selects native instruction/data byte order and Status.RE reverses user-mode data endianness. Config exposes the VR4300 reset value and writable EP/BE/CU/K0 fields, including K0=2 uncached KSEG0 behavior.
- 32-entry TLB with 4 KiB paired pages, ASID/global matching, valid/dirty checks, TLBP/TLBR/TLBWI/TLBWR, 64-bit Context/XContext page-table fields and TLB/XTLB refill/fault classification.
- Canonical sign-extended 32-bit compatibility segments plus the 1-TiB MIPS64 user/supervisor/kernel region-00 and region-01 spaces, kernel-only xkphys and xkseg. UX, SX and KX independently select 64-bit addressing for the active privilege mode. Extended segments retain the full 64-bit VPN for TLB lookup; Context and XContext carry their 64-bit PTEBase fields. xkphys uses CCA[61:59], requires reserved bits[58:32] to be zero, and maps PA[31:0]; xkseg stops at 0xC00000FF7FFFFFFF. The N64 physical bus is 32-bit.
- Exception state capture (Cause, EPC, BadVAddr, Context, EntryHi), BEV/KX-dependent exception vectors, ERET, delay-slot indication, and CP0 Count/Compare timer interrupt pending. Exceptions redirect to the architectural handler vector without halting the CPU; exception state remains inspectable while subsequent steps execute the handler.
- Separate cache implementation in `cpu_cache.hpp/.cpp`: 16 KiB instruction cache with 32-byte direct-mapped lines and 8 KiB data cache with 16-byte direct-mapped lines, write-back/write-allocate D-cache, dirty-line eviction, hit/index writeback-invalidate operations, I-cache invalidation/fill operations, Index_Load_Tag/Index_Store_Tag for both primary caches, VR4300 TagLo state encoding, and CP0 Status cache-isolation selection (IsC/SwC).
- COP2 opcodes and COP2 load/store forms report Coprocessor Unusable with the correct Cause.CE field; user-mode CP0 access is gated by Status.CU0.
- 64-bit DMULT/DMULTU and DDIV/DDIVU with 128-bit HI:LO products and signed/unsigned quotient/remainder behavior.
- Existing 32-bit MULT/MULTU/DIV/DIVU and 64-bit DADD/DSUB/DADDI families.
- LL/SC and LLD/SCD with a CPU-local physical-address reservation, reservation-granule invalidation on CPU stores and writes from external bus masters (including SP DMA), exception/reset clearing, and CP0 LLAddr reporting.
- Register and immediate trap instructions (TGE/TGEU/TLT/TLTU/TEQ/TNE and TGEI/TGEIU/TLTI/TLTIU/TEQI/TNEI).
- Endian-aware LWL/LWR/LDL/LDR and SWL/SWR/SDL/SDR merge operations. Faulting loads preserve the destination register; partial stores use the normal translation/cache/store path and invalidate overlapping LL reservations.
- Separate call-stack tracking, instruction disassembly, basic-block metadata/invalidation, and host backend selection for x86-64, ARM32, ARM64, PowerPC64LE and RISC-V64.

## Important limitations

This is a functional foundation, not cycle-accurate R4300 hardware yet. The TLB currently models 32 entries and variable page masks, but needs further validation against R4300 edge cases and test ROMs. The cache model now includes functional dirty D-cache writeback, IsC/SwC data-array isolation, and primary cache tag load/store operations. Cache timing penalties and some physical-index subtleties still need validation. Unsupported or undefined VR4300 CACHE operation combinations are not emulated. SYNC is currently a no-op because the interpreter and bus are single-threaded; PREF is treated as an ignorable implementation-dependent hint until cache-prefetch timing is modeled. Interrupt timing, nested exception edge cases, and handler behavior still need dedicated testing. The virtual-address model covers the VR4300's 32-bit compatibility and 64-bit UX/SX/KX regions, including XTLB refill state. Extended-address, byte-order and timing behavior still require validation against hardware test ROMs; the physical bus is intentionally limited to the N64's 32-bit address map.

COP1 now covers the VR4300 FPU register formats (16 paired FPRs with FR=0, 32 independent FPRs with FR=1), FCR0 (implementation ID 0x0B00) and FCR31 (FS bit 24, condition bit 23), data transfers, LWC1/LDC1/SWC1/SDC1, BC1 branches, S/D arithmetic, comparisons, CVT.S/D/W/L, ROUND/TRUNC/CEIL/FLOOR.W/L, and all four rounding modes. FCR31 Cause is replaced by each arithmetic/conversion/compare operation while IEEE Flag bits remain sticky; enabled exceptions suppress destination writes and enter CP0 FPE, including correct branch-delay EPC/BD state. CTC1 can itself trigger a pending enabled FPE. The implementation models VR4300 unimplemented-operation causes for unsupported formats, quiet-NaN and denormal operands, integer-conversion overflow, and FS-controlled denormal-result flushing. Host floating-point operations are compiled with strict floating-point options. Remaining accuracy work includes exact VR4300 NaN payload/quieting rules, further denormal/rounding edge cases, precise pipeline hazards, and cycle timing; host fenv behavior still needs validation on each supported compiler/architecture.

The remaining work includes finer LL/SC reservation granule and cache-coherency validation, cycle-accurate bus/cache timing, and additional implementation-specific CPU details. Memory-map region lookup now uses binary search over sorted mappings, and unmapped physical-bus reads return the matching byte lane from the open-bus latch. The debugger disassembler now covers the implemented integer, CP0, COP1, branch, and memory instruction families. The architecture-specific recompiler files are currently backend descriptors only; native code generation is disabled and the interpreter remains the sole execution engine. The code-cache component currently stores/invalidate basic-block metadata rather than generated host code. The CPU is not yet sufficient to boot commercial N64 software.

## Reality Coprocessor (RCP)

The RCP implementation is being brought up as separate hardware blocks rather than a monolithic device. The first block is the MIPS Interface (MI), mapped at physical `0x04300000`:

- MI_MODE, MI_VERSION, MI_INTR and MI_INTR_MASK register window.
- Six interrupt sources: SP, SI, AI, VI, PI and DP.
- Write-one command semantics for setting and clearing individual interrupt masks.
- Masked pending interrupts are aggregated onto VR4300 Cause.IP2.
- Reset clears pending sources and masks.

The MI register window and interrupt path are connected to the N64 motherboard and CPU. MI_MODE INIT/EBUS/RDRAM set/clear commands and DP interrupt acknowledge are implemented. The Signal Processor maps 8 KiB of local DMEM/IMEM, SP DMA registers, SP_STATUS command handling, the SP_PC register, and the RSP scalar core. RSP scalar execution includes integer, branch/link, load/store, COP0 transfer and BREAK instructions, plus MFC2/MTC2/CFC2/CTC2. The vector unit includes arithmetic, multiply/accumulate, VRNDP/VRNDN, VMULQ/VMACQ, reciprocal and reciprocal-square-root lookup pairs, comparisons/clipping, bitwise operations, VABS, VMOV/VNOP, VSAR and the documented vector memory formats (LBV/LSV/LLV/LDV, LQV/LRV, packed, wrapped and transpose transfers). The interpreter models scalar load-use, vector destination, accumulator, flag, divider, load/store and taken-branch hazards, and advances RSP cycles on the motherboard scheduler. It is not yet a full five-stage dual-issue pipeline; exact forwarding and all corner-case timing remain open. SP and SI DMA are synchronous and do not model arbitration.

The Serial Interface is mapped at 0x04800000 and transfers 64-byte blocks between RDRAM and PIF RAM, reporting completion through MI SI. PIF command parsing and controller/pak protocols are not implemented yet. The RDP is mapped at 0x04100000 and supports its FIFO, syncs, color-image/scissor/fill-color state and basic RGBA16/RGBA32 fill rectangles. It correctly preserves incomplete FIFO packets and consumes triangle/texture-rectangle packet lengths, but triangle rasterization, TMEM/textures, combiner/blender, depth/coverage, and VI output remain outstanding.

## Next CPU milestones

1. Validate CP0/TLB behavior against external VR4300 test ROMs, including unusual page masks, ASIDs, invalid/modified faults and exception delay slots.
2. Refine cache tag-array operations, physical indexing, cache error states and timing.
3. Validate COP1/FPU arithmetic and exception edge cases on hardware test ROMs; complete precise LL/SC interaction with DMA and interrupt timing.
4. Implement and validate native code emitters for each supported host architecture; connect the code cache to translated basic blocks.
5. Integrate the CPU with the boot ROM, RCP and peripherals, then test commercial software.
