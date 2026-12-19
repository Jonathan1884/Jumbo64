# Localization

Jumbo64 will use **source-text matching**, not manually assigned numeric IDs.

Each language catalog is a UTF-8 JSON dictionary whose keys are the exact original English UI strings and whose values are their translations. For example:

```json
{
  "language": "es",
  "strings": {
    "Open": "Abrir",
    "Close": "Cerrar",
    "No games loaded": "No hay juegos cargados",
    "Choose Game Directory...": "Elegir directorio de juegos..."
  }
}
```

At runtime, the localization layer looks up the complete English source string and returns the translated string when an exact entry exists. If there is no entry, it returns the original English text unchanged. Matching is case-sensitive and does not replace arbitrary substrings.

## Matching rules

- Use the full source string as the dictionary key. Do not allocate IDs or hash English phrases into opaque identifiers.
- Preserve Qt formatting placeholders such as `%1`, `%2`, and `%n`, as well as accelerator markers (`&File`) and rich-text markup.
- Do not translate runtime data such as ROM filenames, user paths, game titles, error details, or user-entered text by default.
- Keep plural forms explicit; a future catalog format can add plural categories without changing the source-string lookup principle.
- When the same English phrase genuinely needs different translations in different UI contexts, allow an optional context-specific override. The ordinary exact-string dictionary remains the default.
- Missing translations always fall back to the original English source text.

Catalogs should remain human-editable and separate from generated/runtime data. The application can load the selected language catalog at startup and refresh visible widgets when the language changes.

## Example with context overrides

```json
{
  "language": "fr",
  "strings": {
    "Open": "Ouvrir"
  },
  "contexts": {
    "FileMenu": {
      "Open": "Ouvrir un fichier"
    }
  }
}
```

Context overrides are optional and should be used sparingly, only where the same source phrase has a different meaning. They are not IDs.
