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
RESUME="${3:-}"
if [[ -n "$RESUME" ]]; then
    ROOT="$(realpath -e "$RESUME")"
    [[ "$ROOT" == "$HOME"/uminta-wallet-select-u06.* && "$(dirname "$ROOT")" == "$HOME" ]]
    test ! -e "$ROOT/node/umintad.pid"
    test ! -e "$ROOT/node/regtest/umintad.pid"
    test -s "$ROOT/fresh-wallet.json"
    test ! -e "$ROOT/fresh-mined.json"
    test ! -e "$ROOT/public-stake-descriptor.txt"
    EXPECTED="$(python3 - "$ROOT" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1])
def read(n): return json.loads((p/n).read_text(),parse_float=Decimal)
a,b=map(read,("first.json","second.json"))
assert (a["kernel_txid"],a["kernel_vout"])!=(b["kernel_txid"],b["kernel_vout"])
before,after,reward=map(read,("principal-before.json","principal-after.json","reward.json"))
assert before["value"]==after["value"] and before["scriptPubKey"]["hex"]==after["scriptPubKey"]["hex"]
assert reward["value"]>0
assert read("fresh-wallet.json")["name"]=="wallet-generated-staking"
assert (p/"wallet-balances.json").stat().st_size>0
print(b["hash"])
PY
)"
    cp -p "$ROOT/node/uminta.conf" "$ROOT/uminta.conf.pre-resume-$(date -u +%Y%m%d-%H%M%S)"
    echo "PASS: preserved prior wallet-selection and stake-reward evidence; resume at fresh descriptor"
else
    ROOT="$(mktemp -d "$HOME/uminta-wallet-select-u06.XXXXXX")"
    mkdir "$ROOT/node"
    cp -a "$SOURCE/a/regtest" "$ROOT/node/regtest"
    rm -f "$ROOT/node/regtest/.cookie"
fi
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
if [[ -z "$RESUME" ]]; then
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
echo "PASS: scoped automatic mature P2PK wallet kernel selection and lock exclusion"
fi

echo "=== FRESH WALLET-OWNED STAKING PRINCIPAL ==="
FRESH="wallet-generated-staking"
if [[ -z "$RESUME" ]]; then
    rpc -named createwallet wallet_name="$FRESH" load_on_startup=true >"$ROOT/fresh-wallet.json"
else
    rpc -rpcwallet="$FRESH" getwalletinfo >"$ROOT/fresh-wallet-resume-info.json"
fi
DESC="$(rpc getqualificationstakedescriptor "$FRESH")"
printf '%s\n' "$DESC" >"$ROOT/public-stake-descriptor.txt"
python3 - "$ROOT/public-stake-descriptor.txt" <<'PY'
import re,sys
assert re.fullmatch(r"pk\((02|03)[0-9a-f]{64}\)#[a-z0-9]{8}",open(sys.argv[1]).read().strip())
PY
rpc generatetodescriptor 1 "$DESC" 1000000 >"$ROOT/fresh-mined.json"
NEW="$(python3 - "$ROOT/fresh-mined.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
assert len(d)==1
print(d[0])
PY
)"
test "$(rpc getbestblockhash)" = "$NEW"
rpc getblock "$NEW" >"$ROOT/fresh-block.json"
NEW_TX="$(python3 - "$ROOT/fresh-block.json" <<'PY'
import json,sys
print(json.load(open(sys.argv[1]))["tx"][0])
PY
)"
rpc -rpcwallet="$FRESH" gettransaction "$NEW_TX" >"$ROOT/fresh-mined-tx.json"
python3 - "$ROOT/fresh-mined-tx.json" <<'PY'
import json,sys
from decimal import Decimal
d=json.load(open(sys.argv[1]),parse_float=Decimal)
assert any(x["category"]=="immature" and x["amount"]>0 for x in d["details"])
print("PASS: fresh wallet-generated P2PK principal receives an actual mining reward")
PY
if rpc createqualificationstake 0 "$FRESH" >"$ROOT/immature-stdout.txt" 2>"$ROOT/immature-reject.txt"; then
    echo "FAIL: immature stake unexpectedly constructed" >&2; exit 1
fi
grep -F "No mature eligible P2PK staking kernel" "$ROOT/immature-reject.txt"
echo "PASS: immature wallet-generated principal cannot stake"

stop_wait() {
    rpc stop
    for ((i=0;i<120;i++)); do
        [[ ! -f "$ROOT/node/umintad.pid" ]] && break
        sleep 1
    done
    test ! -f "$ROOT/node/umintad.pid"
}
echo "=== REOPEN FRESH WALLET AND CHECK PERSISTENT OWNERSHIP ==="
stop_wait
"$BUILD/bin/umintad" -datadir="$ROOT/node" -conf="$ROOT/node/uminta.conf" -chain=regtest -pid="$ROOT/node/umintad.pid" -daemonwait
test "$(rpc getbestblockhash)" = "$NEW"
rpc -rpcwallet="$FRESH" gettransaction "$NEW_TX" >"$ROOT/fresh-reopened-tx.json"
python3 - "$ROOT" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1])
def read(n):return json.loads((p/n).read_text(),parse_float=Decimal)
a,b=map(read,("fresh-mined-tx.json","fresh-reopened-tx.json"))
assert a["txid"]==b["txid"] and a["details"]==b["details"]
print("PASS: wallet-generated principal ownership survives restart")
PY
echo "=== LOCKED FRESH WALLET REJECTION ==="
# Disposable test wallet only; never pass a real wallet passphrase.
PASS="$(python3 -c 'import secrets;print(secrets.token_hex(32))')"
rpc -rpcwallet="$FRESH" encryptwallet "$PASS" >"$ROOT/encrypt-result.txt"
unset PASS
rpc -rpcwallet="$FRESH" getwalletinfo >"$ROOT/locked-wallet.json"
python3 - "$ROOT/locked-wallet.json" <<'PY'
import json,sys
assert json.load(open(sys.argv[1]))["unlocked_until"]==0
PY
if rpc getqualificationstakedescriptor "$FRESH" >"$ROOT/locked-descriptor-stdout.txt" 2>"$ROOT/locked-descriptor-reject.txt"; then
    echo "FAIL: locked wallet descriptor unexpectedly generated" >&2; exit 1
fi
grep -F "Unlocked local descriptor wallet required" "$ROOT/locked-descriptor-reject.txt"
if rpc createqualificationstake 0 "$FRESH" >"$ROOT/locked-stake-stdout.txt" 2>"$ROOT/locked-stake-reject.txt"; then
    echo "FAIL: locked wallet stake unexpectedly constructed" >&2; exit 1
fi
grep -F "Unlocked local signing wallet required" "$ROOT/locked-stake-reject.txt"
echo "PASS: locked wallet rejects new staking descriptor and stake signing"
rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/direct-after.json"
stop_wait
echo "PASS: scoped wallet stake selection, fresh principal, restart and locked-wallet campaign"
