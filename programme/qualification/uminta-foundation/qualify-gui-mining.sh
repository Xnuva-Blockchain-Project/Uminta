#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Focused real GUI control qualification; uses a disposable copy of the passing peer chain.
set -euo pipefail
umask 077
BUILD="$(realpath -e "$1")"
SOURCE="$(realpath -e "$2")"
[[ "$SOURCE" == "$HOME"/uminta-peer-u06.* && "$(dirname "$SOURCE")" == "$HOME" ]]
test -t 0 || { echo "Interactive terminal required for actual GUI clicks." >&2; exit 1; }
[[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] || { echo "A graphical session or forwarded display is required." >&2; exit 1; }
for n in a b; do
    test ! -e "$SOURCE/$n/umintad.pid"
    test ! -e "$SOURCE/$n/regtest/umintad.pid"
done
test -s "$SOURCE/direct-a.json"; test -s "$SOURCE/direct-b.json"
test -s "$SOURCE/mining-session.json"
test -x "$BUILD/bin/uminta-qt"; test -x "$BUILD/bin/uminta-cli"
EXPECTED="$(python3 - "$SOURCE" <<'PY'
import json,sys
from pathlib import Path
p=Path(sys.argv[1])
a=json.loads((p/"direct-a.json").read_text())
b=json.loads((p/"direct-b.json").read_text())
assert a["height"]>=517
assert all(a[k]==b[k] for k in ("height","bestblock","muhash","total_amount","txouts"))
print(a["bestblock"])
PY
)"
ROOT="$(mktemp -d "$HOME/uminta-gui-u06.XXXXXX")"
mkdir "$ROOT/node" "$ROOT/xdg-config" "$ROOT/xdg-data"
cp -a "$SOURCE/a/regtest" "$ROOT/node/regtest"
rm -f "$ROOT/node/regtest/.cookie"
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
EOF
rpc() {
    "$BUILD/bin/uminta-cli" -datadir="$ROOT/node" -conf="$ROOT/node/uminta.conf" -chain=regtest -rpcclienttimeout=10 "$@"
}
GUI_PID=""
cleanup() {
    if [[ -n "$GUI_PID" ]] && kill -0 "$GUI_PID" 2>/dev/null; then
        rpc stop >/dev/null 2>&1 || true
        echo "Close the isolated Uminta GUI if it remains open."
    fi
    echo "Evidence directory: $ROOT"
}
trap cleanup EXIT
echo "=== START ISOLATED MONOLITHIC GUI ==="
XDG_CONFIG_HOME="$ROOT/xdg-config" XDG_DATA_HOME="$ROOT/xdg-data" \
    "$BUILD/bin/uminta-qt" -datadir="$ROOT/node" -conf="$ROOT/node/uminta.conf" \
    -chain=regtest -lang=en >"$ROOT/gui.log" 2>&1 &
GUI_PID=$!
for ((i=0;i<600;i++)); do
    kill -0 "$GUI_PID" 2>/dev/null || { echo "GUI exited; inspect $ROOT/gui.log"; exit 1; }
    if rpc getblockchaininfo >"$ROOT/start.json" 2>/dev/null &&
       rpc -rpcwallet=hybrid-qualification getbalances >"$ROOT/before.json" 2>/dev/null; then break; fi
    sleep 1
done
test "$(rpc getbestblockhash)" = "$EXPECTED"
BEFORE="$(rpc getblockcount)"
echo "PASS: GUI node opened the preserved peer campaign tip"
echo "In the GUI, select hybrid-qualification, open CPU Mining, set one worker and click Start Mining."
echo "When at least one accepted block is shown, click Stop Mining and wait until the status is Stopped."
read -r -p "After completing both actual GUI clicks and seeing Stopped, press Enter here: " _
rpc getblockchaininfo >"$ROOT/after.json"
AFTER="$(rpc getblockcount)"
test "$AFTER" -gt "$BEFORE"
TIP="$(rpc getbestblockhash)"
rpc getblock "$TIP" >"$ROOT/mined-block.json"
COINBASE="$(python3 - "$ROOT/mined-block.json" <<'PY'
import json,sys
print(json.load(open(sys.argv[1]))["tx"][0])
PY
)"
rpc -rpcwallet=hybrid-qualification gettransaction "$COINBASE" >"$ROOT/mined-transaction.json"
rpc -rpcwallet=hybrid-qualification getbalances >"$ROOT/after-balances.json"
rpc -rpcwallet=hybrid-qualification getaddressesbylabel "CPU mining reward" >"$ROOT/gui-reward-addresses.json"
python3 - "$ROOT" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1])
def read(n): return json.loads((p/n).read_text(),parse_float=Decimal)
addresses=read("gui-reward-addresses.json")
tx=read("mined-transaction.json")
assert any(x.get("category")=="immature" and x["amount"]>0 and x.get("address") in addresses for x in tx["details"]), "Expected positive immature reward to a GUI-generated mining address"
print("PASS: real chain advance and GUI-generated wallet reward credit")
PY
echo "=== VERIFY NO NEW BLOCKS AFTER GUI STOP ==="
sleep 20
test "$(rpc getbestblockhash)" = "$TIP"
rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-after.json"
echo "PASS: tip unchanged during 20-second stopped observation"
echo "=== ACTUAL GUI STAKING SESSION ==="
echo "Keep mining stopped. Open Staking, click Start Staking and wait for at least one accepted stake block."
echo "Click Stop Staking and wait for Stopped. Do not close the GUI."
read -r -p "After the stake block is accepted and staking has stopped, press Enter: " _
rpc getblockchaininfo >"$ROOT/after-staking.json"
STAKE_TIP="$(rpc getbestblockhash)"
test "$STAKE_TIP" != "$TIP"
test "$(rpc getblockcount)" -gt "$AFTER"
rpc getblock "$STAKE_TIP" 2 >"$ROOT/gui-stake-block.json"
STAKE_TX="$(python3 - "$ROOT/gui-stake-block.json" <<'PY'
import json,sys
from decimal import Decimal
d=json.load(open(sys.argv[1]),parse_float=Decimal)
assert d["version"] & 0x04000000
assert len(d["tx"])>=2
t=d["tx"][1]
assert len(t["vin"])==1 and len(t["vout"])>=3
assert t["vout"][0]["value"]==0 and t["vout"][2]["value"]>0
print(t["txid"])
PY
)"
rpc -rpcwallet=hybrid-qualification gettransaction "$STAKE_TX" >"$ROOT/gui-stake-wallet-tx.json"
sleep 20
test "$(rpc getbestblockhash)" = "$STAKE_TIP"
rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-after-staking.json"
echo "PASS: actual GUI staking session accepted a stake, wallet knows transaction, and tip stopped advancing"
echo "In Transactions, check that confirmed stake rewards are displayed as Staked with the net amount."
echo "Close the isolated GUI normally; do not restart either session."
read -r -p "After the GUI has closed, press Enter: " _
wait "$GUI_PID"
GUI_PID=""
echo "PASS: scoped actual GUI mining and staking start/stop campaign (operator-observed controls)"
