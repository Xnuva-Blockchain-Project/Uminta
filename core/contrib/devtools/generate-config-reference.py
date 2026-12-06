#!/usr/bin/env python3
# Copyright (c) 2026 The XNUVA Blockchain Project
# Distributed under the MIT software license, see COPYING.
"""Generate a commented configuration reference from a reviewed local daemon."""
import argparse
import os
import pathlib
import subprocess

def generate(binary, output):
    binary = pathlib.Path(binary).resolve(strict=True)
    output = pathlib.Path(output)
    if not binary.is_file() or not os.access(binary, os.X_OK):
        raise ValueError("daemon must be an executable file")
    if output.name != "aurzola.conf.example":
        raise ValueError("output must be named aurzola.conf.example")
    env = dict(os.environ, LC_ALL="C")
    # Help/version only; do not start a node or pass operator configuration.
    version = subprocess.run([str(binary), "--version"], env=env, check=True,
                             capture_output=True, text=True, timeout=30).stdout
    if not version.strip() or "aurzola" not in version.casefold():
        raise ValueError("executable did not identify itself as Aurzola")
    help_text = subprocess.run([str(binary), "--help"], env=env, check=True,
                               capture_output=True, text=True, timeout=30).stdout
    if not help_text.strip() or "-datadir" not in help_text or "-conf" not in help_text:
        raise ValueError("unexpected or empty daemon help")
    # Every line is a comment. Never infer active configuration from help.
    with output.open("x", encoding="utf-8") as f:
        f.write("# Aurzola configuration reference; no settings enabled.\n")
        f.write("# Generated from the supplied executable; review before use.\n")
        for line in (version + "\n" + help_text).splitlines():
            f.write("# " + line + "\n")

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--daemon", required=True, type=pathlib.Path)
    p.add_argument("--output", required=True, type=pathlib.Path)
    args = p.parse_args()
    try:
        generate(args.daemon, args.output)
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        p.exit(1, str(exc) + "\n")

if __name__ == "__main__":
    main()
