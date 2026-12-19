# VR4300 CPU

The N64's NEC VR4300 is a MIPS III-compatible 64-bit processor. Jumbo64 uses a portable instruction interpreter with separate CP0/TLB and cache components.

## Implemented foundations

- 64-bit general-purpose registers, HI/LO, and 64-bit program-counter state.
- CP0 register access through MFC0/MTC0 and DMFC0/DMTC0.
- CP0 Index, Random, EntryLo0/1, Context, PageMask, Wired, BadVAddr, Count, EntryHi, Compare, Status, Cause, EPC, PRId and ErrorEPC state.
- 32-entry TLB with 4 KiB paired pages, ASID/global matching, valid/dirty checks, TLBP/TLBR/TLBWI/TLBWR and TLB refill/fault classification.
- 32-bit compatibility virtual segments, including cached direct-mapped KSEG0, uncached KSEG1, and TLB-translated kuseg/ksseg/kseg3 regions. Virtual addresses are held in 64-bit registers; physical bus addresses are 32-bit.
- Basic exception state capture (Cause, EPC, BadVAddr, Context, EntryHi), BEV-dependent exception vectors, ERET, delay-slot indication, and CP0 Count/Compare timer interrupt pending.
- Separate cache implementation in `cpu_cache.hpp/.cpp`: 16 KiB instruction cache and 8 KiB data cache, 16-byte direct-mapped lines, write-back/write-allocate D-cache, dirty-line eviction, hit/index writeback-invalidate operations, I-cache invalidation/fill operations, and CP0 Status cache-isolation selection (IsC/SwC).
- 64-bit DMULT/DMULTU and DDIV/DDIVU with 128-bit HI:LO products and signed/unsigned quotient/remainder behavior.
- Existing 32-bit MULT/MULTU/DIV/DIVU and 64-bit DADD/DSUB/DADDI families.

## Important limitations

This is a functional foundation, not cycle-accurate R4300 hardware yet. The TLB currently models 32 entries and variable page masks, but needs further validation against R4300 edge cases and test ROMs. The cache model now includes functional dirty D-cache writeback and IsC/SwC data-array isolation. It is still not cycle-accurate and does not yet reproduce every R4300 cache tag state, cache error behavior, physical-index subtleties, or cache timing penalties. Some CACHE tag-array operations are intentionally simplified. CP0 exception entry records architectural state and vectors, but interrupt timing, nested exception edge cases, and full handler execution semantics still need dedicated testing. The current virtual-address model focuses on the R4300's 32-bit compatibility segments, not a general-purpose 64-bit MIPS address-space implementation.

The COP1/FPU, LL/SC reservation behavior, full interrupt controller integration, bus/cache timing, and many implementation-specific CPU details remain outstanding. The CPU is not yet sufficient to boot commercial N64 software.

## Next CPU milestones

1. Validate CP0/TLB behavior against external VR4300 test ROMs, including unusual page masks, ASIDs, invalid/modified faults and exception delay slots.
2. Refine cache tag-array operations, physical indexing, cache error states and timing.
3. Add LL/SC, the COP1/FPU, and complete exception/interrupt behavior.
4. Integrate the CPU with the boot ROM, RCP and peripherals, then test commercial software.
