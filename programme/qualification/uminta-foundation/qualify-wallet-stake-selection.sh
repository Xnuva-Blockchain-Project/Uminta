#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Qualify only new automatic kernel selection; reuse the passing peer chain.
set -euo pipefail
umask 077
BUILD="$(realpath -e "$1")"
SOURCE="$(realpath -e "$2")"
[[ "$SOURCE" == "$HOME"/uminta-peer-u06.* && "$(dirname "$SOURCE")" == "$HOME" ]]
for n in a b; do
    test ! -e "$SOURCE/$n/umintad.pid"
    test ! -e "$SOURCE/$n/regtest/umintad.pid"
done
test -s "$SOURCE/direct-a.json"; test -s "$SOURCE/direct-b.json"
test -s "$SOURCE/mining-session.json"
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
ROOT="$(mktemp -d "$HOME/uminta-wallet-select-u06.XXXXXX")"
mkdir "$ROOT/node"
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
    "$BUILD/bin/uminta-cli" -datadir="$ROOT/node" -conf="$ROOT/node/uminta.conf" -chain=regtest "$@"
}
wallet() { rpc -rpcwallet=hybrid-qualification "$@"; }
cleanup() {
    if [[ -f "$ROOT/node/umintad.pid" ]]; then rpc stop || true; fi
    echo "Evidence directory: $ROOT"
}
trap cleanup EXIT
trap 'echo "FAIL: wallet selection assertion at line $LINENO" >&2' ERR
"$BUILD/bin/umintad" -datadir="$ROOT/node" -conf="$ROOT/node/uminta.conf" -chain=regtest -pid="$ROOT/node/umintad.pid" -daemonwait
test "$(rpc getbestblockhash)" = "$EXPECTED"
HEIGHT="$(rpc getblockcount)"
echo "=== AUTOMATIC WALLET STAKE OUTPUT SELECTION ==="
rpc createqualificationstake 0 hybrid-qualification >"$ROOT/first.json"
read -r TX VOUT < <(python3 - "$ROOT/first.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
print(d["kernel_txid"],d["kernel_vout"])
PY
)
LOCK="$(python3 - "$TX" "$VOUT" <<'PY'
import json,sys
print(json.dumps([{"txid":sys.argv[1],"vout":int(sys.argv[2])}]))
PY
)"
test "$(wallet lockunspent false "$LOCK")" = true
rpc createqualificationstake 0 hybrid-qualification >"$ROOT/second.json"
test "$(wallet lockunspent true "$LOCK")" = true
python3 - "$ROOT" "$HEIGHT" <<'PY'
import json,sys
from pathlib import Path
p=Path(sys.argv[1])
a=json.loads((p/"first.json").read_text())
b=json.loads((p/"second.json").read_text())
assert (a["kernel_txid"],a["kernel_vout"])!=(b["kernel_txid"],b["kernel_vout"])
assert all(int(sys.argv[2])+1-d["kernel_height"]>=512 for d in (a,b))
print("PASS: automatic mature wallet kernel selection skips locked output")
PY
read -r TX VOUT HASH BLOCK STAKETX < <(python3 - "$ROOT/second.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
print(d["kernel_txid"],d["kernel_vout"],d["hash"],d["hex"],d["stake_txid"])
PY
)
rpc gettxout "$TX" "$VOUT" >"$ROOT/principal-before.json"
rpc submitblock "$BLOCK" >"$ROOT/submit.txt"
test "$(rpc getbestblockhash)" = "$HASH"
test "$(rpc getblockcount)" -eq "$((HEIGHT+1))"
rpc gettxout "$STAKETX" 1 >"$ROOT/principal-after.json"
rpc gettxout "$STAKETX" 2 >"$ROOT/reward.json"
python3 - "$ROOT" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1])
def read(name):return json.loads((p/name).read_text(),parse_float=Decimal)
a,b,r=map(read,("principal-before.json","principal-after.json","reward.json"))
assert a["value"]==b["value"]
assert a["scriptPubKey"]["hex"]==b["scriptPubKey"]["hex"]
assert r["value"]>0
print("PASS: automatically selected stake accepted, unchanged principal and positive reward")
PY
wallet getbalances >"$ROOT/wallet-balances.json"
rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-after.json"
rpc stop
for ((i=0;i<120;i++)); do
    [[ ! -f "$ROOT/node/umintad.pid" ]] && break
    sleep 1
done
test ! -f "$ROOT/node/umintad.pid"
echo "PASS: scoped automatic mature P2PK wallet kernel selection and lock exclusion"
