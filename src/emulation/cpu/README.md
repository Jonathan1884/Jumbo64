# VR4300 CPU

The N64's NEC VR4300 is a MIPS III-compatible 64-bit processor. The first implementation stage is a portable instruction interpreter attached to the N64 system bus.

## Implemented initial subset

- 32-bit integer shifts and variable shifts: SLL/SRL/SRA and SLLV/SRLV/SRAV.
- Register jumps: JR and JALR; conditional moves MOVZ/MOVN; SYNC.
- Integer arithmetic and logic: ADD/ADDU, SUB/SUBU, AND/OR/XOR/NOR, SLT/SLTU; MULT/MULTU, DIV/DIVU and HI/LO transfers.
- 64-bit arithmetic subset: DADD/DADDU, DSUB/DSUBU, DADDI/DADDIU, variable and immediate 64-bit shifts.
- Immediate operations: ADDI/ADDIU, SLTI/SLTIU, ANDI/ORI/XORI/LUI.
- Control flow: J/JAL, BEQ/BNE/BLEZ/BGTZ, BEQL/BNEL and REGIMM BLTZ/BGEZ link/likely variants, including delay slots and annulment.
- Integer memory operations: LB/LBU, LH/LHU, LW/LWU, LD, SB/SH/SW/SD and big-endian LWL/LWR/LDL/LDR/SWL/SWR/SDL/SDR merge operations.
- Direct KSEG0/KSEG1 address mapping to physical memory.
- CACHE and PREF hints are decoded without architectural register effects; unsupported instructions, arithmetic overflow, and misaligned aligned-access operations stop with diagnostic state.

This remains an incomplete VR4300 implementation, not a complete CPU. The integer decoder is being expanded in stages. COP0, TLB/address translation, exception vectors and interrupt entry, LL/SC reservation semantics, the floating-point COP1/FPU, cache behavior, and complete cycle timing remain outstanding. The current 32-bit virtual-PC model also needs to be widened before the processor can faithfully represent the complete 64-bit MIPS III address space. It is not yet sufficient to boot commercial N64 software.

## Next CPU milestones

1. Complete the integer instruction set, including REGIMM branches, multiply/divide, HI/LO transfer, unaligned loads/stores, and full MIPS III 64-bit operations.
2. Add CP0 registers, exception/interrupt entry, and delay-slot exception semantics.
3. Implement the R4300 TLB and virtual address translation.
4. Add cache and bus timing behavior, then the floating-point unit and COP1.
5. Add instruction-level tests and CPU test ROMs before integrating the boot ROM path.
