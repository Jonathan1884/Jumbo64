# Nintendo 64DD expansion

The 64DD is modelled as an expansion-port device, separate from the N64
motherboard. The initial device skeleton owns its own 4 MiB expansion-RAM
storage; it does not enlarge or replace the motherboard's native 4 MiB RDRAM.

The expansion window is mapped immediately after native RDRAM:

- `0x00000000–0x003FFFFF`: motherboard RDRAM (4 MiB)
- `0x00400000–0x007FFFFF`: 64DD expansion RAM (4 MiB, when attached)

This is the initial memory-routing model, not a claim that the complete 64DD
ASIC register map, DMA engine, IPL, disk controller, or disk format is
implemented. Those devices will be added here as individual C++ source files,
rather than one directory per small component.

The 64DD expansion must be explicitly enabled in `EmulatorConfig`. With it
disabled, the expansion window remains unmapped.
