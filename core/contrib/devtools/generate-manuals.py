#!/usr/bin/env python3
# Copyright (c) 2026 The XNUVA Blockchain Project
# Distributed under the MIT software license, see COPYING.
"""Generate candidate section-1 reference manuals from exact native binaries."""
import argparse
import hashlib
import json
import os
import pathlib
import re
import subprocess

ROLES = ("launcher", "daemon", "cli", "gui", "wallet", "transaction", "utility")

def literal(line):
    # Prevent executable roff requests, interpolation and escape injection.
    line = line.replace("\\", r"\e").replace("-", r"\-")
    return r"\&" + line if line.startswith((".", "'")) else line

def capture(binary, arg):
    env = dict(os.environ, LC_ALL="C", QT_QPA_PLATFORM="minimal")
    result = subprocess.run([str(binary), arg], env=env, check=True,
                            capture_output=True, text=True, timeout=30)
    if not result.stdout.strip():
        raise ValueError(f"{binary.name}: empty {arg} output")
    return result.stdout

def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()

def generate(manifest, bindir, output, roles):
    identity = json.loads(manifest.read_text(encoding="utf-8"))
    if identity.get("schema_version") != 1:
        raise ValueError("unsupported identity schema")
    names = [identity["executables"][role] for role in roles]
    if len(set(names)) != len(names) or any(not re.fullmatch(r"[a-z][a-z0-9-]*", n) for n in names):
        raise ValueError("invalid executable names")
    project = identity["project_name"]
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 ._-]*", project):
        raise ValueError("invalid project identity")
    if output.exists() or output.is_symlink():
        raise FileExistsError("choose a new staging directory")
    records = []
    pages = {}
    for name in names:
        binary = (bindir / name).resolve(strict=True)
        if not binary.is_file() or not os.access(binary, os.X_OK):
            raise ValueError(f"not executable: {binary}")
        before = digest(binary)
        version = capture(binary, "--version")
        help_text = capture(binary, "--help")
        if project.casefold() not in version.splitlines()[0].casefold():
            raise ValueError(f"{name}: version identity mismatch")
        if before != digest(binary):
            raise ValueError(f"{name}: executable changed during capture")
        for value in (version, help_text):
            if any(ord(ch) < 32 and ch not in "\n\t" for ch in value):
                raise ValueError(f"{name}: unsupported control characters")
        pages[name + ".1"] = (
            f'.TH "{name.upper()}" "1"\n.SH NAME\n{literal(name)} \\- {project} command reference\n'
            ".SH DESCRIPTION\n.nf\n" + "\n".join(map(literal, help_text.splitlines())) +
            "\n.fi\n.SH VERSION AND ATTRIBUTION\n.nf\n" +
            "\n".join(map(literal, version.splitlines())) + "\n.fi\n")
        records.append({"name": name, "sha256": before, "version": version.splitlines()[0]})
    # All commands must succeed before a staging directory is published.
    output.mkdir()
    try:
        for name, page in pages.items():
            with (output / name).open("x", encoding="utf-8") as f:
                f.write(page)
        with (output / "manual-evidence.json").open("x", encoding="utf-8") as f:
            json.dump({"schema": 1, "status": "candidate-review-required", "binaries": records}, f, indent=2)
            f.write("\n")
    except Exception:
        # Leave incomplete output visibly incomplete; never delete operator files.
        raise

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--manifest", required=True, type=pathlib.Path)
    p.add_argument("--bin-dir", required=True, type=pathlib.Path)
    p.add_argument("--output-dir", required=True, type=pathlib.Path)
    p.add_argument("--role", choices=ROLES, action="append")
    a = p.parse_args()
    try:
        generate(a.manifest, a.bin_dir, a.output_dir, a.role or ROLES)
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as exc:
        p.exit(1, str(exc) + "\n")

if __name__ == "__main__":
    main()
