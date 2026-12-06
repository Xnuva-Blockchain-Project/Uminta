#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Explicit native runtime qualification. No installed services or real funds.
set -euo pipefail
umask 077
BUILD="${1:?supply existing build directory}"
ROOT="$(mktemp -d "$HOME/uminta-operational-u06.XXXXXX")"
DATA="$ROOT/node"
mkdir -p "$DATA"
PORT="$(python3 - <<'PY'
import socket
with socket.socket() as s:
    s.bind(("127.0.0.1",0))
    print(s.getsockname()[1])
PY
)"
DAEMON="$BUILD/bin/umintad"
CLI="$BUILD/bin/uminta-cli"
test -x "$DAEMON"
test -x "$CLI"
# Check argument registration independently before trying daemon startup.
"$DAEMON" -help >"$ROOT/daemon-help.txt"
"$DAEMON" -help -help-debug >"$ROOT/daemon-help-debug.txt"
grep -q -- "-umintaqualification" "$ROOT/daemon-help-debug.txt"
# Never permit a qualification failure to leave a large core dump.
ulimit -c 0
cat >"$DATA/uminta.conf" <<EOF
chain=regtest
umintaqualification=1
[regtest]
listen=0
networkactive=0
maxconnections=0
dnsseed=0
fixedseeds=0
server=1
rpcbind=127.0.0.1
rpcport=$PORT
coinstatsindex=1
persistmempool=0
EOF
rpc() { "$CLI" -datadir="$DATA" -conf="$DATA/uminta.conf" -chain=regtest -rpcport="$PORT" "$@"; }
start() {
    "$DAEMON" -datadir="$DATA" -conf="$DATA/uminta.conf" -chain=regtest -pid="$ROOT/umintad.pid" -daemonwait
    rpc -rpcwait getblockchaininfo >"$ROOT/start.json"
}
stop() {
    if [[ -f "$ROOT/umintad.pid" ]]; then
        rpc stop || return 1
        for ((n=0;n<120;n++)); do
            [[ ! -f "$ROOT/umintad.pid" ]] && return 0
            sleep 1
        done
        echo "FAIL: isolated daemon did not stop; inspect $ROOT" >&2
        return 1
    fi
}
trap 'stop || true; echo "Evidence directory: $ROOT"' EXIT
start
test "$(rpc getblockcount)" = 0
test "$(rpc getblockhash 0)" = f6a04b942988f723eb75d4d39e32220b33401ffcf48594773460dc19f6aa7d2f
rpc -named createwallet wallet_name=qualification load_on_startup=true >"$ROOT/createwallet.json"
ADDRESS="$(rpc -rpcwallet=qualification getnewaddress)"
rpc generatetoaddress 3 "$ADDRESS" >"$ROOT/mined.json"
test "$(rpc getblockcount)" = 3
TIP="$(rpc getbestblockhash)"
rpc getblockstats 3 >"$ROOT/blockstats.json"
rpc -rpcwallet=qualification getbalances >"$ROOT/balances-before.json"
for ((n=0;n<60;n++)); do
    rpc getindexinfo >"$ROOT/index.json"
    if python3 - "$ROOT/index.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
assert d.get("coinstatsindex",{}).get("synced") and d["coinstatsindex"]["best_block_height"]==3
PY
    then break; fi
    sleep 1
done
rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-before.json"
rpc -named gettxoutsetinfo hash_type=muhash use_index=true >"$ROOT/index-before.json"
rpc invalidateblock "$TIP"
test "$(rpc getblockcount)" = 2
rpc reconsiderblock "$TIP"
test "$(rpc getbestblockhash)" = "$TIP"
rpc -rpcwallet=qualification getbalances >"$ROOT/balances-reorg.json"
stop
start
test "$(rpc getbestblockhash)" = "$TIP"
rpc -rpcwallet=qualification getbalances >"$ROOT/balances-after.json"
rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-after.json"
python3 - "$ROOT" <<'PY'
import json,sys
from decimal import Decimal
from pathlib import Path
p=Path(sys.argv[1])
def read(n): return json.loads((p/n).read_text(),parse_float=Decimal)
assert len(read("mined.json"))==3
assert read("blockstats.json")["subsidy"]>0
b=read("balances-before.json")["mine"]
assert b["immature"]>0
assert b==read("balances-reorg.json")["mine"]==read("balances-after.json")["mine"]
a=read("direct-before.json")
for n in ("index-before.json","direct-after.json"):
    d=read(n)
    assert all(d[k]==a[k] for k in ("bestblock","height","muhash","total_amount","txouts")), n
print("PASS: independent native daemon, RandomX block acceptance, wallet credit, indexed/direct UTXO commitment, reorganisation and restart")
PY
stop
