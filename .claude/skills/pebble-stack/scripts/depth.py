#!/usr/bin/env python3
"""Worst-case stack depth from GCC -fcallgraph-info=su output (.ci files).

Usage:
  depth.py [--platform basalt] [--leaf NAME ...] [--build build] ROOT...

Reads the per-file .ci files the SDK build leaves in build/src (non-LTO, debug)
or the single build/<platform>/pebble-app.elf.ltrans0.ltrans.ci (LTO, release).
For each ROOT function prints the deepest chain overall and, for each --leaf,
the deepest chain that reaches it. Leaves default to resource_load_byte_range
and __indirect_call (the ephemeris read callback, catalog_resource_read, runs
there and adds its own small frame before the syscall). Frames of SDK, libm and
firmware functions are unknown and counted as 0, so the results are a lower
bound for the app's share; PebbleOS adds several hundred bytes on top.
"""
import argparse, functools, glob, os, re, sys

SUFFIX = {'gabbro': 44, 'flint': 45, 'emery': 46, 'diorite': 47, 'chalk': 48, 'basalt': 49}

def load(files):
    nodes, edges = {}, {}
    for path in files:
        text = open(path, errors='replace').read()
        for m in re.finditer(r'node: \{ title: "([^"]+)" label: "([^"]*)"', text):
            title, label = m.groups()
            size = re.search(r'\\n(\d+) bytes', label)
            if size:
                nodes[title] = int(size.group(1))
            else:
                nodes.setdefault(title, None)
        for m in re.finditer(r'edge: \{ sourcename: "([^"]+)" targetname: "([^"]+)"', text):
            edges.setdefault(m.group(1), set()).add(m.group(2))
    defined = {}
    for title, size in nodes.items():
        if size is not None:
            defined.setdefault(short(title), title)
    return nodes, edges, defined

def short(title):
    return title.split(':')[-1]

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--platform', default='basalt', choices=sorted(SUFFIX))
    ap.add_argument('--build', default='build')
    ap.add_argument('--leaf', action='append')
    ap.add_argument('roots', nargs='+')
    args = ap.parse_args()
    lto = glob.glob(os.path.join(args.build, args.platform, '*.ltrans*.ci'))
    files = lto or glob.glob(os.path.join(args.build, 'src', '**', '*.%d.ci' % SUFFIX[args.platform]),
                             recursive=True)
    if not files:
        sys.exit('No .ci files; build with -fstack-usage -fcallgraph-info=su (see SKILL.md).')
    nodes, edges, defined = load(files)
    resolve = lambda n: n if nodes.get(n) is not None else defined.get(short(n), n)
    size = lambda n: nodes.get(n) or 0
    print('Source: %s (%d file%s)' % ('LTO' if lto else 'per-file', len(files), 's' * (len(files) > 1)))

    @functools.lru_cache(None)
    def deepest(node, leaf, stack=frozenset()):
        node = resolve(node)
        if leaf and short(node) == leaf:
            return (0, (leaf,))
        if node in stack:
            return None if leaf else (0, (short(node) + ' (recursion)',))
        best = None if leaf else (0, ())
        for child in edges.get(node, ()):
            result = deepest(child, leaf, stack | {node})
            if result and (best is None or result[0] > best[0]):
                best = result
        if best is None:
            return None
        return (size(node) + best[0], ('%s(%d)' % (short(node), size(node)),) + best[1])

    for leaf in [None] + (args.leaf or ['resource_load_byte_range', '__indirect_call']):
        print('\n== deepest %s' % ('chain' if leaf is None else 'chain to ' + leaf))
        for root in args.roots:
            if root not in defined:
                print('%-22s not found (inlined or misspelled)' % root)
                continue
            result = deepest(defined[root], leaf)
            if result:
                print('%-22s %5d B  %s' % (root, result[0], ' > '.join(result[1])))

if __name__ == '__main__':
    main()
