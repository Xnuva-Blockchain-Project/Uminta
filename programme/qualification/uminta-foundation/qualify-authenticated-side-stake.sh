#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Changed-path side-stake qualification. Reuse existing mature chain.
# Isolated regtest only; no public P2P or production finality claim.
set -euo pipefail
umask 077
BUILD="$(realpath -e "$1")"
GUI="$(realpath -e "$2")"
RECOVERY="$(realpath -e "$3")"
[[ "$GUI" == "$HOME"/uminta-gui-u06.* && "$(dirname "$GUI")" == "$HOME" ]]
[[ "$RECOVERY" == "$HOME"/uminta-gui-rpc-recovery.* && "$(dirname "$RECOVERY")" == "$HOME" ]]
for p in uminta-qt umintad uminta-node; do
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
g,r=map(Path,sys.argv[1:])
a=json.loads((g/"after.json").read_text())
b=json.loads((g/"after-staking.json").read_text())
d=json.loads((r/"direct-after-staking.json").read_text())
assert a["chain"]==b["chain"]=="regtest"
assert a["blocks"]==536 and b["blocks"]==538
assert a["chainwork"]==b["chainwork"]
assert d["height"]==b["blocks"] and d["bestblock"]==b["bestblockhash"]
print(a["blocks"],a["bestblockhash"],b["blocks"],b["bestblockhash"])
PY
)
# Optional resume of the exact failed pre-admission campaign only.
RESUME="${4:-}"
if [[ -n "$RESUME" ]]; then
    ROOT="$(realpath -e "$RESUME")"
    [[ "$ROOT" == "$HOME"/uminta-authenticated-side-stake-b1.* && "$(dirname "$ROOT")" == "$HOME" ]]
    for n in a b; do
        test -d "$ROOT/$n/regtest"
        test -f "$ROOT/$n/uminta.conf"
        test ! -f "$ROOT/$n/umintad.pid"
        grep -Fx 'chain=regtest' "$ROOT/$n/uminta.conf"
        grep -Fx 'umintaqualification=1' "$ROOT/$n/uminta.conf"
        grep -Fx 'networkactive=0' "$ROOT/$n/uminta.conf"
        grep -Fx 'listen=0' "$ROOT/$n/uminta.conf"
        grep -Fx 'maxconnections=0' "$ROOT/$n/uminta.conf"
        grep -Fx 'rpcbind=127.0.0.1' "$ROOT/$n/uminta.conf"
    done
    test ! -s "$ROOT/alternate-first.json"
    test ! -e "$ROOT/alternate-first-local.txt"
    test ! -e "$ROOT/losing-admission-a-direct.json"
    echo "Resuming preserved pre-admission copies: $ROOT"
else
ROOT="$(mktemp -d "$HOME/uminta-authenticated-side-stake-b1.XXXXXX")"
for n in a b; do
    mkdir "$ROOT/$n"
    cp -a "$RECOVERY/node/regtest" "$ROOT/$n/regtest"
    rm -f "$ROOT/$n/regtest/.cookie"
done
read -r PORT_A PORT_B < <(python3 - <<'PY'
import socket
with socket.socket() as a,socket.socket() as b:
    a.bind(("127.0.0.1",0)); b.bind(("127.0.0.1",0))
    print(a.getsockname()[1],b.getsockname()[1])
PY
)
for n in a b; do
    if [[ "$n" == a ]]; then port="$PORT_A"; else port="$PORT_B"; fi
    cat >"$ROOT/$n/uminta.conf" <<EOF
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
rpcport=$port
wallet=hybrid-qualification
coinstatsindex=1
persistmempool=0
EOF
done
fi
rpc() {
    local n="$1"; shift
    "$BUILD/bin/uminta-cli" -datadir="$ROOT/$n" -conf="$ROOT/$n/uminta.conf" -chain=regtest -rpcclienttimeout=120 "$@"
}
start() {
    local n="$1"
    "$BUILD/bin/umintad" -datadir="$ROOT/$n" -conf="$ROOT/$n/uminta.conf" -chain=regtest \
        -pid="$ROOT/$n/umintad.pid" -daemonwait
}
stop_wait() {
    local n="$1"
    rpc "$n" stop
    for ((i=0;i<120;i++)); do
        [[ ! -f "$ROOT/$n/umintad.pid" ]] && break
        sleep 1
    done
    test ! -f "$ROOT/$n/umintad.pid"
}
cleanup() {
    for n in a b; do
        if [[ -f "$ROOT/$n/umintad.pid" ]]; then rpc "$n" stop || true; fi
    done
    echo "Original evidence untouched: $GUI and $RECOVERY"
    echo "Authenticated-side-stake evidence: $ROOT"
}
trap cleanup EXIT
trap 'echo "FAIL: side-stake assertion at line $LINENO" >&2' ERR
snapshot() {
    local n="$1" label="$2"
    rpc "$n" getblockchaininfo >"$ROOT/$label-chain.json"
    rpc "$n" -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/$label-direct.json"
}
compare_direct() {
    python3 - "$1" "$2" <<'PY'
import json,sys
from decimal import Decimal
a,b=[json.load(open(p),parse_float=Decimal) for p in sys.argv[1:]]
for k in ("height","bestblock","muhash","total_amount","txouts"):
    assert a[k]==b[k],(k,a[k],b[k])
print("PASS: matching active tip, provenance-sensitive MuHash, supply and output count")
PY
}
# The historical bootstrap used a deliberately public scalar-one P2PK
# regtest fixture. This branch test is not a wallet signing qualification.
# Inspect real eligible, mature, unspent coinbase outputs; never import a
# key, create replacement funds, or relax consensus.
fixture_stake() {
    local label="$1" forbidden="$2" height tip txid hash
    local script='210279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798ac'
    tip="$(rpc b getblockcount)"
    for ((height=1;height<=tip+1-512;height++)); do
        hash="$(rpc b getblockhash "$height")"
        rpc b getblock "$hash" 1 >"$ROOT/$label-origin.tmp"
        txid="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["tx"][0])' "$ROOT/$label-origin.tmp")"
        rpc b gettxout "$txid" 0 false >"$ROOT/$label-utxo.tmp"
        if ! python3 - "$ROOT/$label-utxo.tmp" "$script" <<'PY'
import json,sys
from decimal import Decimal
s=open(sys.argv[1]).read().strip()
if not s: sys.exit(1)
d=json.loads(s,parse_float=Decimal)
sys.exit(0 if d and d.get("coinbase") and d["confirmations"]>=512
    and d["value"]>0 and d["scriptPubKey"]["hex"]==sys.argv[2] else 1)
PY
        then continue; fi
        if ! rpc b createqualificationstake "$height" >"$ROOT/$label-candidate.tmp" 2>"$ROOT/$label-last-error.txt"; then
            grep -Fq 'No mature eligible P2PK staking kernel in the selected window' "$ROOT/$label-last-error.txt" || { cat "$ROOT/$label-last-error.txt" >&2; return 1; }
            continue
        fi
        if ! python3 - "$ROOT/$label-candidate.tmp" "$forbidden" "$txid" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
assert d["kernel_txid"]==sys.argv[3] and d["kernel_vout"]==0
sys.exit(0 if d["hash"]!=sys.argv[2] else 1)
PY
        then continue; fi
        mv "$ROOT/$label-candidate.tmp" "$ROOT/$label.json"
        echo "Selected existing public fixture origin height $height"
        return 0
    done
    echo "No distinct eligible public fixture kernel found; preserve evidence" >&2
    return 1
}
echo "=== REUSE QUALIFIED CHAIN, CREATE ONLY NEW STAKE FORK FIXTURES ==="
start a
start b
test "$(rpc a getbestblockhash)" = "$STAKE_TIP"
FIRST_STAKE="$(rpc a getblockhash "$((WORK_HEIGHT+1))")"
if [[ -z "$RESUME" ]]; then
    test "$(rpc b getbestblockhash)" = "$STAKE_TIP"
    rpc b invalidateblock "$FIRST_STAKE"
fi
test "$(rpc b getbestblockhash)" = "$WORK_TIP"
fixture_stake alternate-first "$FIRST_STAKE"
read -r ALT_FIRST ALT_HEADER ALT_BLOCK < <(python3 - "$ROOT/alternate-first.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
print(d["hash"],d["header"],d["hex"])
PY
)
test "$ALT_FIRST" != "$FIRST_STAKE"
rpc b submitblock "$ALT_BLOCK" >"$ROOT/alternate-first-local.txt"
test "$(rpc b getbestblockhash)" = "$ALT_FIRST"
echo "=== UNKNOWN STAKE HEADER STILL REJECTED; FULL LOSING SIDE STAKE AUTHENTICATED ==="
if rpc a submitheader "$ALT_HEADER" >"$ROOT/alternate-header-reject.txt" 2>&1; then
    echo "Unexpected unknown stake header admission" >&2; exit 1
fi
grep -F "stake-requires-full-block" "$ROOT/alternate-header-reject.txt"
rpc a submitblock "$ALT_BLOCK" >"$ROOT/alternate-first-remote.txt"
test "$(rpc a getbestblockhash)" = "$STAKE_TIP"
rpc a getchaintips >"$ROOT/losing-stake-tips.json"
python3 - "$ROOT/losing-stake-tips.json" "$ALT_FIRST" <<'PY'
import json,sys
tips={t["hash"]:t for t in json.load(open(sys.argv[1]))}
assert tips[sys.argv[2]]["status"]=="valid-fork",tips
PY
rpc a getblock "$ALT_FIRST" 3 >"$ROOT/losing-stake-block.json"
snapshot a losing-admission-a
compare_direct "$RECOVERY/direct-after-staking.json" "$ROOT/losing-admission-a-direct.json"
echo "PASS: side stake fully authenticated without changing active UTXOs"
echo "=== LOSING STAKE SURVIVES RESTART BEFORE DESCENDANT ADMISSION ==="
stop_wait a
start a
test "$(rpc a getbestblockhash)" = "$STAKE_TIP"
rpc a getchaintips >"$ROOT/reopened-losing-tips.json"
python3 - "$ROOT/reopened-losing-tips.json" "$ALT_FIRST" <<'PY'
import json,sys
tips={t["hash"]:t for t in json.load(open(sys.argv[1]))}
assert tips[sys.argv[2]]["status"]=="valid-fork",tips
PY
echo "PASS: losing stake and undo survived orderly reopen"
echo "=== AUTHENTICATE DESCENDANT ON NON-ACTIVE PARENT ==="
fixture_stake alternate-second "$STAKE_TIP"
read -r ALT_SECOND ALT_BLOCK < <(python3 - "$ROOT/alternate-second.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
print(d["hash"],d["hex"])
PY
)
test "$ALT_SECOND" != "$STAKE_TIP"
rpc b submitblock "$ALT_BLOCK" >"$ROOT/alternate-second-local.txt"
test "$(rpc b getbestblockhash)" = "$ALT_SECOND"
snapshot b alternate-b
rpc a submitblock "$ALT_BLOCK" >"$ROOT/alternate-second-remote.txt"
rpc b reconsiderblock "$FIRST_STAKE"
EXPECTED="$(python3 - "$ALT_SECOND" "$STAKE_TIP" <<'PY'
import sys
print(max(sys.argv[1:],key=lambda x:bytes.fromhex(x)[::-1]))
PY
)"
test "$(rpc a getbestblockhash)" = "$EXPECTED"
test "$(rpc b getbestblockhash)" = "$EXPECTED"
snapshot a selected-a
snapshot b selected-b
compare_direct "$ROOT/selected-a-direct.json" "$ROOT/selected-b-direct.json"
if [[ "$EXPECTED" == "$ALT_SECOND" ]]; then
    compare_direct "$ROOT/alternate-b-direct.json" "$ROOT/selected-a-direct.json"
else
    compare_direct "$RECOVERY/direct-after-staking.json" "$ROOT/selected-a-direct.json"
fi
python3 - "$ROOT/selected-a-chain.json" "$ROOT/alternate-b-chain.json" "$GUI/after-staking.json" <<'PY'
import json,sys
a,b,c=[json.load(open(p)) for p in sys.argv[1:]]
assert a["blocks"]==b["blocks"]==c["blocks"]==538
assert a["chainwork"]==b["chainwork"]==c["chainwork"]
PY
echo "PASS: authenticated equal-height same-anchor stake branches converge with zero additional work credit"
stop_wait a
stop_wait b
echo "PASS: changed-path bounded side-stake admission, losing-branch persistence and deterministic stake tie"
