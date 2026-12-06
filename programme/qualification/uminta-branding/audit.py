#!/usr/bin/env python3
"""Read-only inventory of donor branding in tracked active source. No network."""
import collections
import pathlib
import re
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[3]
PATTERN = re.compile(
    r"aurzola|auzv|denzuve|dzuv|taocoin|taox|\\btao\\b|tao_|"
    r"europa|europazeus|princeps|principes|duprezo|sestovi|asveru|numoneta",
    re.IGNORECASE,
)
def category(path):
    if "/qt/locale/" in path or path.endswith(".ts"):
        return "translation"
    if "/test/" in path or "/tests/" in path or "/test_framework/" in path:
        return "test"
    if path.endswith((".md", ".txt", ".rst")):
        return "documentation"
    return "source/resource"

def main():
    tracked = subprocess.check_output(["git", "ls-files", "-z", "--", "core"], cwd=ROOT)
    counts = collections.Counter()
    paths = []
    for item in tracked.split(b"\0"):
        if not item:
            continue
        name = item.decode("utf-8", "surrogateescape")
        data = (ROOT / name).read_bytes()
        filename = bool(PATTERN.search(name))
        lines = [] if b"\0" in data else [
            n for n, line in enumerate(data.decode("utf-8", "replace").splitlines(), 1)
            if PATTERN.search(line)
        ]
        if filename or lines:
            kind = category(name)
            counts[kind] += 1
            paths.append((kind, name, filename, lines))
    print("ACTIVE CORE BRANDING INVENTORY (matches require classification)")
    for kind, name, filename, lines in paths:
        print(f"{kind}: {name}: path={int(filename)} lines={len(lines)} "
              f"locations={','.join(map(str, lines))}")
    print("TOTAL MATCHING FILES:", len(paths))
    for kind, count in sorted(counts.items()):
        print(f"{kind}: {count}")
    print("Includes attribution, technical compatibility, fixtures and stale branding.")
    print("No source files changed. Historical archives excluded.")

if __name__ == "__main__":
    main()
