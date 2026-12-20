[Design index](../DESIGN.md)

# 11. Localization

* The app calls `setlocale(LC_ALL, "")` and resolves watch UI text through `l10n(StringId)` in
  `src/c/services/l10n.c`. Only a single English string table is implemented; the SDK Locale
  Framework and other locales are not.
* Date/time formatting uses `strftime()` and the watch's 12/24-hour preference.
* Numeric values use a manual formatter and a decimal point. No locale-specific number formatting
  is implemented.
* Object type labels ("Globular cluster", "Dwarf planet", …) are watch strings in the `l10n`
  table, one per type code (`STR_TYPE_*`, `l10n_object_type()`), not catalog data. A catalog
  stores only the code, and the common name stays blank if there is none.
* Catalog names and Clay settings/help text are English data/content; locale-specific catalog
  strings and settings translations remain future work.
