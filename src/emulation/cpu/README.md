# VR4300 CPU

The N64's NEC VR4300 is a MIPS III-compatible 64-bit processor. The first implementation stage is a portable instruction interpreter attached to the N64 system bus.

## Implemented initial subset

- 32-bit integer shifts and variable shifts: SLL/SRL/SRA and SLLV/SRLV/SRAV.
- Register jumps: JR and JALR.
- Integer arithmetic and logic: ADD/ADDU, SUB/SUBU, AND/OR/XOR/NOR, SLT/SLTU.
- 64-bit arithmetic subset: DADDU/DSUBU, DADDIU, DSLL/DSRL/DSRA and 32-bit shift variants.
- Immediate operations: ADDI/ADDIU, SLTI/SLTIU, ANDI/ORI/XORI/LUI.
- Control flow: J/JAL, BEQ/BNE/BLEZ/BGTZ and BEQL/BNEL, including ordinary delay-slot execution and branch-likely annulment.
- Aligned integer memory operations: LB/LBU, LH/LHU, LW/LWU, LD, SB/SH/SW/SD.
- Direct KSEG0/KSEG1 address mapping to physical memory.
- Basic stop-and-report handling for unsupported instructions, arithmetic overflow, and misaligned data accesses.

This is deliberately incomplete and is not yet sufficient to boot commercial N64 software.

## Next CPU milestones

1. Complete the integer instruction set, including REGIMM branches, multiply/divide, HI/LO transfer, unaligned loads/stores, and full MIPS III 64-bit operations.
2. Add CP0 registers, exception/interrupt entry, and delay-slot exception semantics.
3. Implement the R4300 TLB and virtual address translation.
4. Add cache and bus timing behavior, then the floating-point unit and COP1.
5. Add instruction-level tests and CPU test ROMs before integrating the boot ROM path.
