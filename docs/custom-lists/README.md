# Custom lists

A custom list is your own catalog for PushTo Tool on **Pebble Time 2** and
**Pebble Round 2**. You make it on the phone and it appears on the watch with the
built-in catalogs.

## Sample lists

Showpieces for the evening sky of each season, for the northern hemisphere:

| List | Some highlights |
|---|---|
| [Winter](winter-showpieces.csv) | Orion Nebula, Pleiades, Crab Nebula, Rosette Cluster |
| [Spring](spring-showpieces.csv) | Beehive Cluster, Leo Triplet, Whirlpool Galaxy, Sombrero Galaxy |
| [Summer](summer-showpieces.csv) | Hercules Cluster, Ring Nebula, Lagoon Nebula, Albireo |
| [Fall](fall-showpieces.csv) | Andromeda Galaxy, Double Cluster, Blue Snowball, Helix Nebula |

Open a list, then copy its text or download the file with the buttons above it.
Change it as you like: delete lines, reorder them or add your own.

## Add a list

1. In the Pebble app, open the settings of PushTo Tool and find **Custom lists**.
2. Give the list a name and paste the text into the box, or load a file with
   **Choose file**.
3. Check the status line below the box: it counts the objects and names every
   line it skipped.
4. Tap **Save** with the watch connected. On the watch, press Select until your
   list opens.

Turn **Show on watch** off to take a list off the watch and keep its text. Clear
the text to delete the list. Lists are kept only on the phone, so keep a copy of
a long one.

## Format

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
- The columns are those of the [built-in catalogs](../../README.md#adding-a-catalog). The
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
