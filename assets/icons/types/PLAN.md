# Object type icons (issue #5): design and implementation plan

Status: designs and layout prototyped on the emery, flint and gabbro emulators; nothing is wired
into the app yet. Remove this file when the feature lands (its content moves to `docs/design/`).

## Icons

25 icons: the 16 catalog types, satellite, the Sun and the seven planets. The Sun and planets are
chosen by body, not by type; the generic planet (banded disc) is for any other planet.
Black outline, white fill, and only the angles the Pebble style guide allows. Sizes: 25 px (2 px stroke; emery,
gabbro), 18 px (own drawing, 2 px stroke, 1 px for constellation lines; 64 KB platforms) and
50 px (3 px stroke; emery banner). Files are `<type>_<size>.svg`; renders are `preview_*.png`.
`preview_gabbro.png` predates the planet icons. `prototype.patch` is the throwaway prototype of `src/c` (reference only; it includes test hooks).

- A star is a four-point diffraction-spike star. A five-point star would read as "favorite".
- Double and multiple add one or two companions; variable is half filled.
- Globular cluster and planetary nebula follow star-atlas chart symbols.
- Only Saturn has large tilted rings; Uranus has a steep ring. Planet detail touches the rim:
  isolated spots above a line read as a face.
- Constellation is Cassiopeia's W, asterism the Big Dipper, "other" an eyepiece view.

## Decisions

1. PDC, not bitmap: one resource serves normal and inverted themes by recoloring, as the status
   icons do. 18 px + 25 px total about 7 KB; the largest is about 300 B.
2. Main screen: icon before the label, 4 px gap, centered on the capitals. Icon and text are
   centered as one group on round screens.
3. Label that does not fit, emery and gabbro: first drop the stand-in type words (`M2: Globular cluster` becomes
   `M2`), then step the font down once, then ellipsis. The 64 KB platforms only use the
   ellipsis: the banner has already shown the full text.
4. Banner, emery: 50 px icon above the ID, type words below the name. Positions are fixed so that
   nothing moves while stepping through a catalog: offset +4 px from the prototype's base rows when
   there is a name line (+8 px, as in the previews, leaves M15's three text lines tight above the
   preview row), and +36 px for an ID alone (Sun, planets), which looks top-heavy otherwise.
   Rejected: centering per object, and the icon beside the ID when it fits; both make the banner
   move between objects.
5. Banner, other platforms: the main-screen icon beside the type words above the ID, or alone when
   there are none. Rows stay fixed.
6. The icon shows even where the catalog hides the type words.

Labels cut with an ellipsis, of 531 built-in objects (default label mode):

| Platform | Today | Icon, no other change | Icon with decision 3 |
|---|---:|---:|---:|
| emery | 99 | 174 | 91 |
| gabbro | 105 | 187 | 102 |
| flint | 224 | 328 | 328 (rule not used) |

Flint free heap at load:

| Build | Before | Prototype |
|---|---:|---:|
| release (gate 3,168 B) | 6,941 B | 6,389 B |
| debug | 2,119 B | 1,583 B |

**Watch flint's debug build.** Startup allocates about 1,120 B, which leaves about 460 B for icons
(up to 225 B each at 18 px). Icons draw, but an earlier prototype with 1,191 B free silently drew
none. Target: at least 2,000 B free at load in flint debug, by tightening the layout
code and trimming debug-only code or text; log an error when an icon fails to load.

## Drawing rules and open points

- Draw 2 px dots as a 1 px stroked, filled square on pixel centers; a zero-length stroke is gray on
  the antialiased platforms. Unstroked fills lose edge pixels: stroke every solid shape.

## Steps

1. `tools/build_type_icons.py`: SVG to PDC with a lint for angles, pixel grid, bounds and stroke
   width; host test in `test/tools`. Commit PDCs to `resources/icons/types/`.
2. `package.json`: register per platform, in icon order: type codes 0-16, Sun, Mercury
   to Neptune (no Earth). Add a
   compile-time check of that order.
3. `ScreenState`: a type-icon index and the short label. `main_window.c`: two icon slots loaded in
   `update_icons` (not while drawing), freed on unload, recolored with the theme.
4. Label and banner layout per decisions 2-5. The banner icon is loaded with the other icons, not
   while drawing as in the prototype. Drop the prototype's unused beside-the-ID code.
5. Docs: `09-user-interface.md`, `12_02-memory.md` (heap, resources, stack), README, screenshots.
6. Verify: focused emulator groups, stack depth of the draw path, all six platforms (chalk,
   basalt and diorite are not yet checked), debug and release on flint, inverted theme, slides between types, then CI sanity.
