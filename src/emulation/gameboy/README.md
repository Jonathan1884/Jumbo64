# Wide-Boy 64 support (planned)

Jumbo64 will eventually support the Nintendo 64 Wide-Boy 64 development accessory family.

The planned hardware profiles are:

- **Wide-Boy 64 CGB**: Game Boy and Game Boy Color software.
- **Wide-Boy 64 AGB**: Game Boy Advance hardware, including backward compatibility with Game Boy and Game Boy Color software.

This is distinct from the consumer Transfer Pak. Wide-Boy 64 hardware was a developer/press accessory that hosted Game Boy-family hardware in an N64 cartridge form factor and used the N64 for video/audio output and controls.

## Planned emulator architecture

The Game Boy subsystem should remain separate from the VR4300 CPU and N64 RCP:

- A GB/GBC SM83-based handheld system core.
- A GBA ARM7TDMI-based system core for the AGB profile.
- Cartridge loading and mapper/save hardware for each supported handheld family.
- A Wide-Boy 64 cartridge/device interface that connects the handheld subsystem to the N64.
- N64-side video output, audio routing, controller mapping, and model-specific behavior.

The GBA architecture is substantially different from the GB/GBC architecture. Avoid forcing all three handheld generations into one CPU or memory implementation.

The application artwork gbb.png, gbc.png, and gba.png is registered in the Qt resource collection for future library/device UI. These images are presentation assets only; no Game Boy execution is implemented yet.

## Implementation order

1. Finish the N64 VR4300 CPU, memory map, and boot path.
2. Establish cartridge and device interfaces on the N64 side.
3. Implement and test GB/GBC hardware independently.
4. Add the Wide-Boy 64 CGB interface.
5. Implement the GBA core independently and add the Wide-Boy 64 AGB profile.
6. Add integration tests for N64/handheld communication, audio, video, and input.
