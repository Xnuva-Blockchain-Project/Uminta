#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Recover the missing RPC evidence from the completed actual GUI interaction.
# No generation, staking, wallet mutation or networking.
set -euo pipefail
umask 077
BUILD="$(realpath -e "$1")"
SOURCE="$(realpath -e "$2")"
[[ "$SOURCE" == "$HOME"/uminta-gui-u06.* && "$(dirname "$SOURCE")" == "$HOME" ]]
for p in uminta-qt umintad; do
    if pgrep -x "$p" >/dev/null; then
        echo "Stop the isolated qualification client normally before copying its database." >&2
        exit 1
    fi
done
read -r MINED_HEIGHT STAKE_HEIGHT STAKE_TIP < <(python3 - "$SOURCE" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1])
def read(n):return json.loads((p/n).read_text(),parse_float=Decimal)
a,b,c,d=map(read,("start.json","after.json","after-staking.json","direct-after.json"))
assert a["chain"]==b["chain"]==c["chain"]=="regtest"
assert a["blocks"]==517 and b["blocks"]>a["blocks"] and c["blocks"]>b["blocks"]
assert d["height"]==b["blocks"] and d["bestblock"]==b["bestblockhash"]
addresses=read("gui-reward-addresses.json")
tx=read("mined-transaction.json")
assert any(x.get("category")=="immature" and x["amount"]>0 and x.get("address") in addresses for x in tx["details"])
print(b["blocks"],c["blocks"],c["bestblockhash"])
PY
)
ROOT="$(mktemp -d "$HOME/uminta-gui-rpc-recovery.XXXXXX")"
mkdir "$ROOT/node"
cp -a "$SOURCE/node/regtest" "$ROOT/node/regtest"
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
    "$BUILD/bin/uminta-cli" -datadir="$ROOT/node" -conf="$ROOT/node/uminta.conf" -chain=regtest "$@"
}
cleanup() {
    if [[ -f "$ROOT/node/umintad.pid" ]]; then rpc stop || true; fi
    echo "Original GUI evidence untouched: $SOURCE"
    echo "Recovery evidence: $ROOT"
}
trap cleanup EXIT
trap 'echo "FAIL: recovery assertion at line $LINENO" >&2' ERR
echo "=== VERIFY PRESERVED GUI CHAIN ==="
"$BUILD/bin/umintad" -datadir="$ROOT/node" -conf="$ROOT/node/uminta.conf" -chain=regtest -pid="$ROOT/node/umintad.pid" -daemonwait
test "$(rpc getbestblockhash)" = "$STAKE_TIP"
test "$(rpc getblockcount)" -eq "$STAKE_HEIGHT"
echo "PASS: same GUI-produced staking tip survived shutdown and reopening"
echo "=== VERIFY ALL GUI-PRODUCED STAKE BLOCKS ==="
for ((h=MINED_HEIGHT+1;h<=STAKE_HEIGHT;h++)); do
    HASH="$(rpc getblockhash "$h")"
    rpc getblock "$HASH" 2 >"$ROOT/block-$h-v2.json"
    rpc getblock "$HASH" 3 >"$ROOT/block-$h-v3.json"
    TX="$(python3 - "$ROOT/block-$h-v2.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
assert d["version"] & 0x04000000
assert len(d["tx"])>=2
print(d["tx"][1]["txid"])
PY
)"
    rpc getrawtransaction "$TX" 2 "$HASH" >"$ROOT/raw-$h.json"
    rpc getblockstats "$HASH" >"$ROOT/stats-$h.json"
    rpc -rpcwallet=hybrid-qualification gettransaction "$TX" >"$ROOT/wallet-$h.json"
    python3 - "$ROOT" "$h" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1]); h=sys.argv[2]
def read(n):return json.loads((p/n).read_text(),parse_float=Decimal)
a,b,c,d,w=map(read,(f"block-{h}-v2.json",f"block-{h}-v3.json",f"raw-{h}.json",f"stats-{h}.json",f"wallet-{h}.json"))
t=a["tx"][1]; u=b["tx"][1]
assert t["txid"]==u["txid"]==c["txid"]==w["txid"]
assert len(t["vin"])==1 and len(t["vout"])>=3
assert t["vout"][0]["value"]==0 and t["vout"][2]["value"]>0
assert u["vin"][0]["prevout"]["value"]==t["vout"][1]["value"]
assert u["vin"][0]["prevout"]["scriptPubKey"]["hex"]==t["vout"][1]["scriptPubKey"]["hex"]
reward=sum(o["value"] for o in t["vout"])-u["vin"][0]["prevout"]["value"]
assert reward>0
for x in (t,u,c):
    assert x["coinstake"] is True and x["stake_reward"]==reward and "fee" not in x
assert d["totalfee"]>=0 and d["subsidy"]>0
if len(a["tx"])==2:
    assert d["totalfee"]==0 and d["avgfee"]==0 and d["avgfeerate"]==0
    assert Decimal(d["subsidy"])/100000000==reward
assert w["amount"]==t["vout"][2]["value"] and "fee" not in w
assert len(w["details"])==1 and w["details"][0]["category"]=="stake" and w["details"][0]["amount"]==w["amount"]
print(f"PASS: height {h}, gross stake increment {reward}, net wallet reward {w['amount']}, unchanged principal and nonnegative ordinary fees")
PY
done
echo "=== VERIFY ORDINARY WORK BLOCK SERIALIZATION ==="
rpc getblock "$(rpc getblockhash "$MINED_HEIGHT")" 2 >"$ROOT/work-block.json"
python3 - "$ROOT/work-block.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
assert not d["version"] & 0x04000000
assert all("coinstake" not in t and "stake_reward" not in t for t in d["tx"])
PY
echo "=== POST-RESTART STABILITY (NO MINING OR STAKING) ==="
sleep 20
test "$(rpc getbestblockhash)" = "$STAKE_TIP"
rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-after-staking.json"
rpc stop
for ((i=0;i<120;i++)); do
    [[ ! -f "$ROOT/node/umintad.pid" ]] && break
    sleep 1
done
test ! -f "$ROOT/node/umintad.pid"
echo "PASS: recovered GUI stake RPC evidence and post-restart stability; original live stopped-observation interrupted by RPC error"
