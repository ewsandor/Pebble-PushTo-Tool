#!/usr/bin/env python3
"""Append CelesTrak GP element sets to a Markdown table in a GitHub issue body (issue #123).

CelesTrak serves only the current element set, so the history for the element-age refit has to
be collected as it is published. Each run fetches the current set of every satellite in
SATELLITES and adds a row for each EPOCH not yet in the table. The table sits between two HTML
comment markers; text outside them is left alone. A row keeps every field SGP4 needs at the
precision CelesTrak publishes, so `--export` can rebuild the OMM JSON for tools/measure_satellite_age_error.py.

  collect_satellite_elements.py update ISSUE_BODY.md --out NEW_BODY.md
  collect_satellite_elements.py export ISSUE_BODY.md --out DIR     (one JSON file per satellite)

Only the Python standard library is used. Query: https://celestrak.org/NORAD/elements/gp.php?CATNR=<n>&FORMAT=json
(one request per satellite per run, twice a day: within CelesTrak's rule of one request per data update).
"""
import argparse
import json
import re
import sys
import urllib.request
from pathlib import Path

SATELLITES = [(25544, "ISS"), (20580, "Hubble"), (44909, "RS-44"), (7530, "AO-7"), (60133, "GOES 19")]
URL = "https://celestrak.org/NORAD/elements/gp.php?CATNR=%d&FORMAT=json"
BEGIN = "<!-- satellite-elements:begin -->"
END = "<!-- satellite-elements:end -->"
# GitHub caps an issue body at 65536 characters; stop adding rows well before that.
MAX_BODY = 62000
FIELDS = ["NORAD_CAT_ID", "EPOCH", "MEAN_MOTION", "ECCENTRICITY", "INCLINATION", "RA_OF_ASC_NODE",
          "ARG_OF_PERICENTER", "MEAN_ANOMALY", "BSTAR", "MEAN_MOTION_DOT", "MEAN_MOTION_DDOT",
          "REV_AT_EPOCH", "ELEMENT_SET_NO"]
HEADER = ("| Satellite | " + " | ".join(f.lower() for f in FIELDS) + " | fetched (UTC) |\n"
          "|---|" + "---|" * (len(FIELDS) + 1))
ROW_RE = re.compile(r"^\|\s*(.+?)\s*\|\s*(\d+)\s*\|")


def fetch(norad, opener=urllib.request.urlopen):
    """The current OMM record of one satellite (a dict), or None when CelesTrak has none."""
    with opener(URL % norad, timeout=30) as response:
        data = json.load(response)
    return data[0] if isinstance(data, list) and data else None


def row(name, record, fetched):
    cells = [str(record[f]) for f in FIELDS]
    return "| %s | %s | %s |" % (name, " | ".join(cells), fetched)


def split_body(body):
    """(before, table lines, after); the section is created when the markers are missing."""
    if BEGIN in body and END in body:
        before, rest = body.split(BEGIN, 1)
        inner, after = rest.split(END, 1)
    else:
        before, inner, after = body.rstrip() + "\n\n## Collected element sets\n\n", "", "\n"
    lines = [ln for ln in inner.strip().splitlines() if ln.startswith("|")]
    return before, lines[2:], after


def known(lines):
    """Set of (norad, epoch) already in the table."""
    seen = set()
    for ln in lines:
        cells = [c.strip() for c in ln.strip("|").split("|")]
        if len(cells) > 2:
            seen.add((cells[1], cells[2]))
    return seen


def update(body, records, fetched):
    """The new body, with a row for every (satellite, epoch) in records that is not yet there."""
    before, lines, after = split_body(body)
    seen = known(lines)
    added = 0
    for name, record in records:
        key = (str(record["NORAD_CAT_ID"]), str(record["EPOCH"]))
        if key in seen:
            continue
        candidate = row(name, record, fetched)
        if len(body) + added + len(candidate) + 1 > MAX_BODY:
            print("body limit reached; not adding %s" % name, file=sys.stderr)
            continue
        lines.append(candidate)
        seen.add(key)
        added += len(candidate) + 1
    table = "\n".join([HEADER] + lines)
    return "%s%s\n%s\n%s%s" % (before, BEGIN, table, END, after), len(lines)


def export(body):
    """OMM-like dicts per NORAD number from the table rows."""
    _, lines, _ = split_body(body)
    out = {}
    for ln in lines:
        cells = [c.strip() for c in ln.strip("|").split("|")]
        record = dict(zip(FIELDS, cells[1:1 + len(FIELDS)]))
        record["OBJECT_NAME"] = cells[0]
        out.setdefault(record["NORAD_CAT_ID"], []).append(record)
    return out


def main(argv=None, opener=urllib.request.urlopen, now=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("mode", choices=["update", "export"])
    parser.add_argument("body", type=Path, help="issue body as Markdown")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args(argv)
    body = args.body.read_text(encoding="utf-8")
    if args.mode == "export":
        args.out.mkdir(parents=True, exist_ok=True)
        for norad, records in export(body).items():
            (args.out / ("elements_%s.json" % norad)).write_text(json.dumps(records, indent=1) + "\n")
        return 0
    import datetime
    stamp = (now or datetime.datetime.now(datetime.timezone.utc)).strftime("%Y-%m-%d %H:%M")
    records, failed = [], 0
    for norad, name in SATELLITES:
        try:
            record = fetch(norad, opener)
        except Exception as error:  # a network or parse failure must not drop the other satellites
            print("CATNR=%d failed: %s" % (norad, error), file=sys.stderr)
            failed += 1
            continue
        if record is None:
            print("CATNR=%d: no data" % norad, file=sys.stderr)
            failed += 1
        else:
            records.append((name, record))
    new_body, count = update(body, records, stamp)
    args.out.write_text(new_body, encoding="utf-8")
    print("rows: %d, fetch failures: %d" % (count, failed))
    return 1 if failed == len(SATELLITES) else 0


if __name__ == "__main__":
    sys.exit(main())
