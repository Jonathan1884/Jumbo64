# Cartridge and Reality Display Processor progress

## Cartridge execution foundation

`Cartridge` accepts canonical big-endian `.z64` images and normalizes `.v64` (16-bit byte swap) and `.n64` (32-bit byte reverse) images. The normalized ROM is visible read-only through the physical cartridge window at `0x10000000` (up to 64 MiB). Header title, country code and CRC fields are exposed for diagnostics.

`N64::boot_cartridge_hle()` is intentionally an experimental shortcut, not a real console boot sequence. It skips the PIF ROM, CIC challenge/response and IPL3, copies the second-stage boot image at cartridge offset `0x1000` to RDRAM `0x400`, and starts the VR4300 at `0x80000400`. This is useful for early CPU bring-up and instruction tracing, but retail boot code may fail because the PIF/CIC-provided register state, PI behavior, memory initialization and other hardware are not yet reproduced.

The Test ROMs dialog uses this HLE entry and runs a bounded CPU instruction budget. It reports the final PC and CPU exception/halt state. It does not yet present a rendered game window.

## RDP foundation

The first `DisplayProcessor` implementation is mapped at `0x04100000` and supports a synchronous command FIFO sourced from RDRAM or RSP DMEM/XBUS. Triangle packet lengths and the two-word texture-rectangle packet lengths are decoded so subsequent commands remain aligned. The FIFO also honors the exclusive END boundary and leaves incomplete packets queued until the full packet is available. Implemented commands:

- NoOp, PipeSync, LoadSync, TileSync, FullSync
- SetColorImage
- SetScissor
- SetFillColor
- FillRectangle for RGBA16 and RGBA32 framebuffers

FullSync asserts the MI DP interrupt. Triangle commands are length-decoded and consumed safely, but are not rasterized yet. Texture rectangles, texture/TMEM loads, combiner/blender, depth, coverage, dithering, and cycle-accurate pipeline timing are not implemented. The VI scanout and frontend framebuffer presentation are also still pending.

## Next hardware milestones

1. PIF/CIC boot path and PI cartridge DMA/registers.
2. VI registers, timing, interrupt generation, and framebuffer scanout.
3. RDP triangle edge setup and rasterization, followed by texture/TMEM and combiner/blender state.
4. RSP task scheduling, cycle/load-delay modeling, remaining vector operations, and the microcode-specific details needed by SM64's graphics task.
5. A live game window, input integration and frame pacing.

The current implementation is a bring-up scaffold. It should not be described as SM64-compatible yet.
## Signal Processor and RSP foundation

The Signal Processor is mapped at the SP local-memory, register, and PC windows. It provides 4 KiB DMEM, 4 KiB IMEM, SP DMA, status/semaphore behavior, a scalar RSP interpreter, vector arithmetic/comparison operations, and vector memory operations including LBV/LSV/LLV/LDV, LQV/LRV, packed transfers, LWV/SWV, and LTV/STV. Scalar DMEM word accesses preserve unaligned byte addressing and wrap at the 4 KiB boundary. SP DMA remains synchronous; RSP pipeline hazards, load delays, full opcode coverage, and cycle timing are incomplete.

## Serial Interface (SI) and Peripheral Interface (PIF) bring-up

The SI register block is mapped at `0x04800000`. Its 64-byte DMA engine transfers between RDRAM and the PIF RAM window, tracks busy/error/interrupt status, and routes completion through the MI SI interrupt. Transfers are synchronous and do not yet schedule hardware timing events.

The PIF address window is mapped at `0x1FC00000`. The current `IoInterface` device exposes the writable 64-byte PIF RAM at offset `0x7C0`, resets it with the console, and returns open-bus-style `0xFF` for the unavailable PIF ROM portion. This is only a partial I/O implementation: CIC challenge/response, Joybus command parsing, controller pak/rumble protocols, and authentic IPL boot are not implemented yet.
