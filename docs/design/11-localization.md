[Design index](../DESIGN.md)

# 11. Localization

* The app calls `setlocale(LC_ALL, "")` and resolves watch UI text through `l10n(StringId)` in
  `src/c/services/l10n.c`. There is a single English string table; the SDK Locale Framework and
  other locales are not implemented.
* Date/time formatting uses `strftime()` and the watch's 12/24-hour preference.
* Numeric values use a manual formatter and a decimal point, with no locale-specific formatting.
* Object type labels ("Globular cluster", "Dwarf planet", …) are watch strings in the `l10n`
  table, one per type code (`STR_TYPE_*`, `l10n_object_type()`), not catalog data. A catalog
  stores only the code; the common name is blank if there is none.
* Catalog names and Clay settings and help text are English only (§15).
