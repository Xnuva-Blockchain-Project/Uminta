#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Isolated process interruption at a real partial LevelDB chainstate write.
# Reuse existing GUI chain and authenticated commitments. No new blocks.
set -euo pipefail
umask 077
BUILD="$(realpath -e "$1")"
GUI="$(realpath -e "$2")"
RECOVERY="$(realpath -e "$3")"
[[ "$GUI" == "$HOME"/uminta-gui-u06.* && "$(dirname "$GUI")" == "$HOME" ]]
[[ "$RECOVERY" == "$HOME"/uminta-gui-rpc-recovery.* && "$(dirname "$RECOVERY")" == "$HOME" ]]
for p in uminta-qt umintad; do
    if pgrep -x "$p" >/dev/null; then
        echo "An Uminta process is running; refusing to copy qualification chain." >&2
        exit 1
    fi
done
for flag in ENABLE_IPC XNUVA_NATIVE_CPU_MINING XNUVA_ENABLE_RANDOMX XNUVA_ENABLE_QUANTUMSHIELD ENABLE_WALLET BUILD_GUI BUILD_TESTS; do
    grep -Fx "$flag:BOOL=ON" "$BUILD/CMakeCache.txt"
done
read -r WORK_HEIGHT WORK_TIP STAKE_HEIGHT STAKE_TIP < <(python3 - "$GUI" "$RECOVERY" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
g,r=map(Path,sys.argv[1:])
def read(p):return json.loads(p.read_text(),parse_float=Decimal)
a,b=read(g/"after.json"),read(g/"after-staking.json")
c,d=read(g/"direct-after.json"),read(r/"direct-after-staking.json")
assert a["chain"]==b["chain"]=="regtest"
assert a["blocks"]==536 and b["blocks"]==538
assert c["height"]==a["blocks"] and c["bestblock"]==a["bestblockhash"]
assert d["height"]==b["blocks"] and d["bestblock"]==b["bestblockhash"]
assert a["chainwork"]==b["chainwork"]
print(a["blocks"],a["bestblockhash"],b["blocks"],b["bestblockhash"])
PY
)
ROOT="$(mktemp -d "$HOME/uminta-interrupted-write-u06b.XXXXXX")"
mkdir "$ROOT/node"
cp -a "$RECOVERY/node/regtest" "$ROOT/node/regtest"
rm -f "$ROOT/node/regtest/.cookie"
# Retain original copied log separately; fresh log provides unambiguous markers.
if [[ -f "$ROOT/node/regtest/debug.log" ]]; then
    mv "$ROOT/node/regtest/debug.log" "$ROOT/inherited-debug.log"
fi
PORT="$(python3 - <<'PY'
import socket
with socket.socket() as s:
    s.bind(("127.0.0.1",0))
    print(s.getsockname()[1])
PY
)"
cat >"$ROOT/node/uminta.conf" <<EOF
chain=regtest
umintaqualification=1
[regtest]
listen=0
networkactive=0
maxconnections=0
dnsseed=0
fixedseeds=0
discover=0
listenonion=0
i2pacceptincoming=0
natpmp=0
server=1
rpcbind=127.0.0.1
rpcallowip=127.0.0.1
rpcport=$PORT
wallet=hybrid-qualification
coinstatsindex=1
persistmempool=0
debug=coindb
EOF
PID=""
rpc() {
    "$BUILD/bin/uminta-cli" -datadir="$ROOT/node" -conf="$ROOT/node/uminta.conf" -chain=regtest -rpcclienttimeout=15 "$@"
}
cleanup() {
    if [[ -n "$PID" ]] && kill -0 "$PID" 2>/dev/null; then rpc stop >/dev/null 2>&1 || true; fi
    echo "Original evidence untouched: $GUI and $RECOVERY"
    echo "Interrupted-write evidence: $ROOT"
}
trap cleanup EXIT
trap 'echo "FAIL: interrupted-write assertion at line $LINENO" >&2' ERR
start() {
    local label="$1"; shift
    "$BUILD/bin/umintad" -datadir="$ROOT/node" -conf="$ROOT/node/uminta.conf" -chain=regtest \
        -pid="$ROOT/node/umintad.pid" -printtoconsole=0 "$@" >"$ROOT/$label.stdout" 2>&1 &
    PID=$!
    for ((i=0;i<300;i++)); do
        kill -0 "$PID" 2>/dev/null || { echo "Client exited during $label" >&2; return 1; }
        if rpc getblockchaininfo >"$ROOT/$label-start.json" 2>/dev/null; then return 0; fi
        sleep 1
    done
    echo "Startup timeout: $label" >&2; return 1
}
stop_wait() {
    rpc stop
    wait "$PID"
    PID=""
}
compare() {
    local label="$1" height="$2" hash="$3" ref="$4"
    test "$(rpc getbestblockhash)" = "$hash"
    test "$(rpc getblockcount)" -eq "$height"
    rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/$label-direct.json"
    for ((i=0;i<120;i++)); do
        rpc getindexinfo >"$ROOT/$label-indexinfo.json"
        if python3 - "$ROOT/$label-indexinfo.json" "$height" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
x=d.get("coinstatsindex",{})
assert x.get("synced") is True and x.get("best_block_height")==int(sys.argv[2])
PY
        then break; fi
        sleep 1
    done
    rpc -named gettxoutsetinfo hash_type=muhash use_index=true >"$ROOT/$label-indexed.json"
    python3 - "$ref" "$ROOT/$label-direct.json" "$ROOT/$label-indexed.json" <<'PY'
import json,sys
from decimal import Decimal
a,b,c=[json.load(open(x),parse_float=Decimal) for x in sys.argv[1:]]
for k in ("height","bestblock","muhash","total_amount","txouts"):
    assert a[k]==b[k]==c[k], (k,a[k],b[k],c[k])
print("PASS: exact saved tip, provenance-sensitive MuHash, output count, supply and indexed/direct agreement")
PY
}
crash_flush() {
    local label="$1" expected="$2" offset="$3"
    # gettxoutsetinfo explicitly forces the current chainstate cache to disk.
    # The inherited debug option terminates after the first partial batch.
    local rc=0
    if kill -0 "$PID" 2>/dev/null; then
        rpc getbestblockhash >"$ROOT/$label-before-crash-tip.txt"
        test "$(cat "$ROOT/$label-before-crash-tip.txt")" = "$expected"
        rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/$label-interrupted-rpc.txt" 2>&1 || rc=$?
    fi
    printf '%s\n' "$rc" >"$ROOT/$label-rpc-exit.txt"
    for ((i=0;i<60;i++)); do
        kill -0 "$PID" 2>/dev/null || break
        sleep 1
    done
    if kill -0 "$PID" 2>/dev/null; then
        echo "Expected partial-write interruption did not occur" >&2; return 1
    fi
    wait "$PID"
    PID=""
    tail -c "+$((offset+1))" "$ROOT/node/regtest/debug.log" >"$ROOT/$label-crash.log"
    grep -F "Writing partial batch" "$ROOT/$label-crash.log"
    grep -F "Simulating a crash. Goodbye." "$ROOT/$label-crash.log"
    echo "PASS: controlled process interruption after a real partial database batch"
}
verify_replay() {
    local label="$1" offset="$2"
    tail -c "+$((offset+1))" "$ROOT/node/regtest/debug.log" >"$ROOT/$label-replay.log"
    grep -F "Replaying blocks" "$ROOT/$label-replay.log"
}
echo "=== U06-B: RECOVER AFTER PARTIAL HYBRID ROLLBACK WRITE ==="
start baseline
compare baseline "$STAKE_HEIGHT" "$STAKE_TIP" "$RECOVERY/direct-after-staking.json"
FIRST_STAKE="$(rpc getblockhash "$((WORK_HEIGHT+1))")"
stop_wait
OFFSET="$(stat -c %s "$ROOT/node/regtest/debug.log")"
start rollback-crash -dbbatchsize=1 -dbcrashratio=1
rpc invalidateblock "$FIRST_STAKE" >"$ROOT/invalidate-result.txt" 2>&1 || true
crash_flush rollback "$WORK_TIP" "$OFFSET"
OFFSET="$(stat -c %s "$ROOT/node/regtest/debug.log")"
start rollback-recovery
verify_replay rollback "$OFFSET"
compare rollback "$WORK_HEIGHT" "$WORK_TIP" "$GUI/direct-after.json"
stop_wait
echo "=== U06-B: RECOVER AFTER PARTIAL HYBRID FORWARD WRITE ==="
OFFSET="$(stat -c %s "$ROOT/node/regtest/debug.log")"
start forward-crash -dbbatchsize=1 -dbcrashratio=1
rpc reconsiderblock "$FIRST_STAKE" >"$ROOT/reconsider-result.txt" 2>&1 || true
crash_flush forward "$STAKE_TIP" "$OFFSET"
OFFSET="$(stat -c %s "$ROOT/node/regtest/debug.log")"
start forward-recovery
verify_replay forward "$OFFSET"
compare forward "$STAKE_HEIGHT" "$STAKE_TIP" "$RECOVERY/direct-after-staking.json"
stop_wait
echo "PASS: actual partial chainstate write interruption and replay in both directions; no newly generated blocks"
