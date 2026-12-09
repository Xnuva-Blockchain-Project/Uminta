#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Refresh the native miner's local recovery observation, without mining or RPC writes."""
import argparse
import base64
import contextlib
import fcntl
import http.client
import json
import os
from pathlib import Path
import re
import shlex
import stat
import subprocess
import sys
import tempfile
import time

GENESIS = "2747cbcdc7fe738c13bb2aa2c317a2bc947710dc338a12fbdb5608b6ed5ee6e4"
HEX = re.compile(r"[0-9a-f]{64}")
ALLOWED_ARGS = {"-datadir", "-rpcport", "-rpccookiefile"}

# Bound a successful refresh to 40 seconds including both hosts. With a
# non-overlapping 30-second idle gap, even consecutive worst-case
# successful refreshes renew a 120-second lease in time (40+30+40=110).
DEADLINE = None

def remaining(cap):
    if DEADLINE is None:
        return cap
    left = DEADLINE - time.monotonic()
    if left <= 0:
        raise TimeoutError("Recovery observation deadline exceeded")
    return min(cap, left)

def command(argv, *, input_text=None, timeout=8):
    return subprocess.run(argv, input=input_text, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          check=True, timeout=remaining(timeout)).stdout

def private_file(path):
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    try:
        st = os.fstat(fd)
        if (not stat.S_ISREG(st.st_mode) or st.st_uid != os.geteuid()
                or stat.S_IMODE(st.st_mode) & 0o077 or st.st_nlink != 1):
            raise ValueError("Not a private node-owned regular file")
        return os.read(fd, 1024)
    finally:
        os.close(fd)

def listener_identity(port):
    # Linux founding-infrastructure helper. Verify the actual listening
    # process, not just the SSH machine ID or an RPC response.
    rows = command(["ss", "-H", "-ltnp", f"sport = :{port}"]).splitlines()
    # A normal node may also listen on IPv6 loopback. All listeners on
    # this port must be private and belong to the same process.
    if not rows:
        raise ValueError("Expected a local RPC listener")
    pids = set()
    has_ipv4 = False
    for row in rows:
        fields = row.split()
        if len(fields) < 6 or fields[3] not in (
                f"127.0.0.1:{port}", f"[::1]:{port}", f"::1:{port}"):
            raise ValueError("RPC listener is not private loopback")
        has_ipv4 |= fields[3] == f"127.0.0.1:{port}"
        row_pids = set(re.findall(r"\bpid=(\d+)", row))
        if len(row_pids) != 1:
            raise ValueError("Cannot identify RPC server process")
        pids.update(row_pids)
    if not has_ipv4 or len(pids) != 1:
        raise ValueError("Expected one node process serving IPv4 loopback")
    pid = next(iter(pids))
    proc = Path("/proc") / pid
    executable = (proc / "exe").resolve(strict=True)
    if proc.stat().st_uid != os.geteuid() or executable.name not in ("umintad", "uminta-qt"):
        raise ValueError("RPC listener is not the local Uminta node account/process")
    # Field 22 (starttime), after the possibly spaced process name.
    start = (proc / "stat").read_text().rsplit(")", 1)[1].split()[19]
    boot = Path("/proc/sys/kernel/random/boot_id").read_text().strip()
    return f"{boot}:{pid}:{start}"

def rpc_command(cli, options):
    # Keep CLI argument for compatibility with the operator command, but do
    # not execute it or read any CLI configuration for corroboration.
    if not Path(cli).is_absolute():
        raise ValueError("CLI must be an absolute path")
    settings = {}
    for option in options:
        key, sep, value = option.partition("=")
        if key not in ALLOWED_ARGS or not sep or not value or key in settings:
            raise ValueError("Use explicit datadir/port/cookie; config is not read")
        settings[key] = value
    directory = Path(settings["-datadir"]).resolve(strict=True)
    port = int(settings.get("-rpcport", "28341"))
    if not 1 <= port <= 65535:
        raise ValueError("Invalid local RPC port")
    cookie = Path(settings.get("-rpccookiefile", ".cookie"))
    if not cookie.is_absolute():
        cookie = directory / cookie
    raw = private_file(cookie).strip()
    if not re.fullmatch(rb"__cookie__:[0-9a-fA-F]{64}", raw):
        raise ValueError("Invalid native RPC cookie")
    identity = listener_identity(port)
    return port, raw, identity

def rpc(base, method, *args):
    port, cookie, identity = base
    if listener_identity(port) != identity:
        raise ValueError("RPC listener changed")
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=remaining(4))
    try:
        conn.request("POST", "/", json.dumps({"jsonrpc": "2.0", "id": 1,
                     "method": method, "params": list(args)}),
                     {"Authorization": "Basic " + base64.b64encode(cookie).decode("ascii"),
                      "Content-Type": "application/json"})
        response = conn.getresponse()
        if response.status != 200:
            raise ValueError("Local cookie-authenticated RPC failed")
        result = json.loads(response.read(2_000_000))
        if result.get("error") is not None or result.get("id") != 1:
            raise ValueError("Read-only RPC failed")
        if listener_identity(port) != identity:
            raise ValueError("RPC listener changed")
        return result["result"]
    finally:
        conn.close()

@contextlib.contextmanager
def publication_lock(directory, *, revoke=False):
    # flock is shared with the Linux native reader. No lock is held during
    # network observations, only publication/revocation or native admission.
    fd = os.open(directory / "uminta-recovery.lock",
                 os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW | os.O_NONBLOCK, 0o600)
    try:
        st = os.fstat(fd)
        if (not stat.S_ISREG(st.st_mode) or st.st_uid != os.geteuid()
                or stat.S_IMODE(st.st_mode) & 0o077 or st.st_nlink != 1):
            raise ValueError("Unsafe observation lock")
        # Normal publication shares the global refresh deadline. A failed
        # refresh still attempts revocation even after that deadline. Never
        # wait indefinitely on an in-flight native admission.
        revoke_deadline = time.monotonic() + 5 if revoke else None
        while True:
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                break
            except BlockingIOError:
                if revoke:
                    if time.monotonic() >= revoke_deadline:
                        raise TimeoutError("Admission in flight; existing observation will expire")
                    time.sleep(0.05)
                else:
                    time.sleep(remaining(0.05))
        yield
    finally:
        os.close(fd)

def snapshot(base):
    genesis = rpc(base, "getblockhash", 0)
    state = rpc(base, "getchainstates")
    info = rpc(base, "getblockchaininfo")
    tips = rpc(base, "getchaintips")
    states = state["chainstates"]
    if genesis != GENESIS or info["chain"] != "main" or len(states) != 1:
        raise ValueError("Incorrect network or multiple chainstates")
    active = states[0]
    height, block = active["blocks"], active["bestblockhash"]
    if (type(height) is not int or height <= 0 or not HEX.fullmatch(block)
            or active["validated"] is not True or state["headers"] != height
            or info["headers"] != height or info["blocks"] != height
            or info["bestblockhash"] != block):
        raise ValueError("Node is not at one fully validated matching tip")
    if sum(t["status"] == "active" and t["hash"] == block
           and t["height"] == height for t in tips) != 1:
        raise ValueError("Active chain changed during observation")
    if any(t["status"] in ("headers-only", "valid-headers", "unknown")
           and t["height"] >= height for t in tips):
        raise ValueError("Pending competing history")
    # Recheck following the multi-RPC observation. IBD can be true because
    # of tip age alone; native recovery independently checks its exact cause.
    final = rpc(base, "getchainstates")
    if (final["headers"] != height or len(final["chainstates"]) != 1
            or final["chainstates"][0]["validated"] is not True
            or final["chainstates"][0]["blocks"] != height
            or final["chainstates"][0]["bestblockhash"] != block):
        raise ValueError("Chainstate changed during observation")
    machine = Path("/etc/machine-id").read_text().strip()
    if not re.fullmatch(r"[0-9a-f]{32}", machine):
        raise ValueError("Missing independent machine identity")
    return {"genesis": genesis, "height": height, "hash": block,
            "chainwork": info["chainwork"], "machine": machine,
            "listener": base[2]}

def parse():
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest="mode", required=True)
    obs = sub.add_parser("observe")
    obs.add_argument("--cli", required=True)
    obs.add_argument("--rpc-arg", action="append", default=[])
    feed = sub.add_parser("refresh")
    feed.add_argument("--local-cli", required=True)
    feed.add_argument("--datadir", type=Path, required=True,
                      help="Local mainnet data directory, owned by the node account")
    feed.add_argument("--local-rpc-arg", action="append", default=[])
    feed.add_argument("--ssh-host", required=True,
                      help="Existing SSH alias with pinned host key")
    feed.add_argument("--remote-cli", required=True)
    feed.add_argument("--remote-rpc-arg", action="append", default=[])
    return p.parse_args()

def refresh(args):
    global DEADLINE
    DEADLINE = time.monotonic() + 40
    # Mainnet GetDataDirNet is the base datadir. Never write outside it.
    if not args.datadir.is_absolute():
        raise ValueError("Use an absolute local mainnet data directory")
    directory = args.datadir.resolve(strict=True)
    st = directory.stat()
    if (not stat.S_ISDIR(st.st_mode) or st.st_uid != os.geteuid()
            or stat.S_IMODE(st.st_mode) & 0o077):
        raise ValueError("Run as the node account with a private data directory")
    output = directory / "uminta-recovery-parent"
    try:
        if any(x.startswith("-datadir=") for x in args.local_rpc_arg):
            raise ValueError("Specify local data directory only with --datadir")
        if not re.fullmatch(r"[A-Za-z0-9_.@-]+", args.ssh_host) or args.ssh_host.startswith("-"):
            raise ValueError("Use an existing SSH host alias")
        # Validate remote arguments on the remote host, never on this host.
        observed_at = int(time.time())
        local = rpc_command(args.local_cli, ["-datadir=" + str(directory), *args.local_rpc_arg])
        remote_args = ["python3", "-", "observe", "--cli", args.remote_cli,
                       *["--rpc-arg=" + x for x in args.remote_rpc_arg]]
        remote = json.loads(command(
            ["ssh", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes",
             "-o", "ConnectTimeout=5", "-o", "ClearAllForwardings=yes",
             args.ssh_host, shlex.join(remote_args)],
            input_text=Path(__file__).read_text(), timeout=20))
        here = snapshot(local)
        if (here["machine"] == remote["machine"] or here["listener"] == remote["listener"] or
                any(here[k] != remote[k] for k in ("genesis", "height", "hash", "chainwork"))):
            raise ValueError("Independent node did not corroborate the exact parent")
        now = int(time.time())
        if now < observed_at or now - observed_at > 40:
            raise ValueError("Observation too old before publication")
        # Write to an exclusive private temporary file, then replace atomically.
        fd, tmp = tempfile.mkstemp(prefix=".uminta-recovery-", dir=directory)
        try:
            with os.fdopen(fd, "w") as f:
                f.write(f"{observed_at} {here['height']} {here['hash']}\n")
                f.flush()
                os.fsync(f.fileno())
            with publication_lock(directory):
                remaining(40)
                if not 0 <= int(time.time()) - observed_at <= 40:
                    raise ValueError("Observation expired while waiting to publish")
                os.replace(tmp, output)
        finally:
            Path(tmp).unlink(missing_ok=True)
        print(f"Corroborated height {here['height']} {here['hash']}")
    except Exception:
        # An explicit failed refresh revokes old evidence immediately.
        with publication_lock(directory, revoke=True):
            output.unlink(missing_ok=True)
        raise

def main():
    args = parse()
    try:
        if args.mode == "observe":
            print(json.dumps(snapshot(rpc_command(args.cli, args.rpc_arg))))
        else:
            refresh(args)
    except (OSError, ValueError, KeyError, TypeError, http.client.HTTPException, subprocess.SubprocessError) as exc:
        # Do not print raw SSH/RPC stderr, authentication material or machine IDs.
        print(f"Recovery observation unavailable ({type(exc).__name__})", file=sys.stderr)
        return 1
    return 0

if __name__ == "__main__":
    sys.exit(main())
