#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Disposable loopback-only copies of the passing 514-block chain.
set -euo pipefail
umask 077
BUILD="${1:?existing build directory}"
SOURCE="$(realpath -e "${2:?passing 514-block qualification root}")"
[[ "$SOURCE" == "$HOME"/uminta-hybrid-runtime-u06.* && "$(dirname "$SOURCE")" == "$HOME" ]]
test ! -e "$SOURCE/umintad.pid"
test -s "$SOURCE/direct-after.json"
test -s "$SOURCE/index-after.json"
EXPECTED="$(python3 - "$SOURCE" <<'PY'
import json,sys
from pathlib import Path
p=Path(sys.argv[1])
a=json.loads((p/"direct-after.json").read_text())
b=json.loads((p/"index-after.json").read_text())
assert a["height"]==514 and a["bestblock"]==b["bestblock"] and a["muhash"]==b["muhash"]
print(a["bestblock"])
PY
)"
ROOT="$(mktemp -d "$HOME/uminta-peer-u06.XXXXXX")"
DAEMON="$BUILD/bin/umintad"
CLI="$BUILD/bin/uminta-cli"
GUI="$BUILD/bin/uminta-qt"
test -x "$DAEMON"; test -x "$CLI"; test -x "$GUI"
ulimit -c 0
read -r P1 P2 R1 R2 < <(python3 - <<'PY'
import socket
socks=[socket.socket() for _ in range(4)]
for s in socks:s.bind(("127.0.0.1",0))
print(*(s.getsockname()[1] for s in socks))
PY
)
for n in a b; do
    mkdir "$ROOT/$n"
    cp -a "$SOURCE/node/regtest" "$ROOT/$n/regtest"
    rm -f "$ROOT/$n/regtest/.cookie"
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
coinstatsindex=1
persistmempool=0
EOF
done
rpc() {
    local n=$1; shift
    "$CLI" -datadir="$ROOT/$n" -conf="$ROOT/$n/uminta.conf" -chain=regtest "$@"
}
start() {
    local n=$1
    "$DAEMON" -datadir="$ROOT/$n" -conf="$ROOT/$n/uminta.conf" -chain=regtest -pid="$ROOT/$n/umintad.pid" -daemonwait
    rpc "$n" -rpcwait getblockchaininfo >"$ROOT/$n-start.json"
}
stop() {
    local n=$1
    if [[ -f "$ROOT/$n/umintad.pid" ]]; then
        rpc "$n" stop
        for ((i=0;i<120;i++)); do [[ ! -f "$ROOT/$n/umintad.pid" ]] && return; sleep 1; done
        return 1
    fi
}
trap 'stop b || true; stop a || true; echo "Evidence directory: $ROOT"' EXIT
wait_tip() {
    local node=$1 expected=$2
    for ((i=0;i<180;i++)); do
        [[ "$(rpc "$node" getbestblockhash)" == "$expected" ]] && return
        sleep 1
    done
    echo "FAIL: $node did not reach $expected" >&2; return 1
}
echo "=== OPEN TWO COPIES OF QUALIFIED CHAIN ==="
start a; start b
test "$(rpc a getbestblockhash)" = "$EXPECTED"
test "$(rpc b getbestblockhash)" = "$EXPECTED"
for ((i=0;i<120;i++)); do
    [[ "$(rpc a getconnectioncount)" -gt 0 && "$(rpc b getconnectioncount)" -gt 0 ]] && break
    sleep 1
done
test "$(rpc a getconnectioncount)" -gt 0
test "$(rpc b getconnectioncount)" -gt 0
rpc a getpeerinfo >"$ROOT/peer-a.json"
rpc b getpeerinfo >"$ROOT/peer-b.json"
echo "=== WALLET CONTROL OF EXISTING MATURE FIXTURE ==="
rpc a -named createwallet wallet_name=hybrid-qualification load_on_startup=true >"$ROOT/wallet.json"
# The old campaign deliberately mined to the PUBLIC scalar-one key.
# Import only that disposable test key to avoid regenerating 512 blocks.
# Never use this key or this database for real funds.
WIF="$(python3 - <<'PY'
import hashlib
b=bytes([193])+int(1).to_bytes(32,"big")+b"\x01"
d=b+hashlib.sha256(hashlib.sha256(b).digest()).digest()[:4]
n=int.from_bytes(d,"big")
alphabet="123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz"
s=""
while n:n,r=divmod(n,58);s=alphabet[r]+s
print(s)
PY
)"
DESC="pk($WIF)"
CHECKSUM="$(rpc a getdescriptorinfo "$DESC" | python3 -c 'import json,sys;print(json.load(sys.stdin)["checksum"])')"
IMPORT="$(python3 -c 'import json,sys;print(json.dumps([{"desc":sys.argv[1],"timestamp":0,"active":False}]))' "$DESC#$CHECKSUM")"
rpc a -rpcwallet=hybrid-qualification importdescriptors "$IMPORT" >"$ROOT/import.json"
python3 - "$ROOT/import.json" <<'PY'
import json,sys
assert json.load(open(sys.argv[1]))[0]["success"]
PY
unset WIF DESC CHECKSUM IMPORT
rpc a -rpcwallet=hybrid-qualification getbalances >"$ROOT/wallet-before.json"
rpc a createqualificationstake 2 hybrid-qualification >"$ROOT/wallet-stake.json"
read -r STAKE BLOCK < <(python3 - "$ROOT/wallet-stake.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]));print(d["hash"],d["hex"])
PY
)
rpc a submitblock "$BLOCK" >"$ROOT/submit.txt"
test "$(rpc a getbestblockhash)" = "$STAKE"
wait_tip b "$STAKE"
rpc a -rpcwallet=hybrid-qualification getbalances >"$ROOT/wallet-after-stake.json"
rpc b getblockchaininfo >"$ROOT/peer-stake.json"
echo "PASS: wallet-signed mature stake propagated and independently accepted over P2P"
echo "=== CONTINUOUS NATIVE CPU MINING TO NEW WALLET ADDRESS ==="
ADDRESS="$(rpc a -rpcwallet=hybrid-qualification getnewaddress continuous-mining)"
rpc a -rpcclienttimeout=300 qualifycontinuousmining "$ADDRESS" 2 >"$ROOT/mining-session.json"
TIP="$(rpc a getbestblockhash)"
wait_tip b "$TIP"
rpc a -rpcwallet=hybrid-qualification getbalances >"$ROOT/wallet-after-mining.json"
COINBASE="$(rpc a getblock "$TIP" | python3 -c 'import json,sys;print(json.load(sys.stdin)["tx"][0])')"
rpc a -rpcwallet=hybrid-qualification gettransaction "$COINBASE" >"$ROOT/wallet-mined-transaction.json"
rpc a -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-a.json"
rpc b -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-b.json"
python3 - "$ROOT" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1])
def read(n):return json.loads((p/n).read_text(),parse_float=Decimal)
a,b=read("direct-a.json"),read("direct-b.json")
assert all(a[k]==b[k] for k in ("bestblock","height","muhash","total_amount","txouts"))
m=read("mining-session.json")
assert m["accepted"]>=2 and m["hashes"]>0 and m["rewards"]>0
assert "randomx" in m["algorithm"].lower()
assert any(d["category"]=="immature" and d["amount"]>0 for d in read("wallet-mined-transaction.json")["details"])
print("PASS: shared continuous CPU engine, wallet mining credit and independently matching peer UTXO commitments")
PY
echo "=== GUI BINARY BUILT; ACTUAL GUI CONTROL STILL TO BE QUALIFIED ==="
stop b; stop a
echo "PASS: scoped loopback P2P hybrid and wallet/CPU session campaign"
