#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Real competing branch qualification of the existing isolated native client.
# No public P2P, no production fork choice changes, no repeat of prior bootstrap.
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
ROOT="$(mktemp -d "$HOME/uminta-competing-branches-u06b.XXXXXX")"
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
    echo "Competing-branch evidence: $ROOT"
}
trap cleanup EXIT
trap 'echo "FAIL: competing-branch assertion at line $LINENO" >&2' ERR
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
mine_one() {
    local n="$1" label="$2"
    local addr
    addr="$(rpc "$n" -rpcwallet=hybrid-qualification getnewaddress "$label")"
    rpc "$n" generatetoaddress 1 "$addr" 1000000 >"$ROOT/$label-mined.json"
    python3 - "$ROOT/$label-mined.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
assert len(d)==1
print(d[0])
PY
}
submit_work() {
    local target="$1" source="$2" hash="$3" label="$4"
    rpc "$source" getblock "$hash" 0 >"$ROOT/$label.hex"
    # stdin avoids shell argv limits and retains exact submitted block.
    rpc "$target" -stdin submitblock <"$ROOT/$label.hex" >"$ROOT/$label-submit.txt"
    # For a valid losing branch, submitblock may return inconclusive because
    # ConnectBlock was not called. Check actual index/data and winner below.
    python3 - "$ROOT/$label-submit.txt" <<'PY'
import sys
s=open(sys.argv[1]).read().strip()
assert s in ("","null","inconclusive"),s
PY
}
echo "=== VERIFY TWO INDEPENDENT COPIES OF THE SAVED STAKE BRANCH ==="
start a
start b
snapshot a baseline-a
snapshot b baseline-b
compare_direct "$RECOVERY/direct-after-staking.json" "$ROOT/baseline-a-direct.json"
compare_direct "$ROOT/baseline-a-direct.json" "$ROOT/baseline-b-direct.json"
FIRST_STAKE="$(rpc b getblockhash "$((WORK_HEIGHT+1))")"
echo "=== CONSTRUCT A REAL ALTERNATE STAKE ON THE COMMON PARENT ==="
rpc b invalidateblock "$FIRST_STAKE"
test "$(rpc b getbestblockhash)" = "$WORK_TIP"
rpc b createqualificationstake 0 hybrid-qualification >"$ROOT/alternate-stake.json"
read -r ALT_STAKE ALT_HEADER ALT_BLOCK < <(python3 - "$ROOT/alternate-stake.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
print(d["hash"],d["header"],d["hex"])
PY
)
test "$ALT_STAKE" != "$FIRST_STAKE"
test "$ALT_STAKE" != "$STAKE_TIP"
rpc b submitblock "$ALT_BLOCK" >"$ROOT/alternate-stake-local-submit.txt"
test "$(rpc b getbestblockhash)" = "$ALT_STAKE"
rpc b getblockheader "$ALT_STAKE" >"$ROOT/alternate-stake-local-header.json"
echo "PASS: alternate full stake actually accepted on its authenticated parent"
echo "=== VERIFY CURRENT SIDE-BRANCH ADMISSION HOLD ==="
if rpc a submitheader "$ALT_HEADER" >"$ROOT/alternate-header-reject.txt" 2>&1; then
    echo "Unexpected acceptance of previously unknown stake header" >&2; exit 1
fi
grep -F "stake-requires-full-block" "$ROOT/alternate-header-reject.txt"
# Full stake may report an RPC error or a BIP22 rejection string.
rpc a submitblock "$ALT_BLOCK" >"$ROOT/alternate-side-stake-reject.txt" 2>&1 || true
grep -E "stake-parent-not-active|inconclusive" "$ROOT/alternate-side-stake-reject.txt"
if rpc a getblockheader "$ALT_STAKE" >"$ROOT/unexpected-stake-index.txt" 2>&1; then
    echo "Side stake unexpectedly entered block index" >&2; exit 1
fi
test "$(rpc a getbestblockhash)" = "$STAKE_TIP"
echo "PASS: unknown header and non-active-parent stake cannot alter the active chain or index"
echo "=== GREATER RANDOMX WORK DISPLACES A LONGER STAKE BRANCH ==="
rpc b invalidateblock "$ALT_STAKE"
test "$(rpc b getbestblockhash)" = "$WORK_TIP"
WORK_A="$(mine_one b competing-work-one)"
test "$(rpc b getbestblockhash)" = "$WORK_A"
snapshot b work-one-b
submit_work a b "$WORK_A" work-one-to-a
test "$(rpc a getbestblockhash)" = "$WORK_A"
snapshot a work-one-a
compare_direct "$ROOT/work-one-a-direct.json" "$ROOT/work-one-b-direct.json"
python3 - "$ROOT/baseline-a-chain.json" "$ROOT/work-one-a-chain.json" <<'PY'
import json,sys
a,b=[json.load(open(p)) for p in sys.argv[1:]]
assert b["blocks"]==a["blocks"]-1
assert int(b["chainwork"],16)>int(a["chainwork"],16)
print("PASS: higher computational work wins despite lower height")
PY
echo "=== DISTINCT EQUAL-WORK ANCHORS, INDEPENDENT ARRIVAL ORDER ==="
rpc b invalidateblock "$WORK_A"
test "$(rpc b getbestblockhash)" = "$WORK_TIP"
WORK_B="$(mine_one b competing-work-two)"
test "$WORK_B" != "$WORK_A"
test "$(rpc b getbestblockhash)" = "$WORK_B"
snapshot b work-two-b
rpc b reconsiderblock "$WORK_A"
# B already knows both branches; A receives the second branch after the first.
submit_work a b "$WORK_B" work-two-to-a
EXPECTED="$(python3 - "$WORK_A" "$WORK_B" <<'PY'
import sys
# Current qualification comparator uses uint256::Compare (internal byte
# order), not numeric order of the externally displayed reversed hex.
print(max(sys.argv[1:],key=lambda x:bytes.fromhex(x)[::-1]))
PY
)"
test "$(rpc a getbestblockhash)" = "$EXPECTED"
test "$(rpc b getbestblockhash)" = "$EXPECTED"
rpc a getchaintips >"$ROOT/tips-a.json"
rpc b getchaintips >"$ROOT/tips-b.json"
snapshot a final-a
snapshot b final-b
compare_direct "$ROOT/final-a-direct.json" "$ROOT/final-b-direct.json"
python3 - "$ROOT" "$WORK_A" "$WORK_B" "$EXPECTED" <<'PY'
import json,sys
from pathlib import Path
p=Path(sys.argv[1]); x,y,w=sys.argv[2:]
def read(n):return json.loads((p/n).read_text())
a,b=read("work-one-b-chain.json"),read("work-two-b-chain.json")
assert a["blocks"]==b["blocks"]==537 and a["chainwork"]==b["chainwork"]
for n in ("tips-a.json","tips-b.json"):
    tips={t["hash"]:t for t in read(n)}
    assert tips[w]["status"]=="active"
    loser=y if w==x else x
    assert tips[loser]["status"] in ("valid-fork","valid-headers")
print("PASS: existing isolated equal-work anchor ordering converges on both independent nodes")
PY
stop_wait a
stop_wait b
echo "=== VERIFY SELECTED BRANCH SURVIVES INDEPENDENT RESTART ==="
start a
start b
snapshot a reopened-a
snapshot b reopened-b
compare_direct "$ROOT/final-a-direct.json" "$ROOT/reopened-a-direct.json"
compare_direct "$ROOT/reopened-a-direct.json" "$ROOT/reopened-b-direct.json"
test "$(rpc a getbestblockhash)" = "$EXPECTED"
test "$(rpc b getbestblockhash)" = "$EXPECTED"
stop_wait a
stop_wait b
echo "PASS: isolated competing branch admission hold, work preference, equal-work anchor convergence and restart"
