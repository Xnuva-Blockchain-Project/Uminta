#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Only changed/failed paths; never mutate the original evidence directory.
set -euo pipefail
umask 077
BUILD="$(realpath -e "$1")"
SOURCE="$(realpath -e "$2")"
[[ "$SOURCE" == "$HOME"/uminta-wallet-network-delta.mLEPde ]]
test -s "$SOURCE/a/regtest/debug.log"
test -t 0
for binary in umintad uminta-qt uminta-node uminta-gui; do
    if pgrep -x "$binary" >/dev/null; then
        echo "Refusing to copy a running Uminta database" >&2; exit 1
    fi
done
for flag in ENABLE_IPC XNUVA_NATIVE_CPU_MINING XNUVA_ENABLE_RANDOMX XNUVA_ENABLE_QUANTUMSHIELD ENABLE_WALLET BUILD_GUI BUILD_TESTS; do
    grep -Fx "$flag:BOOL=ON" "$BUILD/CMakeCache.txt"
done
ROOT="$(mktemp -d "$HOME/uminta-f01-f08-recovery.XXXXXX")"
mkdir "$ROOT/a"
cp -a --reflink=auto "$SOURCE/a/regtest" "$ROOT/a/regtest"
rm -f "$ROOT/a/regtest/.cookie"
PORT="$(python3 - <<'PY'
import socket
with socket.socket() as s:
    s.bind(("127.0.0.1",0))
    print(s.getsockname()[1])
PY
)"
WALLET=batch1-fresh-protected
cat > "$ROOT/a/uminta.conf" <<EOF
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
wallet=$WALLET
coinstatsindex=1
persistmempool=0
EOF
rpc() {
    "$BUILD/bin/uminta-cli" -datadir="$ROOT/a" -conf="$ROOT/a/uminta.conf" -chain=regtest -rpcclienttimeout=0 "$@"
}
cleanup() {
    if [[ -f "$ROOT/a/umintad.pid" ]]; then
        rpc stop >/dev/null 2>&1 || true
        for ((i=0;i<120;i++)); do
            [[ ! -f "$ROOT/a/umintad.pid" ]] && break
            sleep 1
        done
    fi
    echo "Original evidence untouched: $SOURCE"
    echo "Corrective recovery evidence: $ROOT"
}
trap cleanup EXIT
trap 'echo "FAIL: corrective recovery assertion at line $LINENO; preserve evidence and stop" >&2' ERR

start() {
    "$BUILD/bin/umintad" -datadir="$ROOT/a" -conf="$ROOT/a/uminta.conf" -chain=regtest -pid="$ROOT/a/umintad.pid" -daemonwait
}
snapshot() {
    local label=$1
    for ((i=0;i<180;i++)); do
        rpc getindexinfo > "$ROOT/$label-indexinfo.json"
        if python3 - "$ROOT/$label-indexinfo.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
assert j["coinstatsindex"]["synced"] is True
PY
        then break; fi
        sleep 1
    done
    rpc getblockchaininfo > "$ROOT/$label-chain.json"
    rpc getchaintips > "$ROOT/$label-tips.json"
    rpc -named gettxoutsetinfo hash_type=muhash use_index=false > "$ROOT/$label-direct.json"
    rpc -named gettxoutsetinfo hash_type=muhash use_index=true > "$ROOT/$label-indexed.json"
    python3 - "$ROOT" "$label" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1]); label=sys.argv[2]
def read(x): return json.loads((p/(label+"-"+x+".json")).read_text(),parse_float=Decimal)
a,b,c=read("direct"),read("indexed"),read("chain")
i=read("indexinfo")["coinstatsindex"]
assert i["synced"] and i["best_block_height"]==c["blocks"]
assert all(a[k]==b[k] for k in ("height","bestblock","muhash","total_amount","txouts"))
assert a["bestblock"]==c["bestblockhash"]
print("PASS: index and independent chainstate MuHash, totals and tip agree",label)
PY
}
stop() {
    rpc stop
    for ((i=0;i<120;i++)); do [[ ! -f "$ROOT/a/umintad.pid" ]] && return; sleep 1; done
    return 1
}
echo "=== F01/F02/F05/F07: OPEN THE EXACT FAILED DATABASE COPY ==="
BEFORE="$(wc -l < "$ROOT/a/regtest/debug.log")"
start
snapshot recovered
rpc getblockheader fa26dd71b33c4c2032b2d2e5b83331226904c047534b2016627a79d0f08bb829 > "$ROOT/historical-failed-read-header.json"
rpc getblock fa26dd71b33c4c2032b2d2e5b83331226904c047534b2016627a79d0f08bb829 0 > "$ROOT/historical-failed-read-block.json"
echo "=== F08: ACTUAL NODE STATUS (DO NOT CLAIM PRODUCTION ENFORCEMENT) ==="
rpc getquantumshieldinfo > "$ROOT/shield-status.json"
python3 - "$ROOT/shield-status.json" <<'PY'
import json,sys
s=json.load(open(sys.argv[1]))
assert s["chain"]=="regtest"
assert s["fixture_enforcement_enabled"] is True
assert s["provider_available"] is True
assert s["activation_status"]=="not_configured"
assert s["consensus_integrated"] is False
print("PASS: provider and isolated enforcement reported; production inactive")
PY
echo "=== F06: FULL PROTECTED WALLET RESCAN AND INDEPENDENT ACCOUNTING ==="
read -rsp "Disposable protected qualification wallet password: " PW
echo
printf '%s\n%s\n' "$PW" 86400 | rpc -rpcwallet="$WALLET" -stdin walletpassphrase
unset PW
START="$(date +%s)"
rpc -rpcwallet="$WALLET" rescanblockchain 0 > "$ROOT/full-rescan.json"
echo "Protected full rescan elapsed seconds: $(($(date +%s)-START))" | tee "$ROOT/rescan-timing.txt"
rpc -rpcwallet="$WALLET" getqualificationprotectedwallet > "$ROOT/protected-inventory.json"
DESC="$(rpc -rpcwallet="$WALLET" getqualificationprotecteddescriptor false)"
rpc scantxoutset start "$(python3 -c 'import json,sys; print(json.dumps([sys.argv[1]]))' "$DESC")" > "$ROOT/protected-utxo-scan.json"
rpc -rpcwallet="$WALLET" getbalances > "$ROOT/ordinary-balances.json"
python3 - "$ROOT" <<'PY'
import json,sys
from decimal import Decimal
from pathlib import Path
p=Path(sys.argv[1])
def read(n): return json.loads((p/n).read_text(),parse_float=Decimal)
a,b,c=read("protected-inventory.json"),read("protected-utxo-scan.json"),read("ordinary-balances.json")
assert a["coverage"]=="full-rescan" and b["success"] and a["tip"]==b["bestblock"]
assert a["available_verified"]+a["confirmed_reserved"]+a["confirmed_immature"]==b["total_amount"]
assert all(c["mine"][k]==0 for k in ("trusted","untrusted_pending","immature"))
print("PASS: protected wallet equals independent UTXO scan; no ordinary double credit")
PY
rpc -rpcwallet="$WALLET" walletlock
stop
echo "=== F02: RESTART AND DURABLE INDEX RECONCILIATION ==="
start
snapshot restarted
python3 - "$ROOT" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1])
a,b=[json.loads((p/(x+"-direct.json")).read_text(),parse_float=Decimal) for x in ("recovered","restarted")]
assert all(a[k]==b[k] for k in ("height","bestblock","muhash","total_amount","txouts"))
PY
stop
tail -n "+$((BEFORE+1))" "$ROOT/a/regtest/debug.log" > "$ROOT/corrective-debug.log"
python3 - "$ROOT/corrective-debug.log" <<'PY'
import sys,datetime
start=None
for l in open(sys.argv[1]):
    try: stamp=datetime.datetime.fromisoformat(l[:20].replace("Z","+00:00"))
    except ValueError: continue
    if "Loading block index" in l: start=stamp
    if "Verifying blocks" in l and start:
        print("Block-index load seconds:",(stamp-start).total_seconds()); start=None
PY
if grep -Fq "Failed to rewind coinstatsindex" "$ROOT/corrective-debug.log"; then exit 1; fi
touch "$ROOT/recovery-accounting.PASS"
echo "PASS: failed-database recovery, historical read, independent index/wallet accounting and restart."
echo "F03 fatal injection, F04 GUI cancellation, F07 negative warning and F08 actual protected proof enforcement still need their scoped runtime assertions; this is not a release pass."
