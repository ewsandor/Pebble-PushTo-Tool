#!/usr/bin/env python3
"""Recreate the checked-in fixed-object catalogs from their cited sources."""

import base64
import csv
import math
import re
import struct
import unicodedata
import urllib.parse
import urllib.request
import xml.etree.ElementTree as ET
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
CATALOG_DIR = ROOT / "catalogs"
TAP = "https://heasarc.gsfc.nasa.gov/xamin/vo/tap/sync"
WGSN = "https://www.pas.rochester.edu/~emamajek/WGSN/IAU-CSN.txt"
BOUNDARIES = (
    "https://raw.githubusercontent.com/pavolgaj/ObsPlanner/master/data/bound_20.dat"
)
CONSTELLATION_NAMES = (
    "https://raw.githubusercontent.com/astropy/astropy/v7.2.0/"
    "astropy/coordinates/data/constellation_names.dat"
)
# SIMBAD TAP, primary first. The CDS server is sometimes down, so the official CfA mirror
# (same database, kept in step) is the fallback.
SIMBAD_TAP = (
    "https://simbad.cds.unistra.fr/simbad/sim-tap/sync",
    "https://simbad.cfa.harvard.edu/simbad/sim-tap/sync",
)
OPENNGC = "https://raw.githubusercontent.com/mattiaverga/OpenNGC/v20260501/database_files/"
OPENNGC_NGC = OPENNGC + "NGC.csv"
OPENNGC_ADDENDUM = OPENNGC + "addendum.csv"
# The Caldwell names come from this pinned revision of the Wikipedia article (CC-BY-SA-4.0).
WIKIPEDIA_REVISION = 1383500944
WIKIPEDIA_CALDWELL = ("https://en.wikipedia.org/w/index.php?title=Caldwell_catalogue"
                      f"&action=raw&oldid={WIKIPEDIA_REVISION}")
USER_AGENT = "pushto-tool-catalog-fetch/1.0"
NON_STELLAR_HR = {
    92, 95, 182, 1057, 1841, 2472, 2496, 3515,
    3671, 6309, 6515, 7189, 7539, 8296,
}
GREEK = {
    "Alp": "alf", "Bet": "bet", "Gam": "gam", "Del": "del", "Eps": "eps",
    "Zet": "zet", "Eta": "eta", "The": "the", "Iot": "iot", "Kap": "kap",
    "Lam": "lam", "Mu": "mu", "Nu": "nu", "Xi": "xi", "Omi": "omi",
    "Pi": "pi", "Rho": "rho", "Sig": "sig", "Tau": "tau", "Ups": "ups",
    "Phi": "phi", "Chi": "chi", "Psi": "psi", "Ome": "ome",
}


def download(url):
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(request, timeout=90) as response:
        return response.read()


def parse_votable(content):
    root = ET.fromstring(content)
    for info in root.findall(".//{*}INFO"):
        if info.get("name") == "QUERY_STATUS" and info.get("value") != "OK":
            raise ValueError(f"TAP query failed: {info.get('value')}: {info.text}")
    table = root.find(".//{*}TABLE")
    if table is None:
        raise ValueError("TAP response contains no table")
    fields = table.findall("{*}FIELD")
    stream = table.find(".//{*}BINARY/{*}STREAM")
    if stream is None or stream.get("encoding") != "base64" or not stream.text:
        raise ValueError("TAP response does not contain a base64 BINARY table")
    data = memoryview(base64.b64decode(stream.text))
    formats = {"short": ">h", "int": ">i", "long": ">q",
               "float": ">f", "double": ">d"}
    offset = 0
    records = []
    while offset < len(data):
        record = {}
        for field in fields:
            datatype = field.get("datatype")
            if datatype == "char" and field.get("arraysize") == "*":
                length = struct.unpack_from(">i", data, offset)[0]
                offset += 4
                if length < 0 or offset + length > len(data):
                    raise ValueError("Invalid VOTable string length")
                value = bytes(data[offset:offset + length]).decode("ascii").strip()
                offset += length
            elif datatype in formats and field.get("arraysize") is None:
                fmt = formats[datatype]
                value = struct.unpack_from(fmt, data, offset)[0]
                offset += struct.calcsize(fmt)
                if isinstance(value, float) and not math.isfinite(value):
                    value = None
            else:
                raise ValueError(f"Unsupported VOTable field: {ET.tostring(field)}")
            record[field.get("name")] = value
        records.append(record)
    return records


def tap(query):
    params = urllib.parse.urlencode({
        "REQUEST": "doQuery", "LANG": "ADQL", "FORMAT": "votable",
        "MAXREC": "20000", "QUERY": query,
    })
    return parse_votable(download(f"{TAP}?{params}"))


def ascii_name(value):
    return unicodedata.normalize("NFKD", value).encode("ascii", "ignore").decode()


def wgsn_names(content):
    names = {}
    for line in content.decode("utf-8").splitlines():
        match = re.search(r"\bHR\s+(\d+)\b", line[30:])
        if match:
            names[int(match.group(1))] = ascii_name(line[:18].strip())
    return names


def star_id(star):
    alt = star["alt_name"]
    match = re.fullmatch(r"\d*([A-Za-z]{2,3})(\d*)\s*([A-Za-z]{3})", alt)
    if match and match.group(1) in GREEK:
        return f"{GREEK[match.group(1)]}{match.group(2)} {match.group(3)}"
    match = re.fullmatch(r"(\d+)\s*([A-Za-z]{3})", alt)
    return f"{match.group(1)} {match.group(2)}" if match else f"HR {star['hr']}"


def angular_distance(a, b):
    dec1, dec2 = math.radians(a["dec"]), math.radians(b["dec"])
    delta_ra = math.radians(a["ra"] - b["ra"])
    hav = (math.sin((dec1 - dec2) / 2) ** 2 +
           math.cos(dec1) * math.cos(dec2) * math.sin(delta_ra / 2) ** 2)
    return 2 * math.asin(min(1.0, math.sqrt(hav)))


def group_close_stars(stars):
    """Combine stellar components within one arcminute using summed flux."""
    ordered = sorted(stars, key=lambda star: star["dec"])
    parents = list(range(len(ordered)))

    def find(i):
        while parents[i] != i:
            parents[i] = parents[parents[i]]
            i = parents[i]
        return i

    limit = math.radians(1 / 60)
    for i, star in enumerate(ordered):
        j = i + 1
        while j < len(ordered) and ordered[j]["dec"] - star["dec"] <= 1 / 60:
            if angular_distance(star, ordered[j]) <= limit:
                parents[find(j)] = find(i)
            j += 1
    groups = {}
    for i, star in enumerate(ordered):
        groups.setdefault(find(i), []).append(star)
    combined = []
    for members in groups.values():
        primary = min(members, key=lambda star: (star["vmag"], star["hr"]))
        fluxes = [10 ** (-0.4 * star["vmag"]) for star in members]
        total = sum(fluxes)
        result = dict(primary)
        result["vmag"] = -2.5 * math.log10(total)
        for field in ("pmra", "pmdec"):
            result[field] = primary[field] or 0
        combined.append(result)
    return sorted(combined, key=lambda star: (star["vmag"], star["hr"]))


def fixed_row(identifier, name, ra, dec, mag=None, pmra=0, pmdec=0,
              object_type="other"):
    return {
        "id": identifier, "name": name, "ra_deg": f"{ra:.7f}",
        "dec_deg": f"{dec:.7f}", "pm_ra_mas_yr": f"{pmra:.2f}",
        "pm_dec_mas_yr": f"{pmdec:.2f}",
        "mag": "" if mag is None else f"{mag:.2f}", "type": object_type,
    }


# Brightest Stars types by catalog ID; every other star is "star". bright_stars() fails if an
# ID is not in the catalog.
BRIGHT_STAR_TYPES = {
    "bet Ori": "double_star",      # Rigel
    "zet UMa": "double_star",      # Mizar
    "gam1 And": "double_star",     # Almach
    "gam1 Leo": "double_star",     # Algieba
    "eps Boo": "double_star",      # Izar
    "alf UMi": "double_star",      # Polaris
    "del Ori": "double_star",      # Mintaka
    "zet Ori": "double_star",      # Alnitak
    "bet1 Sco": "double_star",     # Acrab
    "gam2 Vel": "double_star",
    "alf1 Cen": "double_star",     # Rigil Kentaurus
    "alf1 Cru": "double_star",     # Acrux
    "alf Gem": "multiple_star",    # Castor
    "alf Ori": "variable_star",    # Betelgeuse
    "bet Per": "variable_star",    # Algol
    "gam Cas": "variable_star",
    "del Sco": "variable_star",    # Dschubba
    "alf Sco": "variable_star",    # Antares
}


def apply_bright_star_types(rows):
    """Set the type of the hand-picked stars; fail if a listed ID is missing."""
    by_id = {row["id"]: row for row in rows}
    missing = sorted(set(BRIGHT_STAR_TYPES) - set(by_id))
    if missing:
        raise ValueError(f"Brightest Stars types name missing IDs: {missing}")
    for identifier, object_type in BRIGHT_STAR_TYPES.items():
        by_id[identifier]["type"] = object_type
    return rows


# Force the type line of an object shown (True) or hidden (False), whatever the rule decides.
TYPE_SHOWN_OVERRIDES = {}

# Type -> word in a common name that already says the type, so the banner need not.
_TYPE_WORDS = {"galaxy": "galax", "planetary_nebula": "planetary",
               "globular_cluster": "globular", "nebula": "nebula"}


def type_hidden(identifier, name, object_type):
    """True if the banner should not print the type line: the object has a common name and
    the name already says the type, or the type is "other" (a named oddity)."""
    if identifier in TYPE_SHOWN_OVERRIDES:
        return not TYPE_SHOWN_OVERRIDES[identifier]
    name = name.strip()
    if not name:
        return False
    if object_type == "other":
        return True
    word = _TYPE_WORDS.get(object_type)
    return bool(word) and word in name.casefold()


def apply_type_hiding(rows):
    """Set the hide_type column of rows (1 or blank)."""
    for row in rows:
        row["hide_type"] = "1" if type_hidden(row["id"], row["name"], row["type"]) else ""
    return rows


def bright_stars():
    print("Fetching bright stars and IAU names...")
    rows = tap(
        "SELECT name,alt_name,ra,dec,pmra,pmdec,vmag,hr "
        "FROM bsc5p WHERE vmag IS NOT NULL AND ra IS NOT NULL "
        "AND dec IS NOT NULL AND hr IS NOT NULL"
    )
    names = wgsn_names(download(WGSN))
    stars = [row for row in rows if row["hr"] not in NON_STELLAR_HR]
    stars = group_close_stars(stars)[:100]
    if len(stars) != 100:
        raise ValueError(f"Expected 100 bright stars, got {len(stars)}")
    identifiers = set()
    result = []
    for star in stars:
        identifier = star_id(star)
        if identifier in identifiers:
            identifier = f"HR {star['hr']}"
        identifiers.add(identifier)
        result.append(fixed_row(identifier, names.get(star["hr"], ""),
                                star["ra"], star["dec"], star["vmag"],
                                star["pmra"] * 1000, star["pmdec"] * 1000,
                                "star"))
    return apply_bright_star_types(result)


MESSIER_NAMES = {
    1: "Crab Nebula", 4: "Spider Globular Cluster",
    6: "Butterfly Cluster", 7: "Ptolemy's Cluster",
    8: "Lagoon Nebula", 11: "Wild Duck Cluster",
    13: "Hercules Cluster", 15: "Great Pegasus Cluster",
    16: "Eagle Nebula", 17: "Omega Nebula",
    18: "Black Swan Cluster",
    20: "Trifid Nebula", 21: "Webb's Cross",
    22: "Great Sagittarius Cluster", 24: "Small Sagittarius Star Cloud",
    27: "Dumbbell Nebula", 29: "Cooling Tower Cluster",
    30: "Jellyfish Cluster", 31: "Andromeda Galaxy",
    33: "Triangulum Galaxy", 34: "Spiral Cluster",
    35: "Shoe-Buckle Cluster", 36: "Pinwheel Cluster",
    37: "Salt and Pepper Cluster", 38: "Starfish Cluster",
    39: "Pyramid Cluster", 41: "Little Beehive Cluster",
    42: "Orion Nebula", 43: "Mairan's Nebula",
    44: "Beehive Cluster", 45: "Pleiades", 50: "Heart-shaped Cluster",
    51: "Whirlpool Galaxy", 52: "Scorpion Cluster",
    55: "Specter Cluster",
    57: "Ring Nebula", 61: "Swelling Spiral Galaxy",
    62: "Flickering Globular Cluster", 63: "Sunflower Galaxy",
    64: "Black Eye Galaxy",
    67: "King Cobra Cluster", 71: "Angelfish Cluster",
    74: "Phantom Galaxy", 76: "Little Dumbbell Nebula",
    77: "Squid Galaxy", 81: "Bode's Galaxy",
    82: "Cigar Galaxy", 83: "Southern Pinwheel Galaxy",
    87: "Virgo Galaxy", 90: "Carabin Galaxy", 93: "Critter Cluster",
    94: "Cat's Eye Galaxy", 97: "Owl Nebula", 99: "Coma Pinwheel",
    100: "Mirror Galaxy",
    101: "Pinwheel Galaxy", 102: "Spindle Galaxy",
    104: "Sombrero Galaxy", 107: "Crucifix Cluster",
    108: "Surfboard Galaxy", 109: "Vacuum Cleaner Galaxy",
}

MESSIER_TYPES = {
    **dict.fromkeys((1, 8, 17, 20, 42, 43, 78), "nebula"),
    **dict.fromkeys((2, 3, 4, 5, 9, 10, 12, 13, 14, 15, 19, 22, 28,
                     30, 53, 54, 55, 56, 62, 68, 69, 70, 71, 72, 75,
                     79, 80, 92, 107), "globular_cluster"),
    **dict.fromkeys((6, 7, 11, 16, 18, 21, 23, 25, 26, 29, 34, 35, 36,
                     37, 38, 39, 41, 44, 45, 46, 47, 48, 50, 52, 67,
                     93, 103), "open_cluster"),
    **dict.fromkeys((27, 57, 76, 97), "planetary_nebula"),
    **dict.fromkeys((31, 32, 33, 49, 51, 58, 59, 60, 61, 63, 64, 65,
                     66, 74, 77, 81, 82, 83, 84, 85, 86, 87, 88, 89,
                     90, 91, 94, 95, 96, 98, 99, 100, 101, 102, 104,
                     105, 106, 108, 109, 110), "galaxy"),
    24: "other",
    40: "double_star",
    73: "asterism",
}

RASC_NAME_OVERRIDES = {
    "NGC 891": "Silver Needle Galaxy",
    "NGC 7662": "Blue Snowball Nebula",
    "NGC 457": "ET Cluster",
    "NGC 2403": "",
    "NGC 185": "",
    "NGC 663": "",
    "NGC 936": "",
    "NGC 2903": "",
    "NGC 6940": "",
    "NGC 7129": "Small Cluster Nebula",
    "NGC 7027": "Magic Carpet",
    "NGC 5907": "Splinter Galaxy",
    "NGC 1535": "Cleopatra's Eye",
    "NGC 6210": "Turtle Nebula",
    "NGC 3242": "Ghost of Jupiter",
    "NGC 6960": "Veil Nebula (West)",
    "NGC 6992": "Veil Nebula (East)",
    "NGC 2683": "UFO Galaxy",
    "NGC 4244": "Silver Needle Galaxy",
    "NGC 4656": "Hockey Stick Galaxy",
    "NGC 4535": "Lost Galaxy",
}


# NGC 2000.0 types that map badly (HEASARC's C+N, a cluster with nebulosity).
RASC_TYPES = {
    "NGC 281": "open_cluster", "NGC 1931": "open_cluster", "NGC 7129": "nebula",
}


NGC2000_TYPES = {
    "Gx": "galaxy", "Gb": "globular_cluster", "OC": "open_cluster",
    "Pl": "planetary_nebula", "Nb": "nebula",
}


def ngc2000_rows(names, type_overrides=None):
    """Position, magnitude and type of NGC 2000.0 objects, keyed by designation.

    "app_mag" and "flag" are HEASARC's raw magnitude and its flag ('p' is photographic);
    use visual_magnitude() for the catalogs' magnitude. HEASARC's source_type codes that map
    badly (for example C+N, an open cluster with nebulosity) or are unknown become "other"
    unless type_overrides names the object.
    """
    type_overrides = type_overrides or {}
    rows = []
    for start in range(0, len(names), 50):  # a long IN list makes HEASARC reject the query
        quoted = ", ".join(repr(name) for name in names[start:start + 50])
        rows += tap(f"SELECT name,ra,dec,app_mag,app_mag_flag,source_type FROM ngc2000 "
                    f"WHERE name IN ({quoted})")
    result = {}
    for row in rows:
        if row["name"] in result:
            raise ValueError(f"Duplicate NGC designation: {row['name']}")
        result[row["name"]] = {
            "ra": row["ra"], "dec": row["dec"], "app_mag": row["app_mag"],
            "flag": row["app_mag_flag"], "code": row["source_type"],
            "type": type_overrides.get(
                row["name"], NGC2000_TYPES.get(row["source_type"], "other")),
        }
    missing = set(names) - set(result)
    if missing:
        raise ValueError(f"Missing NGC 2000.0 objects: {sorted(missing)}")
    return result


def openngc_designation(name):
    match = re.fullmatch(r"(NGC|IC)(\d{4})([A-Z]?)", name)
    if not match:
        raise ValueError(f"Unexpected OpenNGC designation: {name!r}")
    return f"{match.group(1)} {int(match.group(2))}{match.group(3)}"


_OPENNGC_CACHE = {}


def openngc_text():
    if "ngc" not in _OPENNGC_CACHE:
        _OPENNGC_CACHE["ngc"] = download(OPENNGC_NGC).decode("utf-8")
        _OPENNGC_CACHE["addendum"] = download(OPENNGC_ADDENDUM).decode("utf-8")
    return _OPENNGC_CACHE["ngc"], _OPENNGC_CACHE["addendum"]


def openngc_vmags():
    """OpenNGC V magnitude by NGC/IC designation, None where it has none."""
    result = {}
    for row in csv.DictReader(openngc_text()[0].splitlines(), delimiter=";"):
        if not re.fullmatch(r"(NGC|IC)\d{4}[A-Z]?", row["Name"]):
            continue  # components such as "IC0080 NED01"
        result[openngc_designation(row["Name"])] = (
            float(row["V-Mag"]) if row["V-Mag"] else None)
    return result


def visual_magnitude(data, openngc_vmag):
    """NGC 2000.0's visual magnitude; where it is photographic ('p') or missing, OpenNGC's V
    magnitude; otherwise unknown (None). B magnitudes and SIMBAD fluxes are never used."""
    if data["app_mag"] is not None and data["flag"] == "":
        return data["app_mag"]
    return openngc_vmag


def ngc_catalog_rows(names, type_overrides=None):
    """(data, magnitude) per designation, for the rows of an NGC/IC based catalog."""
    data = ngc2000_rows(names, type_overrides)
    vmags = openngc_vmags()
    return {name: (entry, visual_magnitude(entry, vmags.get(name)))
            for name, entry in data.items()}


def messier():
    print("Fetching Messier and NGC 5866...")
    rows = tap("SELECT name,ra,dec,vmag,object_type FROM messier")
    ngc = ngc2000_rows(["NGC 5866"])["NGC 5866"]
    by_id = {}
    for row in rows:
        match = re.fullmatch(r"M\s*(\d+)", row["name"], re.IGNORECASE)
        if not match:
            raise ValueError(f"Unexpected Messier designation: {row['name']!r}")
        number = int(match.group(1))
        if number in by_id:
            raise ValueError(f"Duplicate Messier designation M{number}")
        by_id[number] = row
    if 102 in by_id:
        raise ValueError("HEASARC now supplies M102; review its identification")
    by_id[102] = {"ra": ngc["ra"], "dec": ngc["dec"],
                  "vmag": ngc["app_mag"], "object_type": "S"}
    if set(by_id) != set(range(1, 111)):
        raise ValueError(f"Incomplete Messier catalog: {sorted(set(range(1, 111)) - set(by_id))}")
    types = {"Di": "nebula", "Gb": "globular_cluster", "GCl": "globular_cluster",
             "OC": "open_cluster",
             "Pl": "planetary_nebula", "E": "galaxy", "Ir": "galaxy",
             "S": "galaxy", "SNR": "nebula", "HII": "nebula",
             "RfN": "nebula", "Neb": "nebula", "Other": "other"}
    return [fixed_row(f"M{i}", MESSIER_NAMES.get(i, ""),
                      by_id[i]["ra"],
                      by_id[i]["dec"], by_id[i]["vmag"],
                      object_type=MESSIER_TYPES.get(
                          i, types.get(by_id[i]["object_type"], "other")))
            for i in range(1, 111)]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0])


def polygon_center(vertices):
    """Direction of the spherical polygon's area-weighted vector centroid."""
    points = []
    for ra_hours, dec_degrees in vertices:
        ra, dec = math.radians(ra_hours * 15), math.radians(dec_degrees)
        points.append((math.cos(dec) * math.cos(ra), math.cos(dec) * math.sin(ra),
                       math.sin(dec)))
    if len(points) < 3:
        raise ValueError("A constellation boundary has fewer than three vertices")
    moment = [0.0, 0.0, 0.0]
    for a, b in zip(points, points[1:] + points[:1]):
        normal = cross(a, b)
        sin_angle = math.sqrt(sum(v * v for v in normal))
        if sin_angle:
            angle = math.atan2(sin_angle, sum(x * y for x, y in zip(a, b)))
            for i in range(3):
                moment[i] += normal[i] * angle / sin_angle
    if sum(moment[i] * sum(point[i] for point in points) for i in range(3)) < 0:
        moment = [-value for value in moment]
    if math.hypot(*moment) < 1e-12:
        raise ValueError("Degenerate constellation boundary")
    return (math.degrees(math.atan2(moment[1], moment[0])) % 360,
            math.degrees(math.atan2(moment[2], math.hypot(*moment[:2]))))


def constellations():
    print("Fetching IAU constellation boundaries and names...")
    groups = {}
    for line in download(BOUNDARIES).decode("ascii").splitlines():
        ra, dec, abbreviation = line.split()
        groups.setdefault(abbreviation, []).append((float(ra), float(dec)))
    names = {}
    for line in download(CONSTELLATION_NAMES).decode("utf-8").splitlines():
        if line and not line.startswith("#"):
            abbreviation, name = line.split(maxsplit=1)
            names[abbreviation] = ascii_name(name)
    if len(names) != 88 or "Ser1" not in groups or "Ser2" not in groups:
        raise ValueError("Incomplete IAU constellation data")
    result = []
    for abbreviation, name in sorted(names.items(), key=lambda item: item[1].casefold()):
        key = "Ser1" if abbreviation == "Ser" else abbreviation
        if key not in groups:
            raise ValueError(f"Missing constellation boundary: {key}")
        ra, dec = polygon_center(groups[key])
        result.append(fixed_row(abbreviation, name, ra, dec,
                                object_type="constellation"))
    return result


def rasc_finest_ngc():
    print("Fetching RASC Finest NGC objects...")
    catalog_path = CATALOG_DIR / "rasc_finest_ngc.csv"
    with catalog_path.open(encoding="utf-8-sig", newline="") as source:
        rows_by_id = {
            row["id"]: row
            for row in csv.DictReader(
                line for line in source if not line.startswith("#")
            )
        }
    identifiers = list(rows_by_id)
    if len(identifiers) != 110 or len(set(identifiers)) != 110:
        raise ValueError("RASC Finest NGC catalog must contain 110 unique objects")
    by_id = ngc_catalog_rows(identifiers, RASC_TYPES)
    return [
        fixed_row(
            identifier,
            RASC_NAME_OVERRIDES.get(identifier, rows_by_id[identifier].get("name", "")).strip(),
            by_id[identifier][0]["ra"], by_id[identifier][0]["dec"],
            by_id[identifier][1], object_type=by_id[identifier][0]["type"],
        )
        for identifier in identifiers
    ]


# Caldwell catalogue (P. Moore, Sky & Telescope, December 1995): C-number to our object ID.
# The IDs are the parent-catalog designations used by the other CSVs. The numbers come from
# OpenNGC v20260501 (its Identifiers column and addendum), and fetch time fails if OpenNGC
# disagrees, except for the deliberate departures in OPENNGC_DEPARTURES.
CALDWELL = {
    1: "NGC 188", 2: "NGC 40", 3: "NGC 4236", 4: "NGC 7023",
    5: "IC 342", 6: "NGC 6543", 7: "NGC 2403", 8: "NGC 559",
    9: "Sh2-155", 10: "NGC 663", 11: "NGC 7635", 12: "NGC 6946",
    13: "NGC 457", 14: "NGC 869/884", 15: "NGC 6826", 16: "NGC 7243",
    17: "NGC 147", 18: "NGC 185", 19: "IC 5146", 20: "NGC 7000",
    21: "NGC 4449", 22: "NGC 7662", 23: "NGC 891", 24: "NGC 1275",
    25: "NGC 2419", 26: "NGC 4244", 27: "NGC 6888", 28: "NGC 752",
    29: "NGC 5005", 30: "NGC 7331", 31: "IC 405", 32: "NGC 4631",
    33: "NGC 6992", 34: "NGC 6960", 35: "NGC 4889", 36: "NGC 4559",
    37: "NGC 6885", 38: "NGC 4565", 39: "NGC 2392", 40: "NGC 3626",
    41: "Mel 25", 42: "NGC 7006", 43: "NGC 7814", 44: "NGC 7479",
    45: "NGC 5248", 46: "NGC 2261", 47: "NGC 6934", 48: "NGC 2775",
    # C49 is the Rosette Nebula (NGC 2237); C50 is the cluster NGC 2244 in it.
    49: "NGC 2237", 50: "NGC 2244", 51: "IC 1613", 52: "NGC 4697",
    53: "NGC 3115", 54: "NGC 2506", 55: "NGC 7009", 56: "NGC 246",
    57: "NGC 6822", 58: "NGC 2360", 59: "NGC 3242", 60: "NGC 4038",
    61: "NGC 4039", 62: "NGC 247", 63: "NGC 7293", 64: "NGC 2362",
    65: "NGC 253", 66: "NGC 5694", 67: "NGC 1097", 68: "NGC 6729",
    69: "NGC 6302", 70: "NGC 300", 71: "NGC 2477", 72: "NGC 55",
    73: "NGC 1851", 74: "NGC 3132", 75: "NGC 6124", 76: "NGC 6231",
    77: "NGC 5128", 78: "NGC 6541", 79: "NGC 3201", 80: "NGC 5139",
    81: "NGC 6352", 82: "NGC 6193", 83: "NGC 4945", 84: "NGC 5286",
    85: "IC 2391", 86: "NGC 6397", 87: "NGC 1261", 88: "NGC 5823",
    89: "NGC 6087", 90: "NGC 2867", 91: "NGC 3532", 92: "NGC 3372",
    93: "NGC 6752", 94: "NGC 4755", 95: "NGC 6025", 96: "NGC 2516",
    97: "NGC 3766", 98: "NGC 4609", 99: "C99", 100: "IC 2944",
    101: "NGC 6744", 102: "IC 2602", 103: "NGC 2070", 104: "NGC 362",
    105: "NGC 4833", 106: "NGC 104", 107: "NGC 6101", 108: "NGC 4372",
    109: "NGC 3195",
}

# Objects missing from NGC 2000.0: ID and type. Their C numbers and V magnitudes come from the
# OpenNGC addendum rows named C009, C014, C041 and C099; positions come from SIMBAD and names
# from Wikipedia, as for the other objects.
CALDWELL_SPECIAL = {
    9: ("Sh2-155", "nebula"),
    14: ("NGC 869/884", "open_cluster"),
    41: ("Mel 25", "open_cluster"),
    99: ("C99", "nebula"),
}

# Where this catalog deliberately differs from OpenNGC's C-number tags, following Moore's list
# (and Wikipedia): OpenNGC tags NGC 6882 for C37 (NGC 6882 and NGC 6885 are one cluster complex;
# Moore lists NGC 6885), NGC 2238 (a Rosette Nebula knot) for C49 and NGC 2239 (a duplicate of
# NGC 2244) for C50.
OPENNGC_DEPARTURES = {37: "NGC 6882", 49: "NGC 2238", 50: "NGC 2239"}

# NGC 2000.0 types that map badly, by object ID. HEASARC's C+N means a cluster with nebulosity:
# the named nebulae are nebulae, the others are open clusters (OpenNGC type OCl).
CALDWELL_TYPES = {
    "IC 5146": "nebula",        # Cocoon Nebula
    "NGC 7023": "nebula",       # Iris Nebula
    "NGC 2070": "nebula",       # Tarantula Nebula
    "IC 2944": "nebula",        # Running Chicken Nebula
    "NGC 6231": "open_cluster",
    "NGC 2362": "open_cluster",
}

# Where Wikipedia's C-number to designation list differs from CALDWELL (none at present).
WIKIPEDIA_DEPARTURES = {}

# Names used instead of Wikipedia's, by object ID, only where Wikipedia's is unsuitable for a
# watch label. (Objects in RASC Finest NGC always keep the RASC name.)
CALDWELL_NAMES = {
    # Two names and Greek letters joined: "Double Cluster, h & chi Persei".
    "NGC 869/884": "Double Cluster",
    # "R CrA Nebula" abbreviates the star R Coronae Australis, which illuminates it.
    "NGC 6729": "R Coronae Australis Nebula",
    # "Theta Car Cluster" has a constellation abbreviation; this is IC 2602's usual name.
    "IC 2602": "Southern Pleiades",
}

# A Greek-letter abbreviation or catalog code left in a name needs a curated replacement.
ABBREVIATED_NAME = re.compile(
    r"\b(?:alf|bet|gam|del|eps|zet|eta|tet|the|iot|kap|lam|mu|nu|xi|omi|pi|rho|sig|tau|ups|"
    r"phi|chi|psi|ome)\b|\b[A-Z][A-Za-z]{0,2} ?\d+\b|\b[a-z]{2,3} [A-Z][a-z]{2}\b|\b[A-Z] [A-Z][a-z][A-Z]\b|[,&]")


def parse_sexagesimal(value, hours=False):
    sign = -1 if value.startswith("-") else 1
    parts = [float(part) for part in value.lstrip("+-").split(":")]
    degrees = sign * (parts[0] + parts[1] / 60 + parts[2] / 3600)
    return degrees * 15 if hours else degrees


def openngc_caldwell(ngc_csv, addendum_csv):
    """C number to the OpenNGC row (and designation) that carries it."""
    found = {}

    def add(number, entry):
        if number in found:
            raise ValueError(f"OpenNGC tags C{number} twice: "
                             f"{found[number]['id']} and {entry['id']}")
        found[number] = entry

    for row in csv.DictReader(ngc_csv.splitlines(), delimiter=";"):
        for token in row["Identifiers"].split(","):
            match = re.fullmatch(r"C (\d{3})", token.strip())
            if match:
                add(int(match.group(1)), {"id": openngc_designation(row["Name"]),
                                          "row": row})
    for row in csv.DictReader(addendum_csv.splitlines(), delimiter=";"):
        match = re.fullmatch(r"C(\d{3})", row["Name"])
        if match:
            add(int(match.group(1)), {"id": row["Name"], "row": row})
    return found


def check_caldwell(found):
    """Fail unless OpenNGC's mapping matches CALDWELL (apart from the departures)."""
    if sorted(CALDWELL) != list(range(1, 110)):
        raise ValueError("CALDWELL must hold exactly C1 to C109")
    if len(set(CALDWELL.values())) != 109:
        raise ValueError("CALDWELL maps two C numbers to one object")
    if set(CALDWELL_SPECIAL) != {n for n, i in found.items() if i["id"] == f"C{n:03d}"}:
        raise ValueError("The special Caldwell objects differ from the OpenNGC addendum")
    problems = []
    for number in range(1, 110):
        if number not in found:
            problems.append(f"C{number} missing from OpenNGC")
            continue
        ours = CALDWELL[number]
        if number in CALDWELL_SPECIAL:
            expected = f"C{number:03d}"
            if CALDWELL_SPECIAL[number][0] != ours:
                problems.append(f"C{number}: special object ID is not {ours}")
        else:
            expected = OPENNGC_DEPARTURES.get(number, ours)
        if found[number]["id"] != expected:
            problems.append(f"C{number}: OpenNGC has {found[number]['id']}, expected {expected}")
    extra = sorted(set(found) - set(range(1, 110)))
    if extra or problems:
        raise ValueError("OpenNGC disagrees with CALDWELL: " + "; ".join(
            problems + [f"unexpected C{n}" for n in extra]))


def check_caldwell_position(identifier, ours, openngc_row, limit_deg=0.5):
    """A wrong C-number mapping shows up as a position far from OpenNGC's (the largest
    legitimate difference, between the centers of extended nebulae, is about 0.2 degrees)."""
    a = {"ra": float(ours["ra_deg"]), "dec": float(ours["dec_deg"])}
    b = {"ra": parse_sexagesimal(openngc_row["RA"], hours=True),
         "dec": parse_sexagesimal(openngc_row["Dec"])}
    distance = math.degrees(angular_distance(a, b))
    if distance > limit_deg:
        raise ValueError(f"{identifier} is {distance:.2f} degrees from its OpenNGC position")


def simbad_tap(query):
    """Run an ADQL query on SIMBAD (POST, CSV), trying each endpoint in turn."""
    data = urllib.parse.urlencode({"REQUEST": "doQuery", "LANG": "ADQL",
                                   "FORMAT": "csv", "QUERY": query}).encode()
    errors = []
    for endpoint in SIMBAD_TAP:
        try:
            with urllib.request.urlopen(endpoint, data, timeout=90) as response:
                text = response.read().decode("utf-8")
            if not text.startswith("id,"):
                raise ValueError(f"unexpected response: {text[:80]!r}")
            return list(csv.DictReader(text.splitlines()))
        except (OSError, ValueError) as error:
            errors.append(f"{endpoint}: {error}")
    raise ValueError("SIMBAD is unreachable: " + "; ".join(errors))


def _squash(name):
    return re.sub(r"\s+", " ", name).strip().upper()


def simbad_positions(names):
    """J2000 (ra, dec) in degrees for each designation, keyed by the designation asked for.

    SIMBAD pads and canonicalizes identifiers ("NGC   188", "Cl Melotte   25"), so a
    designation SIMBAD may rewrite is looked up alone and must return exactly one object;
    NGC and IC designations come back unchanged and are matched ignoring whitespace."""
    result = {}
    plain = [name for name in names if re.fullmatch(r"(NGC|IC) \d+", name)]
    for start in range(0, len(plain), 40):
        batch = plain[start:start + 40]
        quoted = ", ".join(repr(name) for name in batch)
        rows = simbad_tap("SELECT i.id,b.main_id,b.ra,b.dec FROM basic b JOIN ident i "
                          f"ON i.oidref=b.oid WHERE i.id IN ({quoted})")
        wanted = {_squash(name): name for name in batch}
        for row in rows:
            name = wanted.get(_squash(row["id"]))
            if name and row["ra"] and name not in result:
                result[name] = (float(row["ra"]), float(row["dec"]))
    for name in names:
        if name in result:
            continue
        if name in plain:
            raise ValueError(f"SIMBAD has no position for {name}")
        rows = simbad_tap("SELECT i.id,b.main_id,b.ra,b.dec FROM basic b JOIN ident i "
                          f"ON i.oidref=b.oid WHERE i.id = {name!r}")
        if len(rows) != 1:
            raise ValueError(f"SIMBAD returned {len(rows)} objects for {name}")
        result[name] = (float(rows[0]["ra"]), float(rows[0]["dec"]))
    return result


def mean_direction(positions):
    """Unit-vector mean of (ra, dec) positions in degrees."""
    x = y = z = 0.0
    for ra, dec in positions:
        ra, dec = math.radians(ra), math.radians(dec)
        x += math.cos(dec) * math.cos(ra)
        y += math.cos(dec) * math.sin(ra)
        z += math.sin(dec)
    return (math.degrees(math.atan2(y, x)) % 360, math.degrees(math.atan2(z, math.hypot(x, y))))


# SIMBAD names of the four objects NGC 2000.0 lacks. The Double Cluster is the unit-vector
# mean of its two NGC clusters.
CALDWELL_SIMBAD = {
    9: ("Sh 2-155",), 14: ("NGC 869", "NGC 884"), 41: ("Mel 25",),
    99: ("NAME Coalsack Nebula",),
}

# Objects allowed to be more than 1 degree from SIMBAD's position for the same designation,
# with the largest separation accepted (very large objects whose catalogs pick different
# centers). Empty: every object agrees to within 1 degree.
SIMBAD_ALLOWANCE = {}


def check_against_simbad(rows, found, simbad):
    """Compare every row with SIMBAD; returns (degrees, C number, ID, OpenNGC MajAx in
    arcmin) for each object, largest first, and fails if one is far off."""
    report = []
    for number, row in enumerate(rows, 1):
        names = CALDWELL_SIMBAD.get(number, (row["id"],))
        ra, dec = mean_direction([simbad[name] for name in names])
        ours = {"ra": float(row["ra_deg"]), "dec": float(row["dec_deg"])}
        distance = math.degrees(angular_distance(ours, {"ra": ra, "dec": dec}))
        majax = found[number]["row"].get("MajAx") or ""
        report.append((distance, number, row["id"], majax))
    report.sort(reverse=True)
    for distance, number, identifier, majax in report:
        if distance > SIMBAD_ALLOWANCE.get(identifier, 1.0):
            raise ValueError(f"C{number} {identifier} is {distance:.2f} degrees from SIMBAD; "
                             "check the mapping or add it to SIMBAD_ALLOWANCE")
    return report


def _wiki_text(cell):
    cell = re.sub(r"<ref[^>]*/>", "", cell)
    cell = re.sub(r"<ref[^>]*>.*?</ref>", "", cell, flags=re.S)
    cell = re.sub(r"\{\{[^{}]*\}\}", "", cell)
    cell = re.sub(r"\[\[(?:[^\]|]*\|)?([^\]]*)\]\]", r"\1", cell)
    cell = re.sub(r"^\s*[\w-]+=\"[^\"]*\"[^|]*\|", "", cell)  # cell attributes
    return re.sub(r"\s+", " ", cell.replace("''", "").replace("&nbsp;", "")).strip()


def parse_wikipedia_caldwell(wikitext):
    """C number to (designation, common name) from the article's list table. The designation
    is NGC/IC (or the object's own ID); the common name is the displayed text, ASCII, or ''."""
    start = wikitext.index('{| class="wikitable sortable"')
    table = wikitext[start:wikitext.index("\n|}", start)]
    result = {}
    for row in re.split(r"\n\|-[^\n]*\n", table)[1:]:
        cells = [c for c in re.split(r"\n\|(?!\|)", "\n" + row.strip()) if c.strip()]
        if len(cells) < 3:
            continue
        number = int(re.search(r"C(\d+)", cells[0]).group(1))
        designations = re.findall(r"(?:NGC|IC) \d+|Sh2-155|Mel \d+", _wiki_text(cells[1]))
        if len(designations) == 2 and all(d.startswith("NGC ") for d in designations):
            designation = f"NGC {designations[0][4:]}/{designations[1][4:]}"
        elif designations:
            designation = designations[0]
        else:
            designation = f"C{number}" if _wiki_text(cells[1]) == "-" else ""
        if number in result:
            raise ValueError(f"Wikipedia lists C{number} twice")
        result[number] = (designation, re.sub(r"\s+", " ", ascii_name(_wiki_text(cells[2]))).strip())
    return result


def check_wikipedia(table):
    """Fail unless Wikipedia's C numbers and designations agree with CALDWELL."""
    problems = []
    if sorted(table) != list(range(1, 110)):
        problems.append("it does not list exactly C1 to C109")
    for number, (designation, _) in sorted(table.items()):
        expected = WIKIPEDIA_DEPARTURES.get(number, CALDWELL.get(number))
        if designation != expected:
            problems.append(f"C{number}: Wikipedia has {designation!r}, expected {expected!r}")
    if problems:
        raise ValueError("Wikipedia disagrees with CALDWELL: " + "; ".join(problems))


def caldwell(rasc_rows):
    """Rows for C1 to C109 (NGC/IC data by the same rule as RASC Finest NGC, so objects
    in both catalogs come out identical)."""
    print("Fetching Caldwell objects...")
    found = openngc_caldwell(*openngc_text())
    check_caldwell(found)
    wiki = parse_wikipedia_caldwell(download(WIKIPEDIA_CALDWELL).decode("utf-8"))
    check_wikipedia(wiki)
    rasc_names = {row["id"]: row["name"] for row in rasc_rows}
    parents = [CALDWELL[n] for n in range(1, 110) if n not in CALDWELL_SPECIAL]
    ngc = ngc_catalog_rows(parents, CALDWELL_TYPES)
    vmags = openngc_vmags()
    wanted = {name for number in range(1, 110)
              for name in CALDWELL_SIMBAD.get(number, (CALDWELL[number],))}
    simbad = simbad_positions(sorted(wanted))
    rows = []
    overrides, rasc_differs = [], []
    for number in range(1, 110):
        identifier = CALDWELL[number]
        row = found[number]["row"]
        if number in CALDWELL_SPECIAL:
            _, object_type = CALDWELL_SPECIAL[number]
            ra, dec = mean_direction([simbad[n] for n in CALDWELL_SIMBAD[number]])
            mag = float(row["V-Mag"]) if row["V-Mag"] else None
        else:
            data, mag = ngc[identifier]
            object_type = data["type"]
            ra, dec = data["ra"], data["dec"]
            if object_type == "other":
                raise ValueError(f"{identifier}: no type for NGC 2000.0 code {data['code']!r}")
        name = wiki[number][1]
        if identifier in CALDWELL_NAMES:
            name = CALDWELL_NAMES[identifier]
            overrides.append((identifier, wiki[number][1], name))
        if identifier in rasc_names:
            if rasc_names[identifier] != name and name:
                rasc_differs.append((identifier, rasc_names[identifier], name))
            name = rasc_names[identifier]
        name = name.strip()
        if ABBREVIATED_NAME.search(name):
            raise ValueError(f"{identifier}: name {name!r} looks abbreviated; curate it")
        if number not in CALDWELL_SPECIAL:
            check_caldwell_position(identifier, fixed_row(identifier, name, ra, dec), row)
        rows.append(fixed_row(identifier, name, ra, dec, mag, object_type=object_type))
    report = check_against_simbad(rows, found, simbad)
    print(f"Caldwell positions vs SIMBAD: max {report[0][0]:.3f} degrees; "
          "more than 0.1 degrees (OpenNGC size in arcmin):")
    for distance, number, identifier, majax in report:
        if distance > 0.1:
            print(f"  C{number} {identifier}: {distance:.3f} degrees (MajAx {majax or '?'})")
    for identifier, theirs, ours in overrides:
        print(f"  name override {identifier}: Wikipedia {theirs!r} -> {ours!r}")
    for identifier, rasc_name, wiki_name in rasc_differs:
        print(f"  RASC name kept for {identifier}: {rasc_name!r} (Wikipedia {wiki_name!r})")
    return rows


# OpenNGC types as ours. Dup and NonEx are not types: openngc_reduced() handles them.
OPENNGC_TYPES = {
    "*": "star", "Nova": "star", "**": "double_star", "*Ass": "asterism",
    "OCl": "open_cluster", "Cl+N": "open_cluster", "GCl": "globular_cluster",
    "G": "galaxy", "GPair": "galaxy", "GTrpl": "galaxy", "GGroup": "galaxy",
    "PN": "planetary_nebula", "Neb": "nebula", "HII": "nebula", "EmN": "nebula",
    "RfN": "nebula", "DrkN": "nebula", "SNR": "nebula", "Other": "other",
}

# The NGC (1 to 7840) and IC (1 to 5386) objects; OpenNGC's component entries are not listed.
NGC_IC_LIMITS = {"NGC": 7840, "IC": 5386}
NGC_IC_FIELDS = ("id", "same_as", "name", "ra_deg", "dec_deg", "mag", "type")


def openngc_reduced(ngc_csv):
    """One row per NGC/IC object in number order, NGC first.

    A duplicate entry (type Dup) is followed to the object it repeats, through its NGC column
    and otherwise its IC column. If that object is itself in the list the row holds only
    `same_as`, else it holds the object's data. Objects that do not exist (NonEx) are left out.
    The magnitude is V only and the name is the first of OpenNGC's common names.
    """
    by_name = {row["Name"]: row for row in csv.DictReader(ngc_csv.splitlines(), delimiter=";")}

    def listed(name):
        match = re.fullmatch(r"(NGC|IC)(\d{4})", name)
        if not match or not 1 <= int(match.group(2)) <= NGC_IC_LIMITS[match.group(1)]:
            return None
        return f"{match.group(1)} {int(match.group(2))}"

    def resolve(name):
        seen = set()
        while by_name[name]["Type"] == "Dup":
            seen.add(name)
            row = by_name[name]
            target = next((column + row[column] for column in ("NGC", "IC")
                           if row[column] and column + row[column] not in seen), None)
            if target not in by_name:
                raise ValueError(f"OpenNGC duplicate {name} has no usable target: {target}")
            name = target
        return name

    rows = []
    wanted = sorted((name for name in by_name if listed(name)),
                    key=lambda name: (not name.startswith("NGC"), name))
    for name in wanted:
        target = resolve(name)
        source = by_name[target]
        if source["Type"] == "NonEx":
            continue
        row = dict.fromkeys(NGC_IC_FIELDS, "")
        row["id"] = listed(name)
        if target != name and listed(target):
            row["same_as"] = listed(target)
        else:
            if source["Type"] not in OPENNGC_TYPES:
                raise ValueError(f"Unknown OpenNGC type {source['Type']!r} for {target}")
            common = ascii_name(source["Common names"].split(",")[0]).strip()
            row.update(
                name=common, type=OPENNGC_TYPES[source["Type"]],
                ra_deg=f"{parse_sexagesimal(source['RA'], hours=True):.5f}",
                dec_deg=f"{parse_sexagesimal(source['Dec']):.5f}",
                mag=f"{float(source['V-Mag']):.2f}" if source["V-Mag"] else "")
        rows.append(row)
    return rows


def write_openngc(rows):
    """catalogs/openngc.csv: the phone's NGC/IC data. It is not a registered catalog."""
    path = CATALOG_DIR / "openngc.csv"
    with path.open("w", encoding="utf-8", newline="") as output:
        output.write("# Read by tools/build_ngc.py; not a watch catalog (not in catalogs.json).\n"
                     "# source: OpenNGC v20260501, database_files/NGC.csv, reduced\n"
                     "# license: CC-BY-SA-4.0\n")
        writer = csv.DictWriter(output, fieldnames=NGC_IC_FIELDS, lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    print(f"Wrote {len(rows)} records to {path}")


def write_catalog(filename, title, short_title, source, license_name, rows, hidden=False,
                  hide_types=""):
    fields = ("id", "name", "ra_deg", "dec_deg", "pm_ra_mas_yr",
              "pm_dec_mas_yr", "mag", "type")
    if any("hide_type" in row for row in rows):
        fields += ("hide_type",)
    path = CATALOG_DIR / filename
    with path.open("w", encoding="utf-8", newline="") as output:
        # The catalog ID is permanent: it keys saved selections on the watch.
        output.write(f"# id: {path.stem}\n# title: {title}\n# short_title: {short_title}\n"
                     f"{'# default: hidden' + chr(10) if hidden else ''}"
                     f"{'# hide_types: ' + hide_types + chr(10) if hide_types else ''}"
                     f"# provider: fixed\n# source: {source}\n"
                     f"# license: {license_name}\n")
        writer = csv.DictWriter(output, fieldnames=fields, lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    print(f"Wrote {len(rows)} records to {path}")


def main():
    stars = bright_stars()
    objects = messier()
    finest_ngc = rasc_finest_ngc()
    caldwell_rows = caldwell(finest_ngc)
    areas = constellations()
    write_openngc(openngc_reduced(openngc_text()[0]))
    write_catalog(
        "brightest_stars.csv", "Brightest Stars", "Stars",
        "Yale BSC5 via NASA HEASARC; IAU WGSN stellar names",
        "BSC5 research use; IAU names CC BY", stars, hide_types="star",
    )
    write_catalog(
        "messier.csv", "Messier", "Messier",
        "NASA HEASARC Messier and NGC 2000.0 (NGC 5866 for M102); common names from OpenNGC and Wikipedia Messier object articles",
        "NGC 2000.0: Sky Publishing; OpenNGC CC-BY-SA-4.0; Wikipedia CC-BY-SA-4.0; scientific research only",
        apply_type_hiding(objects),
    )
    write_catalog(
        "rasc_finest_ngc.csv", "RASC Finest NGC", "Finest NGC",
        "RASC Finest NGC checklist; NASA HEASARC NGC 2000.0; common names from the RASC checklist and OpenNGC",
        "RASC observing-program list; NGC 2000.0: Sky Publishing; OpenNGC CC-BY-SA-4.0; scientific research only",
        apply_type_hiding(finest_ngc), hidden=True,
    )
    write_catalog(
        "caldwell.csv", "Caldwell", "Caldwell",
        "Caldwell list: Moore 1995 via OpenNGC and Wikipedia; NASA HEASARC NGC 2000.0; "
        "SIMBAD (CDS) for 4 positions",
        "NGC 2000.0: Sky Publishing; OpenNGC and Wikipedia CC-BY-SA-4.0; scientific research only",
        apply_type_hiding(caldwell_rows), hidden=True,
    )
    write_catalog(
        "constellations.csv", "IAU Constellations", "Constellations",
        "IAU boundaries, Davenhall and Leggett 1989 CDS VI/49; IAU names via Astropy",
        "CDS distribution; Astropy BSD-3-Clause", areas, hidden=True,
        hide_types="constellation",
    )


if __name__ == "__main__":
    main()
