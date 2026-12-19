# Localization

Assign every translatable string a stable unsigned 64-bit numeric ID. Never reuse an ID for a different meaning.

Keep a human-editable source catalog for translators, validate unique numeric IDs, then compile catalogs into compact UTF-8 binary packs (for example, `eng.loc` and `rus.loc`). A pack should include a magic value, format version, entry count, and ID/offset/length index followed by UTF-8 strings. At runtime load the selected pack into a lookup table; changing language replaces the active catalog and refreshes visible UI text.

Use explicitly assigned IDs, not hashes of English strings. Keep source catalogs separate from reproducible generated packs.
