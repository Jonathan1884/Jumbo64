# Reality Signal Processor (RSP)

The Signal Processor is exposed through the SP register block and contains:
- 4 KiB DMEM and 4 KiB IMEM, mapped at `0x04000000` and `0x04001000`.
- SP DMA address/length registers and synchronous RDRAM transfers.
- SP_STATUS halt/broke/interrupt/single-step/signal command handling.
- SP semaphore acquire/release behavior.
- SP_PC at `0x04080000`.
- A 32-bit scalar RSP interpreter with branch delay slots, integer arithmetic, branches, DMEM loads/stores, COP0 transfers and BREAK.
- A 32-register vector file, 48-bit accumulator lanes, MFC2/MTC2/CFC2/CTC2 transfers, vector arithmetic/multiply/accumulate, VLT/VEQ/VNE/VGE, VCH/VCL/VCR/VMRG, all documented vector load/store formats, VSAR, VMOV and VNOP.
- Bit-exact integer-generated reciprocal and reciprocal-square-root lookup tables, including VRCP/VRCPL/VRCPH and VRSQ/VRSQL/VRSQH high/low input staging.
- MPEG DCT/inverse-quantization operations VRNDP, VRNDN, VMULQ and VMACQ.
- Deterministic instruction-cycle accounting following the documented RSP hazard rules: scalar loads/COP reads take three cycles to become available, vector destinations take four cycles, dependent uses stall, load-to-store conflicts insert a bubble, and taken branches insert a delay-slot bubble. RSP cycles advance the motherboard scheduler at three master ticks per RSP cycle.

The interpreter is still not a fully cycle-accurate five-stage, dual-issue RSP model. Its scoreboard models the principal scalar/vector/divider dependencies, but exact stage-by-stage forwarding, simultaneous scalar/vector issue, DMA arbitration, task scheduling and some implementation-specific hazard cases remain outstanding. Unsupported instructions halt the RSP and set BROKE rather than silently pretending to execute them.
