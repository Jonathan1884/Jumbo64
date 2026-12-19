# Cartridge and game pak

Load and identify N64 cartridge images, including `.z64`, `.n64`, and `.v64` byte orders, and expose a normalized ROM view to the core. Model cartridge save hardware here (EEPROM, SRAM, FlashRAM). Save data remains associated with the cartridge image or configured save path; it is distinct from `extra/gamepak/`.
