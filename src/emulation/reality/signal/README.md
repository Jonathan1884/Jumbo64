# Reality Signal Processor (RSP)

The Signal Processor is exposed through the SP register block and contains:
- 4 KiB DMEM and 4 KiB IMEM, mapped at `0x04000000` and `0x04001000`.
- SP DMA address/length registers and synchronous RDRAM transfers.
- SP_STATUS halt/broke/interrupt/single-step/signal command handling.
- SP semaphore acquire/release behavior.
- SP_PC at `0x04080000`.
- A 32-bit scalar RSP interpreter with branch delay slots, integer arithmetic, branches, DMEM loads/stores, COP0 transfers and BREAK.
- A 32-register vector file, accumulator lanes, MFC2/MTC2/CFC2/CTC2 transfers, and an initial COP2 subset: VADD, VSUB, VADDC, VSUBC, VAND, VNAND, VOR, VNOR, VXOR and VNXOR.

This is an early functional foundation, not a complete RSP. Vector comparisons, multiply/accumulate, reciprocal/rsqrt, vector load/store formats, complete VCC/VCE semantics, exact accumulator behavior, task scheduling and cycle-accurate DMA/arbitration remain future work. Unsupported instructions currently halt the RSP and set BROKE rather than silently pretending to execute them.
