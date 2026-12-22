# Object type icons (issue #5): design and implementation plan

Status: designs and layout prototyped on the emery, flint and gabbro emulators; nothing is wired
into the app yet. Remove this file when the feature lands (its content moves to `docs/design/`).

## Icons

18 icons: the 16 catalog types, satellite, and a Sun variant of "star" (Solar System only).
Black outline, white fill, and only the angles the Pebble style guide allows. Sizes: 25 px (2 px stroke; emery,
gabbro), 18 px (own drawing, 2 px stroke, 1 px for constellation lines; 64 KB platforms) and
50 px (3 px stroke; emery banner). Files are `<type>_<size>.svg`; renders are `preview_*.png`.

- A star is a four-point diffraction-spike star. A five-point star would read as "favorite".
- Double and multiple add one or two companions; variable is half filled.
- Globular cluster and planetary nebula follow star-atlas chart symbols.
- Constellation is Cassiopeia's W, asterism the Big Dipper, "other" an eyepiece view.

## Decisions

1. PDC, not bitmap: one resource serves normal and inverted themes by recoloring, as the status
   icons do. 18 px + 25 px total 5.3 KB; the largest is 268 B.
2. Main screen: icon before the label, 4 px gap, centered on the capitals. Icon and text are
   centered as one group on round screens.
3. Label that does not fit: first drop the stand-in type words (`M2: Globular cluster` becomes
   `M2`), then step the font down once, then ellipsis.
4. Banner, emery: 50 px icon above the ID; the type words move below the name.
5. Banner, other platforms: the main-screen icon beside the type words, or alone when there are
   none. No room for 50 px.
6. The icon shows even where the catalog hides the type words.

Labels cut with an ellipsis, of 531 built-in objects (default label mode):

| Platform | Today | Icon, no other change | Icon with decision 3 |
|---|---:|---:|---:|
| emery | 99 | 174 | 91 |
| gabbro | 105 | 187 | 102 |
| flint | 224 | 328 | 167 |

Flint release free heap at load: 6,941 B before, 6,285 B in the prototype (gate 3,168 B). Up to
two icons are also loaded at run time (current and outgoing screen); measure this.

## Known defects to fix

- 2 px dots are zero-length strokes. They are solid on flint but gray on the antialiased 25 px
  icons. Try a 1 px stroked, filled square on pixel centers.
- Unstroked fills lose edge pixels in the firmware renderer: stroke every solid shape.

## Steps

1. `tools/build_type_icons.py`: SVG to PDC with a lint for angles, pixel grid, bounds and stroke
   width; host test in `test/tools`. Commit PDCs to `resources/icons/types/`.
2. `package.json`: register per platform, in type-code order so ID = first ID + type. Add a
   compile-time check of that order.
3. `ScreenState`: a type-icon index and the short label. `main_window.c`: two icon slots loaded in
   `update_icons` (not while drawing), freed on unload, recolored with the theme.
4. Label and banner layout per decisions 2-5.
5. Docs: `09-user-interface.md`, `12_02-memory.md` (heap, resources, stack), README, screenshots.
6. Verify: focused emulator groups, stack depth of the draw path, all six platforms (chalk,
   basalt and diorite are not yet checked), inverted theme, slides between types, then CI sanity.
