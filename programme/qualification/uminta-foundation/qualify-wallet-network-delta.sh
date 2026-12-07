#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Changed integration paths only: persistent protected inventory, existing
# GUI scheduler and request-bound loopback full-block synchronization.
# No new maturity mining. Never mutate original Q01-Q03 evidence.
set -euo pipefail
umask 077
BUILD="$(realpath -e "$1")"
SOURCE="$(realpath -e "$2")"
[[ "$SOURCE" == "$HOME"/uminta-fresh-mature-b1.* && "$(dirname "$SOURCE")" == "$HOME" ]]
test -t 0
[[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]]
for binary in umintad uminta-qt uminta-node; do
    if pgrep -x "$binary" >/dev/null; then echo "Uminta process already running; refusing"; exit 1; fi
done
for flag in ENABLE_IPC XNUVA_NATIVE_CPU_MINING XNUVA_ENABLE_RANDOMX XNUVA_ENABLE_QUANTUMSHIELD ENABLE_WALLET BUILD_GUI BUILD_TESTS; do
    grep -Fx "$flag:BOOL=ON" "$BUILD/CMakeCache.txt"
done
for marker in Q01-backup-restore.PASS Q02-fresh-principals.PASS Q03-protected-spend.PASS; do test -f "$SOURCE/$marker"; done
test ! -f "$SOURCE/node/umintad.pid"
test -s "$SOURCE/final-direct.json"
test -s "$SOURCE/disposable-wallet-password"
WALLET=batch1-fresh-protected
ROOT="$(mktemp -d "$HOME/uminta-wallet-network-delta.XXXXXX")"
mkdir "$ROOT/a" "$ROOT/b" "$ROOT/xdg-config" "$ROOT/xdg-data"
cp -a "$SOURCE/node/regtest" "$ROOT/a/regtest"
rm -f "$ROOT/a/regtest/.cookie"
read -r R1 R2 P1 P2 < <(python3 - <<'PY'
import socket
socks=[socket.socket() for _ in range(4)]
for s in socks:s.bind(("127.0.0.1",0))
print(*(s.getsockname()[1] for s in socks))
PY
)
cat >"$ROOT/a/uminta.conf" <<EOF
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
rpcport=$R1
wallet=$WALLET
coinstatsindex=1
persistmempool=0
EOF
rpc() {
    local n=$1; shift
    "$BUILD/bin/uminta-cli" -datadir="$ROOT/$n" -conf="$ROOT/$n/uminta.conf" -chain=regtest -rpcclienttimeout=0 "$@"
}
start() {
    local n=$1
    "$BUILD/bin/umintad" -datadir="$ROOT/$n" -conf="$ROOT/$n/uminta.conf" -chain=regtest -pid="$ROOT/$n/umintad.pid" -debug=net -daemonwait
}
stop() {
    local n=$1
    if [[ -f "$ROOT/$n/umintad.pid" ]]; then
        rpc "$n" stop
        for ((i=0;i<120;i++)); do [[ ! -f "$ROOT/$n/umintad.pid" ]] && return; sleep 1; done
        return 1
    fi
}
GUI_PID=""
cleanup() {
    if [[ -n "$GUI_PID" ]] && kill -0 "$GUI_PID" 2>/dev/null; then rpc a stop >/dev/null 2>&1 || true; fi
    stop b || true
    stop a || true
    echo "Original Q01-Q03 evidence untouched: $SOURCE"
    echo "New wallet/network delta evidence: $ROOT"
}
trap cleanup EXIT
trap 'echo "FAIL: changed-path wallet/network assertion at line $LINENO; preserve evidence, do not restart completed stages" >&2' ERR
unlock() {
    printf '%s\n%s\n' "$(cat "$SOURCE/disposable-wallet-password")" 86400 | rpc "$1" -rpcwallet="$WALLET" -stdin walletpassphrase
}
snapshot() {
    local n=$1 label=$2
    rpc "$n" -rpcwallet="$WALLET" getqualificationprotectedwallet >"$ROOT/$label-inventory.json"
    local desc
    desc="$(rpc "$n" -rpcwallet="$WALLET" getqualificationprotecteddescriptor false)"
    rpc "$n" scantxoutset start "$(python3 -c 'import json,sys; print(json.dumps([sys.argv[1]]))' "$desc")" >"$ROOT/$label-scan.json"
    rpc "$n" -rpcwallet="$WALLET" getbalances >"$ROOT/$label-ordinary.json"
    python3 - "$ROOT" "$label" <<'PY'
import json,sys
from decimal import Decimal
from pathlib import Path
p=Path(sys.argv[1]); label=sys.argv[2]
def read(n):return json.loads((p/(label+"-"+n+".json")).read_text(),parse_float=Decimal)
a,b,c=read("inventory"),read("scan"),read("ordinary")
assert a["coverage"]=="full-rescan" and b["success"] and a["tip"]==b["bestblock"]
assert a["available_verified"]+a["confirmed_reserved"]+a["confirmed_immature"]==b["total_amount"]
assert all(c["mine"][k]==0 for k in ("trusted","untrusted_pending","immature"))
print("PASS: protected tracked balance equals independent UTXO scan; no ordinary double credit",label)
PY
}
start a
rpc a -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/source-opened.json"
python3 - "$SOURCE/final-direct.json" "$ROOT/source-opened.json" <<'PY'
import json,sys
from decimal import Decimal
a,b=[json.load(open(x),parse_float=Decimal) for x in sys.argv[1:]]
assert a["height"]==1054
assert all(a[k]==b[k] for k in ("height","bestblock","muhash","total_amount","txouts"))
PY
# In a disposable copy only, return to just before the already-qualified
# protected stake. Its real origin at height 540 remains mature.
OLD_STAKE="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["hash"])' "$SOURCE/protected-stake.json")"
rpc a invalidateblock "$OLD_STAKE"
test "$(rpc a getblockcount)" = 1052
BASE="$(rpc a getbestblockhash)"
printf '%s\n' "$BASE" >"$ROOT/base-tip.txt"
unlock a
rpc a -rpcwallet="$WALLET" rescanblockchain 0 >"$ROOT/full-rescan.json"
snapshot a before
python3 - "$SOURCE/protected-outpoint.json" "$ROOT/before-inventory.json" <<'PY'
import json,sys
x,y=[json.load(open(p)) for p in sys.argv[1:]]
assert y["available_verified"]>0
assert {"txid":x["txid"],"vout":x["vout"]} in y["eligible"]
PY
touch "$ROOT/accounting-baseline.PASS"
stop a
# Peer B preserves the pre-GUI exact active tip; it never sees the new
# candidate by RPC. The GUI on A creates the single new stake.
cp -a "$ROOT/a/regtest" "$ROOT/b/regtest"
rm -f "$ROOT/b/regtest/.cookie"
echo "=== NEW PROTECTED GUI MODE ONLY ==="
XDG_CONFIG_HOME="$ROOT/xdg-config" XDG_DATA_HOME="$ROOT/xdg-data" \
    "$BUILD/bin/uminta-qt" -datadir="$ROOT/a" -conf="$ROOT/a/uminta.conf" -chain=regtest -lang=en >"$ROOT/gui.log" 2>&1 &
GUI_PID=$!
for ((i=0;i<600;i++)); do
    kill -0 "$GUI_PID"
    if rpc a getblockchaininfo >"$ROOT/gui-open.json" 2>/dev/null &&
        rpc a -rpcwallet="$WALLET" getwalletinfo >"$ROOT/gui-wallet.json" 2>/dev/null; then break; fi
    sleep 1
done
test "$(rpc a getbestblockhash)" = "$BASE"
unlock a
snapshot a reopened
echo "Select batch1-fresh-protected in the GUI, open Staking, tick Use protected staking."
echo "Click Start Staking; after one accepted block click Stop Staking and wait for Stopped. Keep mining off in this isolated GUI session."
read -r -p "Press Enter after the protected GUI stake has been accepted and stopped: " _
TIP="$(rpc a getbestblockhash)"
test "$TIP" != "$BASE"; test "$TIP" != "$OLD_STAKE"
test "$(rpc a getblockcount)" = 1053
rpc a getblock "$TIP" 3 >"$ROOT/gui-protected-block.json"
python3 - "$ROOT/gui-protected-block.json" "$SOURCE/protected-outpoint.json" <<'PY'
import json,sys
from decimal import Decimal
b=json.load(open(sys.argv[1]),parse_float=Decimal); k=json.load(open(sys.argv[2]))
assert b["version"]&(1<<26)
assert b["tx"][1]["vin"][0]["txid"]==k["txid"]
assert b["tx"][1]["vin"][0]["vout"]==k["vout"]
assert b["tx"][1]["vout"][2]["value"]>0
PY
snapshot a after
sleep 20
test "$(rpc a getbestblockhash)" = "$TIP"
grep -Fq "Uminta staking qualification: stake accepted" "$ROOT/gui.log"
grep -Fq "Uminta staking qualification: stop requested" "$ROOT/gui.log"
echo "PASS: actual protected GUI stake, live stopped-tip observation and tracked wallet credit"
touch "$ROOT/Q04-gui.PASS"
rpc a -rpcwallet="$WALLET" walletlock
if rpc a -rpcwallet="$WALLET" getqualificationprotectedwallet >"$ROOT/locked-unexpected.json" 2>"$ROOT/locked-rejection.txt"; then exit 1; fi
grep -Fq "Verified tracked protected inventory unavailable" "$ROOT/locked-rejection.txt"
echo "Close the isolated Uminta GUI normally."
read -r -p "Press Enter once it has closed: " _
wait "$GUI_PID"; GUI_PID=""
echo "=== CHANGED FULL-BLOCK PEER REQUEST PATH ONLY ==="
cp -a "$ROOT/a/uminta.conf" "$ROOT/a-offline.conf"
for n in a b; do
    if [[ "$n" == a ]]; then p=$P1; r=$R1; connect=0; else p=$P2; r=$R2; connect="127.0.0.1:$P1"; fi
    cat >"$ROOT/$n/uminta.conf" <<EOF
chain=regtest
umintaqualification=1
umintapeerqualification=1
[regtest]
listen=1
networkactive=1
maxconnections=4
bind=127.0.0.1:$p
port=$p
connect=$connect
dnsseed=0
fixedseeds=0
discover=0
listenonion=0
i2pacceptincoming=0
natpmp=0
server=1
rpcbind=127.0.0.1
rpcport=$r
wallet=$WALLET
coinstatsindex=1
persistmempool=0
EOF
done
start a
test "$(rpc a getbestblockhash)" = "$TIP"
start b
for ((i=0;i<180;i++)); do [[ "$(rpc b getbestblockhash)" == "$TIP" ]] && break; sleep 1; done
test "$(rpc b getbestblockhash)" = "$TIP"
for n in a b; do
    rpc "$n" getpeerinfo >"$ROOT/peer-$n.json"
    rpc "$n" -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-$n.json"
done
python3 - "$ROOT" "$TIP" <<'PY'
import json,sys
from decimal import Decimal
from pathlib import Path
p=Path(sys.argv[1])
a,b=[json.loads((p/("direct-"+n+".json")).read_text(),parse_float=Decimal) for n in ("a","b")]
assert a["height"]==1053 and a["bestblock"]==sys.argv[2]
assert all(a[k]==b[k] for k in ("height","bestblock","muhash","total_amount","txouts"))
for n in ("a","b"):
    assert any(x["version"]>0 for x in json.loads((p/("peer-"+n+".json")).read_text()))
print("PASS: new GUI-produced protected stake independently received via request-bound loopback full-block synchronization")
PY
touch "$ROOT/request-bound-peer.PASS"
stop b; stop a
echo "PASS: scoped changed-path wallet/network batch; no new maturity chain or previous campaign repeated"
