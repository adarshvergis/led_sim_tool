#!/usr/bin/env python3
"""Per-function coverage of src/ after `make coverage`.

Usage: python scripts/coverage.py BUILD_DIR   (run from the repository root)

Runs gcov (JSON output) on every .gcno under BUILD_DIR. A function counts as
executed when any copy of it ran: the app sources are compiled into the test
binary by the test files that #include them, and the white-box shims in
tests/wb compile second copies of DSP files with public names prefixed
`wbcopy_`. Functions and lines are merged per source file across all copies.

Prints a table of line and function coverage per file, then every function
in src/ that never ran. Exits 1 if there is one, so `make coverage` fails.
"""

import json
import os
import subprocess
import sys
from collections import defaultdict

ROOT = os.getcwd()
SHIM_PREFIX = "wbcopy_"


def src_path(path):
    """The repository-relative path of a gcov 'file' entry, or None."""
    full = os.path.normpath(os.path.join(ROOT, path))
    rel = os.path.relpath(full, ROOT).replace(os.sep, "/")
    return rel if rel.startswith("src/") else None


def gcov_json(note):
    """gcov's JSON documents for one .gcno (counts are zero without a .gcda)."""
    out = subprocess.run(
        ["gcov", "--json-format", "--stdout", "--demangled-names", note],
        cwd=ROOT, capture_output=True, text=True, check=False).stdout
    docs = []
    for line in out.splitlines():
        line = line.strip()
        if line.startswith("{"):
            docs.append(json.loads(line))
    return docs


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    build = sys.argv[1]
    notes = [os.path.join(d, f) for d, _, fs in os.walk(build) for f in fs if f.endswith(".gcno")]
    if not notes:
        sys.exit(f"no .gcno files under {build}: run `make coverage`")

    funcs = defaultdict(dict)    # file -> function -> (start line, times run)
    lines = defaultdict(dict)    # file -> line -> times run
    for note in sorted(notes):
        for doc in gcov_json(note):
            for f in doc.get("files", []):
                path = src_path(f["file"])
                if not path:
                    continue
                for fn in f.get("functions", []):
                    name = fn.get("demangled_name") or fn["name"]
                    if name.startswith(SHIM_PREFIX):
                        name = name[len(SHIM_PREFIX):]
                    start, runs = funcs[path].get(name, (fn["start_line"], 0))
                    funcs[path][name] = (start, runs + fn["execution_count"])
                for ln in f.get("lines", []):
                    n = ln["line_number"]
                    lines[path][n] = lines[path].get(n, 0) + ln["count"]

    missed = []
    print(f"{'file':40} {'lines':>16} {'functions':>16}")
    tot = [0, 0, 0, 0]
    for path in sorted(funcs.keys() | lines.keys()):
        lr = sum(1 for c in lines[path].values() if c)
        lt = len(lines[path])
        fr = sum(1 for _, c in funcs[path].values() if c)
        ft = len(funcs[path])
        tot = [tot[0] + lr, tot[1] + lt, tot[2] + fr, tot[3] + ft]
        print(f"{path:40} {lr:6}/{lt:<5} {100.0 * lr / max(lt, 1):3.0f}% "
              f"{fr:6}/{ft:<5} {100.0 * fr / max(ft, 1):3.0f}%")
        for name, (start, runs) in sorted(funcs[path].items(), key=lambda kv: kv[1][0]):
            if not runs:
                missed.append(f"{path}:{start}: {name}")
    print(f"{'total':40} {tot[0]:6}/{tot[1]:<5} {100.0 * tot[0] / max(tot[1], 1):3.0f}% "
          f"{tot[2]:6}/{tot[3]:<5} {100.0 * tot[2] / max(tot[3], 1):3.0f}%")

    if missed:
        print("\nfunctions never executed:")
        for m in missed:
            print("  " + m)
        return 1
    print("\nevery function in src/ was executed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
