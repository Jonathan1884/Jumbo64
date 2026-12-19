# Save states

Store serialized full-console snapshots here when portable mode is enabled. Use numbered filenames `001.dat` through `999.dat` for the available slots. A state must capture every device and scheduler state needed to resume deterministically, not just CPU registers or RAM. Write to a temporary file and rename on success so an interrupted save cannot corrupt an existing slot.
