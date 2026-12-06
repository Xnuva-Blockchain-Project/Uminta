#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Explicit native runtime qualification. No installed services or real funds.
set -euo pipefail
umask 077
BUILD="${1:?supply existing build directory}"
RESUME="${2:-}"
if [[ -n "$RESUME" ]]; then
    ROOT="$(realpath -e "$RESUME")"
    [[ "$ROOT" == "$HOME"/uminta-hybrid-runtime-u06.* && "$(dirname "$ROOT")" == "$HOME" ]]
    DATA="$ROOT/node"
    test -f "$DATA/uminta.conf"
    test -s "$ROOT/bootstrap.json"
    test ! -e "$ROOT/umintad.pid"
    for setting in chain=regtest umintaqualification=1 listen=0 networkactive=0 maxconnections=0 rpcbind=127.0.0.1; do
        grep -Fxq "$setting" "$DATA/uminta.conf"
    done
    PORT="$(sed -n 's/^rpcport=//p' "$DATA/uminta.conf")"
    [[ "$PORT" =~ ^[0-9]+$ ]]
else
    ROOT="$(mktemp -d "$HOME/uminta-hybrid-runtime-u06.XXXXXX")"
    DATA="$ROOT/node"
    mkdir -p "$DATA"
    PORT="$(python3 - <<'PY'
import socket
with socket.socket() as s:
    s.bind(("127.0.0.1",0))
    print(s.getsockname()[1])
PY
)"
fi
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
if [[ -z "$RESUME" ]]; then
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
fi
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
test "$(rpc getblockhash 0)" = f6a04b942988f723eb75d4d39e32220b33401ffcf48594773460dc19f6aa7d2f
PUB=0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798
if [[ -z "$RESUME" ]]; then
    test "$(rpc getblockcount)" = 0
    echo "=== ACTUAL STAKING MATURITY: 512 RANDOMX BLOCKS ==="
    rpc generatetodescriptor 512 "pk($PUB)" >"$ROOT/bootstrap.json"
else
    echo "=== RESUME EXISTING 512-BLOCK QUALIFICATION CHAIN ==="
fi
test "$(rpc getblockcount)" = 512
python3 - "$ROOT/bootstrap.json" "$(rpc getbestblockhash)" <<'PY'
import json,sys
blocks=json.load(open(sys.argv[1]))
assert len(blocks)==512 and blocks[-1]==sys.argv[2], "Bootstrap evidence/tip mismatch"
print("PASS: preserved 512-block bootstrap and exact recorded tip")
PY
rpc getblockchaininfo >"$ROOT/before-stake.json"
rpc createqualificationstake 1 >"$ROOT/stake-candidate.json"
field() { python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))[sys.argv[2]])' "$ROOT/stake-candidate.json" "$1"; }
HEADER="$(field header)"
BLOCK="$(field hex)"
STAKE="$(field hash)"
KERNEL="$(field kernel_txid)"
TX="$(field stake_txid)"
rpc gettxout "$KERNEL" 0 >"$ROOT/principal-before.json"
echo "=== REJECT HEADER-ONLY AND ALTERED SIGNATURE ==="
if rpc submitheader "$HEADER" >"$ROOT/header-only.txt" 2>&1; then
    echo "FAIL: unauthenticated header accepted" >&2; exit 1
fi
BAD="$(python3 -c 'import sys; b=bytearray.fromhex(sys.argv[1]); b[-1]^=1; print(b.hex())' "$BLOCK")"
rpc submitblock "$BAD" >"$ROOT/bad-signature.txt" 2>&1 || true
test "$(rpc getblockcount)" = 512
echo "=== CONNECT FULLY SIGNED NATIVE STAKE ==="
rpc submitblock "$BLOCK" >"$ROOT/submit-stake.txt"
test "$(rpc getbestblockhash)" = "$STAKE"
test "$(rpc getblockcount)" = 513
rpc getblockchaininfo >"$ROOT/after-stake.json"
rpc gettxout "$KERNEL" 0 >"$ROOT/consumed-kernel.txt"
rpc gettxout "$TX" 1 >"$ROOT/principal-after.json"
rpc gettxout "$TX" 2 >"$ROOT/stake-reward.json"
python3 - "$ROOT" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1])
def read(n):return json.loads((p/n).read_text(),parse_float=Decimal)
assert read("before-stake.json")["chainwork"]==read("after-stake.json")["chainwork"]
assert (p/"consumed-kernel.txt").read_text().strip() in ("","null")
assert read("principal-before.json")["value"]==read("principal-after.json")["value"]
assert read("stake-reward.json")["value"]>0
print("PASS: native signed stake, unchanged principal, reward and zero computational work credit")
PY
echo "=== RANDOMX CONTINUATION AND REORGANISATION ==="
rpc generatetodescriptor 1 "pk($PUB)" >"$ROOT/work-after-stake.json"
test "$(rpc getblockcount)" = 514
TIP="$(rpc getbestblockhash)"
rpc getblockchaininfo >"$ROOT/after-work.json"
rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-before.json"
rpc invalidateblock "$STAKE"
test "$(rpc getblockcount)" = 512
rpc gettxout "$KERNEL" 0 >"$ROOT/restored-principal.json"
rpc reconsiderblock "$STAKE"
test "$(rpc getbestblockhash)" = "$TIP"
stop
start
test "$(rpc getbestblockhash)" = "$TIP"
rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-after.json"
for ((n=0;n<120;n++)); do
    rpc getindexinfo >"$ROOT/index.json"
    if python3 - "$ROOT/index.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1])).get("coinstatsindex",{})
assert d.get("synced") and d.get("best_block_height")==514
PY
    then break; fi
    sleep 1
done
rpc -named gettxoutsetinfo hash_type=muhash use_index=true >"$ROOT/index-after.json"
python3 - "$ROOT" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1])
def read(n):return json.loads((p/n).read_text(),parse_float=Decimal)
assert len(read("bootstrap.json"))==512
assert int(read("after-work.json")["chainwork"],16)>int(read("after-stake.json")["chainwork"],16)
assert read("restored-principal.json")["value"]==read("principal-before.json")["value"]
a=read("direct-before.json")
for n in ("direct-after.json","index-after.json"):
    b=read(n)
    assert all(a[k]==b[k] for k in ("bestblock","height","muhash","total_amount","txouts")),n
print("PASS: actual mature hybrid chain, signed stake admission, RandomX continuation, rollback/reconsider and persisted indexed commitment")
PY
stop
