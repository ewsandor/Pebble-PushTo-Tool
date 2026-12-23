# PushTo Tool

PushTo Tool is a Pebble watchapp for visual astronomy. It shows the live
altitude and azimuth of a target so a Dobsonian or other manual alt-az telescope
can be aimed with a setting circle and an angle gauge. No motors or encoders are
required. On the watch, look for **PushTo Tool** beside the telescope icon.

**Status:** Initial implementation; hardware validation remains outstanding.
See [limitations](#limitations-and-open-issues) before using it.

## Features

- Live azimuth and elevation in degrees, measured clockwise from true north.
  The precision (0.1° by default, or 0.01°) is configurable. When the estimated
  error is larger than the last digit, it is shown next to AZ or EL, for example
  `AZ (±0.025)`, and the refresh interval follows from it.
- On-watch catalogs: the Sun, Moon, planets and selected minor planets; the 100
  brightest stars; 110 Messier objects; the 110 RASC Finest NGC objects; the 109
  Caldwell objects; and the centers of the 88 IAU constellations. M102 is
  represented by NGC 5866.
- A Favorites catalog, after the other on-watch catalogs: hold Up to add the
  selected object from any catalog (planets included) or remove it. The phone
  keeps the list (up to 100 favorites; 50 on the 64 KB watches), so it survives a
  reinstall; the settings page can sort, remove and add favorites. It works with
  no phone and syncs later. An optional setting applies the filters to it.
- Complete NGC/IC catalog (Pebble Time 2 and Round 2 only, off by default): list
  up to 100 NGC or IC objects in the phone settings, for example
  `NGC 7331, IC 434`, and they appear on the watch as the NGC/IC
  catalog. The phone app holds the whole catalog.
- Custom lists (Pebble Time 2 and Round 2 only): paste or load up to four lists
  of your own in the phone settings, and they appear on the watch as catalogs.
  See [Custom lists](#custom-lists).
- Satellites (Pebble Time 2 and Round 2 only, off by default): when turned on in
  the phone settings, the phone downloads orbital elements for a list of NORAD
  catalog numbers from [CelesTrak](https://celestrak.org) and sends them to the watch.
  This needs the optional Internet permission; only the NORAD catalog numbers are sent.
  The watch holds the elements and shows the live altitude and azimuth, or why
  there is none (elements missing or needing refresh). Deep-space satellites
  (period of 225 minutes or more: geosynchronous, GPS and navigation, Molniya)
  work like the others. The defaults include the geosynchronous weather
  satellites GOES 18 and GOES 19, whose footer says "Geosynchronous" (or "Never
  rises" where they are below the horizon) instead of a pass. For any other
  satellite on the main screen, the footer counts down to its next pass (AOS and
  LOS) and shows the pass's peak elevation on the right ("Peak elevation 67°", or
  "Peak EL 67°" where space is short). The watch vibrates 5 minutes and 1 minute
  before the AOS (short), at the AOS (long), and at the peak of the pass (a
  subtle double pulse), unless Quiet Time is on or "Vibrate for
  passes" is off in the settings.
- Phone GPS at startup and hourly, with manual coordinates as an alternative and
  a persisted last fix. Astronomy calculations run on the watch without phone
  round-trips.
- Configurable object name, local time, next rise or set time, magnitude and
  optional local weather temperature, subject to screen space.
- An icon for the object's type beside its name, and on the selection banner (a
  large one on Pebble Time 2). The Sun and each planet have their own.
- High-contrast display with an invert option, a configurable red backlight on
  supported watches, and elevation and magnitude filters.
- A timed flashlight, warning icons and a selection banner; credits remain in
  the phone settings.
- Short screen transitions when browsing objects and catalogs and when opening or
  closing the banner. They can be turned off in the phone settings.

The app targets Pebble Time 2 (**emery**), Pebble 2 Duo (**flint**) and
Pebble Round 2 (**gabbro**), Pebble Time (**basalt**), Time Round (**chalk**) and
Pebble 2 (**diorite**). Aplite is not supported. Smaller and round displays may
omit secondary fields.

## Controls

| Action | Control |
|---|---|
| Previous / next object | Up / Down |
| Next catalog | Select |
| Add or remove the selected object in Favorites | Hold Up |
| Scroll objects on the object banner | Hold Up / Down |
| Previous catalog on the object banner | Hold Select |
| Dismiss the object banner | Back |
| Refresh GPS and weather subscription on the main screen | Hold Down |
| Toggle timed flashlight on the main screen | Hold Select |

Holding Up or Down moves one object at a time and stops when released. Solar
System positions can take a moment on older watches; the banner then shows `...`
until the next object is ready.

Favorites is a catalog like the others: Select reaches it after the last
built-in catalog, and it can be turned off under **Catalogs**. When empty, it
shows "Hold Up to add objects" ("Hold Up to add" where that does not fit).
Objects in it skip the elevation and magnitude filters; **Apply filters to
Favorites and lists** under **Advanced** turns them back on. Favorites refer to objects of
the built-in catalogs only. The settings page has a **Favorites** section, after
**Catalogs**:

- **Sort by**: order added, catalog or name. The watch gets the list in that
  order.
- The favorites to uncheck and remove.
- **Add from catalog**: pick a catalog, pick an object and tap **Add** to stage
  it. Stage as many as you like, and use **Undo last add** to step back.
  **Save** applies them all, because the settings page can only hand its values
  back when it closes.

See [design §8.9](docs/design/08_09-favorites.md).

Open the app's settings from its gear icon in the Pebble mobile app. The page
uses [Clay](https://github.com/pebble-dev/clay), the SDK's recommended
configuration framework; changes apply when you tap **Save**. The first section,
**Catalogs**, chooses which catalogs Select cycles through (at least one stays
on). RASC Finest NGC, Caldwell and IAU Constellations start off on a new install;
an upgrade keeps the catalogs of earlier releases on (Caldwell stays off until
you turn it on). Coordinate precision and atmospheric refraction are under
**Advanced**, behind the **Show advanced settings** toggle. Settings that depend
on a toggle (filter limits, flashlight duration, manual coordinates) appear only
while it allows them. **Use phone GPS** is on by default; turning it off shows
the manual location fields. The elevation filter is enabled at 0° by default;
disable it to browse objects below the horizon. On watches with a white
backlight, the flashlight is disabled by default. The first visit to a catalog
selects its first matching object; later visits restore the last selection even
if it no longer passes the filters.

## Custom lists

On Pebble Time 2 and Round 2, the settings page has a **Custom lists** section
after **Favorites**. Each list has a name, **Show on watch**, a text box to paste
into (or **Choose file** to load a text or CSV file into it) and a status line.
Tap **Save**; the shown lists follow the built-in catalogs on the watch. Lists
are kept on the phone only. Turning **Show on watch** off removes a list from
the watch and keeps its text; clearing the text deletes it. The next empty list
appears once you use the ones before it.

Write one object per line, either a known object or your own:

```text
# Known objects, by name or ID
Jupiter
M31
C14
NGC 7331
Betelgeuse
# Your own: id,name,ra,dec,mag,type
NGC 869,h Persei Cluster,34.744,57.117,3.7,open_cluster
T CrB,Blaze Star,15h59m30s,+25°55'13",10.0,variable_star
```

- A line with no RA and Dec refers to a known object: anything in the built-in
  catalogs (`M31`, `Messier 31`, `C14`, `Caldwell 14`, `Jupiter`, `Vega`), or
  any NGC or IC number. Case, spaces and leading zeros do not matter. A name
  that several objects share, such as "Spindle Galaxy", is refused: use the ID.
- Your own object needs both RA and Dec (J2000). A decimal RA is in degrees; a
  sexagesimal RA (`5h35m17s`, `5:35:17`, `5 35 17`) is in hours. Dec is in
  degrees, decimal or sexagesimal.
- The columns are those of the [built-in catalogs](#adding-a-catalog). The
  header row is optional (without one the order is `id,name,ra,dec,mag,type`);
  with one, the columns can be in any order and `pm_ra_mas_yr`,
  `pm_dec_mas_yr` and `hide_type` can be added. Separate with commas or tabs.
  `type` is one of `star`, `galaxy`, `open_cluster`, `globular_cluster`,
  `nebula`, `planetary_nebula`, `constellation`, `double_star`, `asterism`,
  `planet`, `dwarf_planet`, `asteroid`, `moon`, `variable_star`,
  `multiple_star` or `other` (the default).
- Bad lines are skipped and reported by line number; the others are used.
- Limits: 4 lists, 250 objects and 16 KB (on the watch) per list, 23 bytes per
  list name.

## Interface mockups

These design renderings show the main screen and the temporary object banner at
the same scale. Live values and text vary with the selected object. They predate
the object type icons.

| | Pebble Time 2 (emery) | Pebble Round 2 (gabbro) |
|---|---|---|
| Main screen | <img src="docs/images/readme/emery_main.png" alt="Emery main screen showing M31 azimuth and elevation" width="200"> | <img src="docs/images/readme/gabbro_main.png" alt="Gabbro main screen showing M31 azimuth and elevation" width="260"> |
| Object banner | <img src="docs/images/readme/emery_banner.png" alt="Emery object banner for M31 Andromeda Galaxy" width="200"> | <img src="docs/images/readme/gabbro_banner.png" alt="Gabbro object banner for M31 Andromeda Galaxy" width="260"> |

More platform and state mockups are in the [design document](docs/design/09-user-interface.md#911-design-mockups).

Native-resolution app store screenshots are workflow artifacts; see
[release screenshots](#release-screenshots).

## Theory of operation

The watchapp uses the watch's system clock and a location from the Pebble mobile
app (or manual coordinates). For the selected object, it calculates an apparent
celestial position and converts it to local azimuth and elevation using sidereal
time and the observer's latitude and longitude. Solar-system positions use
planetary, lunar or orbital models; fixed objects use catalog coordinates
corrected for proper motion, precession, nutation and aberration. Topocentric
parallax is included. Elevation includes atmospheric refraction by default,
using observer elevation and optionally a weather temperature. When enabled, the
display also shows the next rise or set event.

The algorithms are based in part on Jean Meeus, *Astronomical Algorithms*, 2nd
edition. See the [astronomy design](docs/design/07_00-astronomy-algorithms.md)
for models, assumptions and accuracy targets.

**Solar safety:** Never look at the Sun through a telescope or finder without a
properly installed, purpose-made solar filter.

## Data sources

- [NASA/JPL Horizons](https://ssd.jpl.nasa.gov/horizons/) and the
  [Small-Body Database](https://ssd.jpl.nasa.gov/tools/sbdb_lookup.html):
  minor-planet orbital elements and magnitude data.
- IMCCE/Paris Observatory VSOP87 planetary theory, distributed through CDS
  VizieR; lunar and Pluto models as described by Meeus.
- Yale [Bright Star Catalogue](https://heasarc.gsfc.nasa.gov/W3Browse/star-catalog/bsc5p.html)
  via NASA HEASARC, with names from the
  [IAU Catalog of Star Names](https://www.iau.org/public/themes/naming_stars/).
- NASA HEASARC [Messier catalog](https://heasarc.gsfc.nasa.gov/W3Browse/all/messier.html)
  and NGC 2000.0; IAU constellation boundaries digitized in CDS VizieR VI/49.
- [OpenNGC](https://github.com/mattiaverga/OpenNGC) (CC-BY-SA-4.0): the
  complete NGC/IC catalog bundled in the phone app.
- The user's weather provider, through the Pebble mobile app's weather plugin,
  when local weather is enabled.
- [CelesTrak](https://celestrak.org) GP orbital data (US Space Force), downloaded
  by the phone when satellites are turned on. [JPL Horizons](https://ssd.jpl.nasa.gov/horizons/)
  trajectories are the reference for the satellite error model.

Source acknowledgements are in [CREDITS.md](CREDITS.md) and the
[design document](docs/design/13-dependencies-data-sources-and-attribution.md).

## Building and testing

Run `tools/setup_env.sh` once. It installs pebble-tool, the
[Pebble SDK](https://developer.repebble.com/sdk/) and the npm dependencies.
Prerequisites are Python 3, Node.js with npm, a host C compiler, `make` and the
emulator's system libraries (listed below). The checked-in catalog and ephemeris
inputs are packed automatically. `pebble build` installs the Clay package from
npm on first build; it does not download catalog data. From the repository root,
build the app:

```sh
pebble build
```

This builds the **release** flavor by default (errors are still logged). For
the full-logging debug flavor, use:

```sh
pebble build -- --mode=debug
```

Both flavors write `build/Pebble-PushTo-Tool.pbw`. The debug flavor has a
separate app UUID and display name, so it installs alongside the store version.
Rebuild the release flavor before publishing; CI uploads only that package.

To release, update the version in the manifest and lockfile together, without
creating a Git tag:

```sh
npm version 0.1.1 --no-git-tag-version
```

The phone settings About section uses the version from `package.json`.
CI uses Ubuntu 24.04 and the Pebble Tool and SDK versions pinned in
`tools/setup_env.sh` (currently 5.2.0 and 4.44) to limit toolchain drift.
The **Host tests (native C, Python, Node.js)** job (`host-tests`) runs in
parallel with `build`. It compiles the C tests natively and runs the Python and
Node.js unit tests, including tests of the emulator tooling. It runs no watch
acceptance tests and uses no PBW.

PRs, merge queues, pushes to `main`, release tags and (by default) manual
workflow runs build release and debug and run the sanity suite for both modes on
every supported platform. The aggregate **`sanity`** job fails if any build, host
test or sanity matrix entry fails. Workflow files cannot block merges on their
own, so a repository admin makes it a required check once:

1. Open **Settings → Rules → Rulesets** and edit the ruleset targeting `main`.
2. Enable **Require status checks to pass** and add the check **`sanity`** with
   source **GitHub Actions**. Leave the per-platform `sanity-emulator` entries
   unrequired; `sanity` already covers them.
3. Save. Confirm with
   `curl -s https://api.github.com/repos/ewsandor/Pebble-PushTo-Tool/rules/branches/main`,
   which should list a `required_status_checks` rule containing `sanity`.

Manual workflow runs are also a test tool. Their inputs choose the sanity tier
(on or off, modes), comprehensive groups (none by default, a list, or `all`) and
platforms, so a branch can run, for example, only the comprehensive `pointing`
group on emery and flint before a PR. Manual runs never release or publish, and
a narrowed run reports its summary as `sanity (partial)` rather than the required
`sanity` check. `tools/ci_matrix.py` selects the jobs; the `pebble-test` skill
lists the inputs and the `gh api` dispatch command.

Push a matching `vX.Y.Z` tag to release. Once the build succeeds, the workflow
creates a GitHub Release with generated notes and the release PBW, without
waiting for tests, so the release is available before it has passed the release
gate. In addition to the release/debug sanity checks, the comprehensive suite
tests only that release PBW, in a separate job for each supported platform and
test category (`pointing`, `clock`, `navigation`, `weather`, `display` and
`filters`). Each category/watch pair can be rerun independently and uploads its
own uniquely named report artifact. The release gate requires every
comprehensive pair and release/debug sanity to succeed. Only after the host,
sanity and comprehensive checks pass does `store-screenshots` capture
native-resolution PNGs from the same release PBW on every platform. The workflow
then attempts to publish the tested PBW to the Pebble App Store, unless that
version already exists. Configure the GitHub `Pebble Appstore` environment to
allow version tags, set its `APPSTORE_APP_ID` variable to the existing listing
ID, and authorize the repository and workflow for App Store GitHub Actions
publishing. Environment approval rules apply.

If authentication or upload fails, the workflow reports a warning and creates or
updates one issue per version, assigned to @ewsandor for manual publication. The
issue links to the matching GitHub Release, quotes its release notes for copying
into the Pebble App Store, and links to the workflow run, release PBW,
comprehensive reports and screenshots. The PBW, reports and screenshots are
Actions artifacts, not attachments to the issue or release, and expire under
GitHub's artifact retention policy. No issue is created when a build, test or
screenshot gate fails or when publishing is skipped or succeeds.

Closing the exact **“Publish PushTo Tool vX.Y.Z”** issue as **Done** by
@ewsandor records a successful **Pebble Appstore** deployment in GitHub. The
deployment links back to the ticket, preserving the release version and closing
actor. Closing as **Not Planned** does not create a deployment.

Set the listing's **App Name** to **PushTo Tool** in the
[Pebble Developer Dashboard](https://developer.repebble.com/dashboard).
Store installs use the listing name in the watch launcher; sideloads use
`pebble.displayName` in `package.json`. Keep both set to **PushTo Tool**.

### Release screenshots

After a successful tag run, open it under **Actions**, scroll to **Artifacts**,
and download the `store-screenshots-<platform>` ZIPs. Screenshots are not
uploaded to the App Store automatically.

The captures use 2026-01-01 12:00 AM UTC, 51.4779° N / 0° E, 45 m and 51°F
weather. Each model gets Jupiter on the main screen, Sirius on the banner, M31 on
the inverted main screen and M42 on the inverted banner. Emery also gets
Betelgeuse with simulated red backlight. Main screens show weather where the
layout has room; banners do not. Screenshots contain framebuffer pixels, not the
physical backlight, so the Emery red image is colorized to illustrate the red
illumination and is not a light measurement. Positions may differ slightly as the
emulator clock advances during capture. To reproduce a platform locally, build
the release PBW and run:

```sh
pebble emu-set-location --emulator emery --vnc 51.4779 0
python3 test/emulator/store_screenshots.py --platform emery \
  --pbw build/Pebble-PushTo-Tool.pbw --output build/store-screenshots
```

The script uses the managed VNC emulator and its persistent flash; do not run it
alongside another user's emulator. Its logs are under the output's `logs/`
directory. Its Python dependencies are those of the emulator test suite.

### Icon assets

The Dobsonian icon assets are in `assets/icons/`: color and transparent
black-and-white PNGs, plus SVG and PDC sources, in 25x25, 50x50 and 80x80 sizes.
The menu icon (`resources/icons/app_icon.png`) uses the transparent 25x25
black-and-white PNG. Only the 80x80 artwork includes setting-circle ticks; the
smaller sizes omit them. The 144x144 color PNG is rendered from the 80x80
artwork, including its ticks. Transparent black-and-white PNGs for all three
sizes are named `dobsonian_<size>px_bw.png`; they use the same Pebble-rendered
pixels as the color icons, with the red background made transparent. Use
[`pdc_tool`](https://github.com/HBehrens/pdc_tool), linked by the Pebble
iconography style guide, to regenerate them without antialiasing:

```sh
pdc_tool assets/icons/dobsonian_80px.svg pdc assets/icons/dobsonian_80px.pdc
pdc_tool assets/icons/dobsonian_80px.pdc png assets/icons/dobsonian_80px.png \
  --no-antialiasing --offset 0,0 --crop 0,0,80,80 --background-color dark-candy-apple-red
```

For 50x50 or 25x25, substitute `50` or `25` for `80`. To regenerate the
transparent PNGs, replace the exact dark candy apple red background pixels in
each color PNG with transparent pixels, keeping the black and white pixels. Copy
the transparent 25x25 PNG to `resources/icons/app_icon.png` for the menu.

### Install on a watch

Pair the watch with the Pebble mobile app and sign in to your Pebble account. On
the **Devices** tab, open the watch's three-dot menu and enable
**Dev Connection**. From the repository root, sign in with the same account and
install the package:

```sh
pebble login  # needed once
pebble install --cloudpebble build/Pebble-PushTo-Tool.pbw
```

Allow the app access to the phone's location when prompted.

### Run in an emulator

```sh
pebble install --emulator emery
```

In a headless environment, use `--vnc` for **all** emulator commands, for
example:

```sh
pebble install --emulator emery --vnc
pebble screenshot --emulator emery --vnc --scale 6 --no-open screenshot.png
pebble emu-button --emulator emery --vnc click select
```

### Run the tests

Run the host tests (Node.js is needed for the companion test):

```sh
make -C test/astro
python3 -m unittest discover -s test/tools -v
node test/pkjs/companion.test.js   # includes catalog hiding, upgrade defaults and the settings page script
node test/pkjs/catalog_blob.test.js   # phone catalog encoder against the builder
node test/pkjs/satellites.test.js     # CelesTrak parser, element cache, refresh rules and blob encoders
node test/pkjs/ngc.test.js            # NGC/IC list parsing, bundled data and the phone catalog
node test/pkjs/list_parser.test.js    # custom list formats, coordinates and references
node test/pkjs/lists.test.js          # custom list storage, limits and phone catalogs
```

`make -C test/astro` includes the SGP4 satellite propagator (`test_sgp4`, full and
`ASTRO_LOW_MEMORY`, plus a build without `ASTRO_SATELLITES`) against Vallado's
verification vectors in `test/astro/data`. `pip install sgp4` adds a random
cross-check against the reference Python package; it is skipped when the package
is missing. A build with `pebble build -- --test-sgp4` adds a measurement hook
that propagates a fixed ISS element set on every minute tick and logs the time
per call and the alt/az (`src/c/test_sgp4.c`).

Satellite checks:

- `test_satellite_decode`: the watch's ElementRecord conversion against
  double-precision OMM elements, within 0.001°. `test/pkjs/satellites.test.js`
  covers the phone side of the element transfer.
- `tools/measure_satellite_age_error.py`: reruns offline from the CelesTrak and
  JPL Horizons data in `test/astro/data/satellites` (see its `README.md`) and
  checks the element-age error model of `astro_satellite_element_error_deg`. It
  needs `pip install -r tools/requirements-satellites.txt`.
- `test_satellite_reference`: compares the watch's SGP4 and coordinate chain with
  Skyfield for the ISS and Hubble. The data is in `test/astro/data/satellites`,
  regenerated by `tools/generate_satellite_reference.py`, which also needs that
  requirements file.
- `test_passes` (full and `ASTRO_LOW_MEMORY` builds): checks the next-pass search
  (AOS/LOS, peak time and maximum elevation, never-rises, window cuts, resuming
  in small steps) against Skyfield's AOS/LOS/culmination times for the ISS and
  Hubble at three sites (`skyfield_passes_2026-12-12.csv`, written by
  `tools/generate_satellite_reference.py --passes-output`).
- `test_pass_alert`: checks when the pass alerts fire (each threshold and the
  peak once, none after a clock jump or on the first check).
- `test_pass_format`: checks the footer text (countdowns, clock forms, 12/24 h,
  fallbacks, the maximum elevation).
- Emulator case `ui-satellite-elements`: reaches each footer state by setting the
  watch clock (debug build), checks the pass alerts in the log and saves
  screenshots.

### Quick start for coding agents and sandboxes

- GitHub Copilot runs `.github/workflows/copilot-setup-steps.yml`, which calls
  `tools/setup_env.sh`, automatically.
- Any other sandbox: run `tools/setup_env.sh` in its setup step.
- A sandbox with a network allowlist needs `sdk.repebble.com` and
  `dash.repebble.com` (SDK download), `api.ipify.org` (emulator tests) and
  `developer.repebble.com` (SDK docs), plus the npm and PyPI registries.
  Regenerating catalogs or ephemeris with `tools/fetch_*.py` also needs
  `ssd.jpl.nasa.gov`, `heasarc.gsfc.nasa.gov`, `www.pas.rochester.edu` and
  `raw.githubusercontent.com`.
- Claude Code cloud environments: set the environment's setup script to run the
  repository script. The script starts in the directory that holds the checkouts,
  so use
  `for d in */; do if [ -x "$d/tools/setup_env.sh" ]; then "$d/tools/setup_env.sh" || echo "setup failed in $d"; fi; done; true`.
- Personal agent preferences belong in each person's own environment or user
  configuration, not in this repository.

### Emulator acceptance suites

The same Python runner is used locally and in GitHub Actions. It uses no AI,
OCR, browser automation or downloaded reference data. It reads `package.json`'s
`targetPlatforms` (currently all six non-aplite platforms). Run
`tools/setup_env.sh` and install the build prerequisites above, plus SDL2, GLib,
Pixman, zlib and libsndio. On Ubuntu:

```sh
sudo apt-get install libsdl2-2.0-0 libglib2.0-0 libpixman-1-0 zlib1g libsndio7.0
python3 -m pip install -r test/emulator/requirements.txt
```

Use a Python virtual environment if the system disallows global pip installs.
Run from the repository root:

```sh
# Sanity: release and debug, every platform (PR tier)
python3 test/emulator/run.py --tier sanity

# Comprehensive: release, every platform (release tier)
python3 test/emulator/run.py --tier comprehensive

# Triage a comprehensive failure in debug on one platform
python3 test/emulator/run.py --tier comprehensive --mode debug --platform flint

# Reuse a built release PBW, as CI does (no rebuild)
python3 test/emulator/run.py --tier sanity --mode release \
  --platform chalk --pbw build/Pebble-PushTo-Tool.pbw --output build/emulator-tests

# Focused runner checks (after building the host reference exporters)
make -C test/astro references
python3 -m unittest discover -s test/emulator -v

# Discover and run just the cases relevant to a change
python3 test/emulator/run.py --tier comprehensive --list-cases
# Catalog hiding (Select and banner long-press skip hidden catalogs), on its own
python3 test/emulator/run.py --tier sanity --platform flint --case ui-catalog-visibility
python3 test/emulator/run.py --tier sanity --mode debug --platform emery \
  --case ui-banner --case 'horizons-00?'
python3 test/emulator/run.py --tier comprehensive --mode release --platform chalk \
  --group navigation --group filters
```

`ui-ngc-list` (navigation, sanity) saves the settings page with the NGC/IC list
`NGC7331, IC 434, 891`, then checks the catalog's three objects, that a
long Up says they are not supported in Favorites, and that the catalog survives
an app restart (platforms without phone catalogs get nothing).

`ui-custom-lists` (navigation, sanity) saves the settings page with one custom
list (an own object, Jupiter and M31), checks the three objects and a restart,
and turns **Show on watch** off (platforms without phone catalogs get nothing).

`ui-favorites` (navigation, sanity, every platform) covers the Favorites
catalog: the empty state, adding and removing with a long Up, the phone's list
and write counts (no cache write from the phone's answers, one when the list
differs), persistence across a restart, a settings-page edit of the list, an
unreachable phone (the change is kept and sent after a restart) and hiding the
catalog. It drives the phone side through a settings-page response
(`{"favorites": [{"catalogId": n, "objectId": "M31"}], "mute": bool}`) and reads
the `TEST_FAVORITES <n> <writes since launch> <shown count>` log line. Set
`PUSHTO_TEST_SHOTS=<dir>` to keep scale-2 screenshots of the empty state, the
"Added to Favorites" banner and a Favorites object:

```sh
PUSHTO_TEST_SHOTS=shots python3 test/emulator/run.py --tier sanity --platform emery --case ui-favorites
```

**Emulator warm-up.** A freshly booted, CPU-starved Diorite (seen on 2-vCPU CI
runners, reproducible locally with `taskset -c 0`) can reset during the first
install ("Safely rebooted due to Event Queue Full") before the app starts. This
caused the intermittent `Emulator log connection exited unexpectedly` failures.
CI and the parallel workers therefore start every emulator with `warmup.py`,
which sets the phone location (this boots the emulator), then retries only the
initial `pebble install` (default 4 attempts) and prints every retry:

```sh
python3 test/emulator/warmup.py --platform diorite --pbw build/Pebble-PushTo-Tool.pbw \
  --report build/warmup.json   # optional --location LAT LON (default 40 -105), --attempts N
```

The reset hits an install made within about 20–30 s of a firmware boot,
including the runner's own install after a quick warm-up, so every install waits
until the firmware has been up 60 s, watching the console; a reboot restarts that
wait. An install during which the firmware rebooted does not count as success.
Between attempts it restarts the emulator (`pebble kill`, then boots it again)
when QEMU died, a command hung for 120 s, the boot step failed, or an install
failed without a firmware reboot (after repeated resets the diorite firmware can
stay stuck). After a firmware reboot it polls the watch until it answers (up to
90 s) and lets it settle for 5 s; otherwise it waits 5 s. The report lists each
attempt's duration, return code, QEMU liveness, firmware boots and reset reasons.

In CI, the runner's own `pebble install --logs` right after the warm-up reset
diorite in about a quarter of jobs (a plain warm-up install: about 1 in 20). CI
and the parallel workers therefore pass `--skip-install`: the runner attaches
`pebble logs` and restarts the app the warm-up installed instead of reinstalling
it. Use it only with the `--pbw` that `warmup.py` just installed. As a backstop,
the runner retries `start()` once, only when the console shows a firmware reset
and before any case runs; it prints the retry and records it as `startup_retry`
in `report.json`. App errors and crashes (which do not reboot the firmware)
still fail.

**Case retry (QEMU flash bug).** The SDK's QEMU can fail a flash status check
([coredevices/qemu #26](https://github.com/coredevices/qemu/issues/26), issue
#142), which reboots or hangs the watch in the middle of a case. The runner
therefore retries a failed case, at most once per run, and only when the console
shows that every reboot since the app started was a firmware `Watchdog` reset, or
an `Assert` whose log record carries the flash driver's error status. The watchdog covers firmware
tasks only, so an endless loop in the app does not trip it, and an app stack
overflow reboots with `HardFault`. Those, any other reboot, and any failure
without a reboot are not retried. The runner waits up to 20 s for a late reboot
before it decides. A retry is printed (as a warning annotation in GitHub Actions),
recorded as `case_retry` in `report.json`, and keeps the run's logs even when the
retry passes. Remove it once the SDK ships a fixed QEMU.

**Failure diagnostics.** When a runner case fails, `report.json` has a
`diagnostics` object (`stage` `startup` or `case`, `qemu_alive`,
`firmware_resets`, `reset_reasons`, `console_captured`, `verdict`) and the job
log prints a `diagnostics: <verdict>` line followed by the tails of `app.log` and
`commands.log`. The verdict is `emulator reset`, `emulator process exited`,
`no emulator reset: log connection dropped or app error`, or `unknown: console
not captured`. The runner records the firmware debug console in `console.log`
(kept as failure evidence, deleted on success); a firmware boot prints
`Booting firmware`.

**Parallel runs.** On Linux, `test/emulator/parallel.py` runs platform/mode
combinations in parallel without Docker or a downloaded image. It requires
`unshare` (util-linux), `bwrap` (Bubblewrap), `ip` (iproute2) and permission to
create unprivileged user and network namespaces. The usual Pebble SDK and test
dependencies must already be installed.

```sh
# PR emulator tier, at most three isolated emulators at a time
python3 test/emulator/parallel.py --tier sanity --jobs 3

# Focused release check, reusing an existing PBW
python3 test/emulator/parallel.py --tier comprehensive --mode release \
  --platform chalk --platform emery --pbw build/Pebble-PushTo-Tool.pbw \
  --group navigation --jobs 2
```

The parallel launcher supports the same tier, mode, platform, case, group and
single-mode PBW selections as the serial runner. It builds each needed mode once
in a temporary workspace unless `--pbw` is supplied. Each worker has its own
workspace, SDK flash, temporary files, process namespace and offline network; its
simulated phone location starts at 40° N, 105° W. The installed SDK is mounted
read-only. Workers do not use or change the user's running emulator. The default
is two workers; raise `--jobs` according to available CPU, RAM and disk space.
Namespace restrictions may prevent parallel runs on some systems; the serial
runner remains available.

Each invocation creates a new directory under `build/emulator-parallel` (or
`--output`) and prints its path. Its `summary.json` aggregates worker results;
`workers/<mode>/<platform>/` contains the normal runner reports and `worker.log`,
including startup failures. Temporary workspaces and emulator state are
discarded after the run. As with the serial suite, quarantined cases are
reported as skipped, not passed.

Each worker boots its emulator with `test/emulator/warmup.py` before the runner
starts (see above) and writes `warmup.json` next to its reports. A failure after
warm-up is reported with diagnostics; neither the worker nor the runner retries
test cases.

**Case selection.** `--case` accepts a case name or a quoted shell-style glob.
`--group` selects `pointing`, `clock`, `navigation`, `weather`, `display` or
`filters`. Both options can be repeated or combined; they select the union of
matching cases in the chosen tier. Unknown case patterns and groups with no cases
in that tier fail rather than silently passing. A focused run is not a
substitute for the unfiltered PR or release gate.

**Runner behavior.** The runner builds once per mode, copies each PBW before
another mode overwrites the build output, and reuses each platform's emulator.
All emulator commands include `--vnc`; the log connection is closed when each run
finishes, including on failure. Tests change emulator time, location, settings
and object selection, so do not use an emulator concurrently for interactive
work. The serial runner uses the Pebble CLI's managed VNC emulator, which uses
one display and can stop another VNC emulator when switching platforms. Use the
parallel launcher for concurrent local runs. GitHub Actions runs the sanity
platform/mode matrix and the comprehensive platform/category matrix in parallel
on separate runners. For IPv4-only containers, see
[IPv4-only containers](#ipv4-only-containers).

**Sanity** covers Sun, Moon, planets, a minor planet, a star and a DSO, both
hemispheres, button navigation, normal/precise coordinate fonts and both themes.
The precise-coordinate case is reported as skipped on 64 KB platforms, which
always display 0.1°; it remains active on Emery and Gabbro. Sanity also tests
banner navigation and dismissal, held-button repeat and release, flashlight
toggle, location refresh, and weather temperature/refraction. It checks
rectangular main-screen spacing and one-pixel separators in both display themes
and available precisions, including a status-icon case.

**Comprehensive** adds clock/event/magnitude and label settings, location-error
recovery, elevation filtering, the no-matching-objects notice, and Back from the
main screen. It reuses all 66 Horizons pointing vectors and all 12 ERFA stellar
vectors from the host tests, and adds host/watch CPU-parity comparisons for every
solar-system catalog entry and M1/M31/M42/M102 at Greenwich, Chile and Tromso.
These host-derived comparisons are not independent accuracy references; the
Horizons/ERFA vectors supply those.

Both tiers also check that a running app survives backward and large forward UTC
clock changes, on every platform and mode (`live-clock-change`). The
recalculation after a clock change once overflowed the roughly 2 KB app stack of
the 64 KB watches
([#71](https://github.com/ewsandor/Pebble-PushTo-Tool/issues/71)). A
platform/mode listed in `CLOCK_CHANGE_QUARANTINE` (`test/emulator/run.py`) skips
the case with its issue link; none is listed. For a quarantined entry, reference
and screenshot cases remain active: fixture time is set while the app is
stopped, then the app is relaunched without retrying failed checks.

The phone settings page and catalog corruption/evaluation errors are not covered
by these emulator interactions. Interaction checks read rendered-frame state, not
OCR: screenshot ink/geometry checks apply to coordinate rows and rectangular
main-screen spacing, not banner or optional-field text. Chalk intentionally has
no event/magnitude footer or temperature text, although their screen state is
still checked.

The runner retries a screenshot once if the Pebble CLI reports a screenshot
protocol timeout; both attempts are recorded in the command log. Apart from the
startup and QEMU flash bug retries above, other failures and failed image checks
are not retried. Retries are also printed to the console,
since successful runs discard their command logs. The SDK's public app-run-state
protocol confirms stopping through its noninteractive Python REPL; a renderer
capture confirms startup. Fixture changes do not repeatedly reinstall the PBW.
Cases sharing an already-applied fixture epoch let the clock advance naturally
instead of stopping the app just to set the same epoch again.

Opt-in `TEST_CAPTURE` AppMessages request a one-frame renderer report containing
the actual formatted coordinate strings, selected object, UTC time, digit bounds
and screen state for interaction checks. This adds one 32-bit capture flag, no
persistent buffers or heap allocations, and no capture logging during normal
operation. Errors keep an `ASTRO_ERROR` marker in both modes so the CLI cannot
hide their severity. Code also occupies RAM on the smaller watches: release
builds use about 59 KB of their 64 KB budget (roughly 6.5 KB heap available).
Debug Flint has roughly 2.4 KB of heap available. Check the SDK's per-platform
memory report when changing instrumentation.

The runner fails on app errors, missing responses, wrong selections, malformed
coordinates, pointing outside tolerance, blank coordinate regions, overlapping
rows, clipping or incorrect rectangular/round alignment. It checks screenshots at
scale 6. Pointing tolerances are 0.08° (0.17° for independent minor-planet
vectors), accounting for the 0.1° display rounding and model error; host
positions correct for at most five seconds of emulator clock drift. Elapsed
fixture setup time is accounted for separately from clock drift.

Both suites write `summary.json` and per-platform/mode `report.json` files under
the output directory (default `build/emulator-tests`). Reports include pass/fail
status, passed/total case counts, formatted/expected values, tolerances, and the
failing case/error. Known quarantines appear explicitly in the `skipped` list,
including their bug reference; they are never counted as passed cases. Local runs
continue through the remaining platforms/modes after a failure and return a
failing result. Final reports are retained on **pass or fail**. Screenshots and
logs are used during testing, but only the failing case's screenshots and that
run's `app.log`/`commands.log` are retained. CI always uploads final reports and,
on failure, available evidence, including a failed summary if setup prevented the
runner from starting. Look for `sanity-<mode>-<platform>` and
`comprehensive-release-<platform>` artifacts. The aggregate `sanity-report` and
`comprehensive-report` artifacts also report failed/skipped prerequisites, even
when the emulator matrix could not start.

#### IPv4-only containers

Some sandboxes and cloud agent containers have no IPv6. There, `pebble install`
and the test runner fail with `[Errno 111] Connection refused`: the emulator's
phone simulator (pypkjs) asks gevent for a wildcard listener, gevent picks IPv6,
and the listener fails silently. GitHub-hosted runners are not affected.
`tools/setup_env.sh` detects this and installs a small shim into pebble-tool's
own Python environment automatically (run `pebble kill` afterwards if an
emulator is already running; pypkjs reads the shim only at startup). To install
it by hand, copy the shim code from that script.

Reinstalling pebble-tool removes the shim; rerun the script to restore it. A
`sitecustomize.py` does not replace the `.pth` file if the base Python already
ships its own. Emulator tests also need outbound HTTPS to `api.ipify.org`, which
pypkjs uses for the simulated phone's location. If it is blocked, the companion
logs `Phone geolocation failed`, and the runner treats that as an error.

## Adding a catalog

Create a CSV under `catalogs/` using an existing file as a template. Supply
`id`, `title`, `short_title`, `provider`, `source` and `license` header comments
and the provider's columns; register the filename in `catalogs/catalogs.json`.
The `id` is a permanent slug (`a-z`, `0-9`, `_`): the watch saves selections
under it, so never change or reuse one. An optional `flags` header sets
`bypass_filters` or `fast_mover` ([design §8.3](docs/design/08_03-binary-pack-format.md)).
A catalog holds at most 512 objects (a favorite refers to an object by a 9-bit
index), and `favorites.csv` stays last in the registry. Fixed-object coordinates
are J2000 degrees. IDs, names, titles, short titles and source descriptions must
fit the watch's 31-, 63-, 39-, 23- and 127-byte UTF-8 limits respectively. The
build validates the file and regenerates the watch resource, phone settings
credits and [CREDITS.md](CREDITS.md) from those headers. Edit catalog headers,
not the generated credits document.

## Limitations and open issues

- GPS fixes without altitude use sea level and show a warning. The weather
  plugin's first saved location may differ from the observer's location
  ([#111](https://github.com/ewsandor/Pebble-PushTo-Tool/issues/111)). Readings
  expire at the provider's `validUntilMs`, or after three hours when no expiry is
  supplied.
- Minor-planet elements cover 2026–2036; accuracy degrades outside the table.
  The results are intended for visual pointing, not precision navigation.
  Reference-vector tests cover sampled dates and locations, not every possible
  observing condition.
- The flint build is close to its 64 KB RAM limit, and resources are about
  121 KB, larger than the design estimates. Emulator filter searches can take
  about a second. Physical-watch performance, battery life, backlight color and
  real Location-permission behavior still need verification.
- English is the only supplied UI language. The SDK linker emits RWX-segment
  warnings for the watch binaries.

## Design documentation

Read the [Design and As-Built Document 0.2](docs/DESIGN.md) (an index with one
file per section) for requirements, architecture, algorithms, mockups and
verification status.
