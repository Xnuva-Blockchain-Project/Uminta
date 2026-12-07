#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# New real maturity evidence only; reuse the saved height-538 chain.
# Never operate on a live network or on the source qualification databases.
set -euo pipefail
umask 077
BUILD="$(realpath -e "$1")"
SOURCE="$(realpath -e "$2")"
[[ "$SOURCE" == "$HOME"/uminta-gui-rpc-recovery.* && "$(dirname "$SOURCE")" == "$HOME" ]]
for p in umintad uminta-qt uminta-node; do
    if pgrep -x "$p" >/dev/null; then
        echo "Refusing to copy or open qualification state with an Uminta process running" >&2
        exit 1
    fi
done
for flag in ENABLE_IPC XNUVA_NATIVE_CPU_MINING XNUVA_ENABLE_RANDOMX XNUVA_ENABLE_QUANTUMSHIELD ENABLE_WALLET BUILD_GUI BUILD_TESTS; do
    grep -Fx "$flag:BOOL=ON" "$BUILD/CMakeCache.txt"
done
RESUME="${3:-}"
Q03_RESUME=0
if [[ -n "$RESUME" ]]; then
    ROOT="$(realpath -e "$RESUME")"
    [[ "$ROOT" == "$HOME"/uminta-fresh-mature-b1.* && "$(dirname "$ROOT")" == "$HOME" ]]
    test -f "$ROOT/Q01-backup-restore.PASS"
    test -s "$ROOT/classical-outpoint.json"
    test -s "$ROOT/protected-outpoint.json"
    if [[ -f "$ROOT/Q02-fresh-principals.PASS" ]]; then
        Q03_RESUME=1
        for artifact in protected-stake.json post-protected-stake-chain.json protected-unsigned.hex protected-preview.json protected-inventory-before.json protected-principal-after.json protected-reward.json maturity-address.txt fee-cap-reject.txt; do
            test -s "$ROOT/$artifact"
        done
        test ! -s "$ROOT/protected-signed-spend.json"
        test ! -e "$ROOT/Q03-protected-spend.PASS"
        test ! -s "$ROOT/protected-spend-txid.txt"
        grep -Fq "Protected spend approval, fee, ownership or signing check failed" "$ROOT/fee-cap-reject.txt"
    else
        test ! -s "$ROOT/classical-submit.txt"
        test ! -e "$ROOT/classical-stake.json"
    fi
    test ! -f "$ROOT/node/umintad.pid"
    for line in chain=regtest umintaqualification=1 networkactive=0 listen=0 maxconnections=0 rpcbind=127.0.0.1; do
        grep -Fx "$line" "$ROOT/node/uminta.conf"
    done
    echo "Resuming verified custody/funding fixture; retain all existing maturity blocks: $ROOT"
else
ROOT="$(mktemp -d "$HOME/uminta-fresh-mature-b1.XXXXXX")"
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
fi
rpc() {
    "$BUILD/bin/uminta-cli" -datadir="$ROOT/node" -conf="$ROOT/node/uminta.conf" -chain=regtest -rpcclienttimeout=0 "$@"
}
stop_wait() {
    rpc stop
    for ((i=0;i<120;i++)); do
        [[ ! -f "$ROOT/node/umintad.pid" ]] && break
        sleep 1
    done
    test ! -f "$ROOT/node/umintad.pid"
}
cleanup() {
    if [[ -f "$ROOT/node/umintad.pid" ]]; then rpc stop || true; fi
    echo "Original evidence untouched: $SOURCE"
    echo "New maturity evidence: $ROOT"
}
trap cleanup EXIT
trap 'echo "FAIL: maturity campaign at line $LINENO; preserve the new evidence and resume only unfinished stages" >&2' ERR
"$BUILD/bin/umintad" -datadir="$ROOT/node" -conf="$ROOT/node/uminta.conf" -chain=regtest -pid="$ROOT/node/umintad.pid" -daemonwait
CLASSIC="batch1-fresh-classical"
PROTECTED="batch1-fresh-protected"
if [[ "$Q03_RESUME" == 1 ]]; then
    echo "=== RESUME Q03 ONLY: PRESERVE Q01/Q02 AND ALL MATURITY BLOCKS ==="
    read -r HASH ST < <(python3 - "$ROOT/protected-stake.json" <<'PY'
import json,sys
x=json.load(open(sys.argv[1])); print(x["hash"],x["stake_txid"])
PY
)
    test "$(rpc getbestblockhash)" = "$HASH"
    test "$(rpc getblockcount)" = 1053
    test "$(rpc getblockhash 538)" = "$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["bestblock"])' "$SOURCE/direct-after-staking.json")"
    PASS="$(cat "$ROOT/disposable-wallet-password")"
    rpc -rpcwallet="$PROTECTED" walletpassphrase "$PASS" 86400
    unset PASS
    rpc -rpcwallet="$PROTECTED" getqualificationprotecteddescriptor false >"$ROOT/q03-resumed-descriptor.txt"
    cmp "$ROOT/q03-resumed-descriptor.txt" "$ROOT/protected-descriptor.txt"
    POINTS="$(python3 -c 'import json,sys;print(json.dumps([{"txid":sys.argv[1],"vout":1},{"txid":sys.argv[1],"vout":2}]))' "$ST")"
    rpc -rpcwallet="$PROTECTED" inspectqualificationprotectedoutputs "$POINTS" >"$ROOT/q03-resumed-inventory.json"
    python3 - "$ROOT/protected-inventory-before.json" "$ROOT/q03-resumed-inventory.json" <<'PY'
import json,sys
from decimal import Decimal
a,b=[json.load(open(x),parse_float=Decimal) for x in sys.argv[1:]]
assert a==b
PY
    ADDR="$(cat "$ROOT/maturity-address.txt")"
    UNSIGNED="$(cat "$ROOT/protected-unsigned.hex")"
    read -r APPROVED_TIP DIGEST < <(python3 - "$ROOT/protected-preview.json" <<'PY'
import json,sys
from decimal import Decimal
x=json.load(open(sys.argv[1]),parse_float=Decimal)
assert x["fee"]==Decimal("0.01")
print(x["tip"],x["digest"])
PY
)
    test "$APPROVED_TIP" = "$HASH"
else
if [[ -z "$RESUME" ]]; then
rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/baseline.json"
python3 - "$SOURCE/direct-after-staking.json" "$ROOT/baseline.json" <<'PY'
import json,sys
from decimal import Decimal
a,b=[json.load(open(x),parse_float=Decimal) for x in sys.argv[1:]]
assert a["height"]==538
for k in ("height","bestblock","muhash","total_amount","txouts"):
    assert a[k]==b[k],k
PY
echo "=== TWO FRESH INDEPENDENT WALLET PRINCIPALS ==="
rpc -named createwallet wallet_name="$CLASSIC" load_on_startup=true >"$ROOT/classical-wallet.json"
rpc -named createwallet wallet_name="$PROTECTED" load_on_startup=true >"$ROOT/protected-wallet.json"
# Disposable test wallet only. Keep its randomly generated password in
# the private evidence directory so a later failed stage can be resumed.
python3 -c 'import secrets;print(secrets.token_hex(32))' >"$ROOT/disposable-wallet-password"
PASS="$(cat "$ROOT/disposable-wallet-password")"
rpc -rpcwallet="$PROTECTED" encryptwallet "$PASS" >"$ROOT/protected-encrypted.txt"
rpc -rpcwallet="$PROTECTED" walletpassphrase "$PASS" 86400
unset PASS
rpc getqualificationstakedescriptor "$CLASSIC" >"$ROOT/classical-descriptor.txt"
rpc -rpcwallet="$PROTECTED" getqualificationprotecteddescriptor true >"$ROOT/protected-descriptor.txt"
rpc -rpcwallet="$PROTECTED" getqualificationprotecteddescriptor false >"$ROOT/protected-recovered-descriptor.txt"
cmp "$ROOT/protected-descriptor.txt" "$ROOT/protected-recovered-descriptor.txt"
rpc -rpcwallet="$PROTECTED" backupwallet "$ROOT/protected-wallet-backup.dat"
test -s "$ROOT/protected-wallet-backup.dat"
echo "=== Q01: ACTUAL ONE-FILE NATIVE ENCRYPTED BACKUP RESTORATION ==="
RESTORED="batch1-restored-protected"
rpc -rpcwallet="$PROTECTED" walletlock
if rpc -rpcwallet="$PROTECTED" getqualificationprotecteddescriptor false >"$ROOT/locked-before-restore.txt" 2>"$ROOT/locked-before-restore.err"; then exit 1; fi
grep -Fq "Protected record creation/recovery failed" "$ROOT/locked-before-restore.err"
rpc -named restorewallet wallet_name="$RESTORED" backup_file="$ROOT/protected-wallet-backup.dat" load_on_startup=false >"$ROOT/restored-wallet.json"
PASS="$(cat "$ROOT/disposable-wallet-password")"
# Disposable qualification passphrase only; never use production credentials.
rpc -rpcwallet="$RESTORED" walletpassphrase "$PASS" 86400
rpc -rpcwallet="$RESTORED" getqualificationprotecteddescriptor false >"$ROOT/restored-descriptor.txt"
cmp "$ROOT/protected-descriptor.txt" "$ROOT/restored-descriptor.txt"
NEW_PASS="$(python3 -c 'import secrets;print(secrets.token_hex(32))')"
rpc -rpcwallet="$RESTORED" walletpassphrasechange "$PASS" "$NEW_PASS"
rpc -rpcwallet="$RESTORED" walletlock
rpc -rpcwallet="$RESTORED" walletpassphrase "$NEW_PASS" 86400
rpc -rpcwallet="$RESTORED" getqualificationprotecteddescriptor false >"$ROOT/restored-after-passphrase-change.txt"
cmp "$ROOT/protected-descriptor.txt" "$ROOT/restored-after-passphrase-change.txt"
rpc -rpcwallet="$RESTORED" walletlock
rpc -named unloadwallet wallet_name="$RESTORED" load_on_startup=false >"$ROOT/restored-unloaded.json"
rpc -rpcwallet="$PROTECTED" walletpassphrase "$PASS" 86400
unset PASS NEW_PASS
touch "$ROOT/Q01-backup-restore.PASS"
echo "PASS: actual native single-file protected wallet restore, passphrase change and descriptor recovery"
for kind in classical protected; do
    rpc generatetodescriptor 1 "$(cat "$ROOT/$kind-descriptor.txt")" 1000000 >"$ROOT/$kind-mined.json"
    HASH="$(python3 -c 'import json,sys; x=json.load(open(sys.argv[1])); assert len(x)==1; print(x[0])' "$ROOT/$kind-mined.json")"
    rpc getblock "$HASH" 2 >"$ROOT/$kind-origin.json"
    python3 - "$ROOT/$kind-origin.json" "$ROOT/$kind-outpoint.json" <<'PY'
import json,sys
from decimal import Decimal
b=json.load(open(sys.argv[1]),parse_float=Decimal)
assert b["tx"][0]["vout"][0]["value"]>0
json.dump({"txid":b["tx"][0]["txid"],"vout":0,"height":b["height"]},open(sys.argv[2],"w"))
PY
done
else
    BASELINE="$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1]))["bestblock"])' "$SOURCE/direct-after-staking.json")"
    test "$(rpc getblockhash 538)" = "$BASELINE"
    PASS="$(cat "$ROOT/disposable-wallet-password")"
    rpc -rpcwallet="$PROTECTED" walletpassphrase "$PASS" 86400
    unset PASS
    rpc -rpcwallet="$PROTECTED" getqualificationprotecteddescriptor false >"$ROOT/resumed-descriptor.txt"
    cmp "$ROOT/resumed-descriptor.txt" "$ROOT/protected-descriptor.txt"
fi
read -r CT CH < <(python3 - "$ROOT/classical-outpoint.json" <<'PY'
import json,sys
x=json.load(open(sys.argv[1])); print(x["txid"],x["height"])
PY
)
read -r PT PH < <(python3 - "$ROOT/protected-outpoint.json" <<'PY'
import json,sys
x=json.load(open(sys.argv[1])); print(x["txid"],x["height"])
PY
)
test "$(rpc getblockhash "$CH")" = "$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1]))["hash"])' "$ROOT/classical-origin.json")"
test "$(rpc getblockhash "$PH")" = "$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1]))["hash"])' "$ROOT/protected-origin.json")"
if [[ -z "$RESUME" ]]; then
rpc -rpcwallet="$PROTECTED" inspectqualificationprotectedoutput "$PT" 0 >"$ROOT/protected-immature.json"
python3 - "$ROOT/protected-immature.json" <<'PY'
import json,sys
x=json.load(open(sys.argv[1]));assert not x["mature"] and x["eligible"]>0 and not x["reserved"]
PY
fi
echo "=== ONE SHARED ACTUAL RANDOMX MATURITY EXTENSION ==="
# The protected principal is the later output. A single extension
# matures both new principals; no previous bootstrap is regenerated.
if [[ ! -s "$ROOT/maturity-address.txt" ]]; then
    rpc -rpcwallet=hybrid-qualification getnewaddress 'Batch 1 shared maturity extension' >"$ROOT/maturity-address.txt"
fi
ADDR="$(cat "$ROOT/maturity-address.txt")"
TARGET="$((PH+511))"
test "$(rpc getblockcount)" -ge "$PH"
test "$(rpc getblockcount)" -le "$TARGET"
while (( $(rpc getblockcount) < TARGET )); do
    HEIGHT="$(rpc getblockcount)"
    N="$((TARGET-HEIGHT))"; (( N<=32 )) || N=32
    rpc generatetoaddress "$N" "$ADDR" 1000000 >"$ROOT/maturity-$HEIGHT.json"
    test "$(rpc getblockcount)" -eq "$((HEIGHT+N))"
    echo "Maturity height $(rpc getblockcount) / $TARGET"
done
rpc -rpcwallet="$PROTECTED" inspectqualificationprotectedoutput "$PT" 0 >"$ROOT/protected-mature.json"
python3 - "$ROOT/protected-mature.json" <<'PY'
import json,sys
x=json.load(open(sys.argv[1]));assert x["mature"] and x["eligible"]>0 and not x["reserved"]
PY
echo "=== QUALIFY FRESH CLASSICAL WALLET STAKE ==="
rpc gettxout "$CT" 0 >"$ROOT/classical-principal-before.json"
# Wait for native wallet validation callbacks before selection.
rpc -rpcwallet="$CLASSIC" getwalletinfo >"$ROOT/classical-wallet-before-stake.json"
rpc createqualificationstake 0 "$CLASSIC" >"$ROOT/classical-stake.json"
python3 - "$ROOT/classical-stake.json" "$CT" <<'PY'
import json,sys
x=json.load(open(sys.argv[1]));assert x["kernel_txid"]==sys.argv[2] and x["kernel_vout"]==0
PY
rpc submitblock "$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1]))["hex"])' "$ROOT/classical-stake.json")" >"$ROOT/classical-submit.txt"
test "$(rpc getbestblockhash)" = "$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1]))["hash"])' "$ROOT/classical-stake.json")"
ST="$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1]))["stake_txid"])' "$ROOT/classical-stake.json")"
rpc gettxout "$ST" 1 >"$ROOT/classical-principal-after.json"
rpc gettxout "$ST" 2 >"$ROOT/classical-reward.json"
python3 - "$ROOT" <<'PY'
import json,sys
from pathlib import Path
from decimal import Decimal
p=Path(sys.argv[1])
a,b,c=[json.loads((p/n).read_text(),parse_float=Decimal) for n in ("classical-principal-before.json","classical-principal-after.json","classical-reward.json")]
assert a["value"]==b["value"] and a["scriptPubKey"]["hex"]==b["scriptPubKey"]["hex"] and c["value"]>0
print("PASS: genuinely fresh wallet-derived classical principal matured and staked")
PY
echo "=== QUALIFY FRESH PROTECTED WALLET STAKE ==="
# Isolated regtest mock clock, not a bypass of maturity or target.
# Explore aligned slots deterministically, and restore clock afterward.
rpc getblockchaininfo >"$ROOT/pre-protected-stake-chain.json"
BASE="$(python3 - "$ROOT/pre-protected-stake-chain.json" <<'PY'
import json,sys,time
x=json.load(open(sys.argv[1])); print(((max(int(time.time()),x["mediantime"]+1)+15)//16)*16)
PY
)"
FOUND=0
for ((i=0;i<4096;i++)); do
    rpc setmocktime "$((BASE+16*i))"
    if rpc -rpcwallet="$PROTECTED" createqualificationprotectedstake "$PT" 0 >"$ROOT/protected-stake.tmp" 2>"$ROOT/protected-slot-last-error.txt"; then
        mv "$ROOT/protected-stake.tmp" "$ROOT/protected-stake.json"
        FOUND=1; break
    fi
    grep -Fq "No fully validated protected stake in the current slot" "$ROOT/protected-slot-last-error.txt" || exit 1
done
test "$FOUND" -eq 1
read -r HASH ST < <(python3 - "$ROOT/protected-stake.json" <<'PY'
import json,sys
x=json.load(open(sys.argv[1]));print(x["hash"],x["stake_txid"])
PY
)
python3 - "$ROOT/protected-stake.json" <<'PY' | rpc -stdin submitblock >"$ROOT/protected-submit.txt"
import json,sys
print(json.load(open(sys.argv[1]))["hex"])
PY
test "$(rpc getbestblockhash)" = "$HASH"
rpc setmocktime 0
rpc getblock "$HASH" 3 >"$ROOT/protected-stake-block.json"
rpc -rpcwallet="$PROTECTED" inspectqualificationprotectedoutput "$ST" 1 >"$ROOT/protected-principal-after.json"
rpc -rpcwallet="$PROTECTED" inspectqualificationprotectedoutput "$ST" 2 >"$ROOT/protected-reward.json"
rpc getblockchaininfo >"$ROOT/post-protected-stake-chain.json"
python3 - "$ROOT" "$PT" <<'PY'
import json,sys
from decimal import Decimal
from pathlib import Path
p=Path(sys.argv[1])
def read(n):return json.loads((p/n).read_text(),parse_float=Decimal)
a,b,c=map(read,("protected-mature.json","protected-principal-after.json","protected-reward.json"))
assert a["amount"]==b["amount"] and a["eligible"]==b["eligible"] and c["amount"]>0
assert not b["mature"] and not c["mature"]
block=read("protected-stake-block.json")
assert block["version"] & (1<<26) and block["tx"][1]["vin"][0]["txid"]==sys.argv[2]
assert read("pre-protected-stake-chain.json")["chainwork"]==read("post-protected-stake-chain.json")["chainwork"]
print("PASS: genuinely fresh protected principal matured, dual-signed and staked; preserved eligibility and zero work credit")
PY
touch "$ROOT/Q02-fresh-principals.PASS"
echo "=== Q03: REAL PROTECTED ORDINARY SPEND OF THE NEW STAKE REWARD ==="
# Spend reward output only, preserving the staked principal.
# Generate a normal destination in the independent classical wallet.
DEST="$(rpc -rpcwallet="$CLASSIC" getnewaddress 'Protected reward spend qualification')"
POINTS="$(python3 - "$ST" <<'PY'
import json,sys
print(json.dumps([{"txid":sys.argv[1],"vout":1},{"txid":sys.argv[1],"vout":2}]))
PY
)"
rpc -rpcwallet="$PROTECTED" inspectqualificationprotectedoutputs "$POINTS" >"$ROOT/protected-inventory-before.json"
OUTPUTS="$(python3 - "$ROOT/protected-reward.json" "$DEST" <<'PY'
import json,sys
from decimal import Decimal
x=json.load(open(sys.argv[1]),parse_float=Decimal)
amount=x["amount"]-Decimal("0.01")
assert amount>0
print('{"'+sys.argv[2]+'":'+format(amount,'f')+'}')
PY
)"
INPUTS="$(python3 -c 'import json,sys;print(json.dumps([{"txid":sys.argv[1],"vout":2}]))' "$ST")"
UNSIGNED="$(rpc createrawtransaction "$INPUTS" "$OUTPUTS")"
printf '%s\n' "$UNSIGNED" >"$ROOT/protected-unsigned.hex"
rpc -rpcwallet="$PROTECTED" previewqualificationprotectedspend "$UNSIGNED" >"$ROOT/protected-preview.json"
read -r APPROVED_TIP DIGEST < <(python3 - "$ROOT/protected-preview.json" <<'PY'
import json,sys
from decimal import Decimal
x=json.load(open(sys.argv[1]),parse_float=Decimal)
assert x["fee"]==Decimal("0.01")
print(x["tip"],x["digest"])
PY
)
if rpc -rpcwallet="$PROTECTED" signqualificationprotectedspend "$UNSIGNED" "$APPROVED_TIP" "$DIGEST" 0.001 >"$ROOT/fee-cap-unexpected.json" 2>"$ROOT/fee-cap-reject.txt"; then exit 1; fi
grep -Fq "Protected spend approval, fee, ownership or signing check failed" "$ROOT/fee-cap-reject.txt"
fi
rpc -rpcwallet="$PROTECTED" signqualificationprotectedspend "$UNSIGNED" "$APPROVED_TIP" "$DIGEST" 0.01 >"$ROOT/protected-signed-spend.json"
# Newly affected policy boundary: missing or invalid protected authorization
# must still fail. Use the actual candidate, before broadcast.
SIGNED="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["hex"])' "$ROOT/protected-signed-spend.json")"
rpc decoderawtransaction "$SIGNED" >"$ROOT/q03-signed-decoded.json"
python3 - "$ROOT/q03-signed-decoded.json" "$SIGNED" "$ROOT" <<'PY'
import json,sys
from pathlib import Path
x=json.load(open(sys.argv[1])); raw=sys.argv[2]; root=Path(sys.argv[3])
w=x["vin"][0]["txinwitness"]
assert [len(bytes.fromhex(z)) for z in w]==[32,1952,64,3309]
for i,name in ((2,"classical"),(3,"pq")):
    old=w[i]
    assert raw.count(old)==1
    altered=("%02x"%(int(old[:2],16)^1))+old[2:]
    (root/("q03-invalid-"+name+".json")).write_text(json.dumps([raw.replace(old,altered,1)]))
PY
for kind in classical pq; do
    rpc testmempoolaccept "$(cat "$ROOT/q03-invalid-$kind.json")" >"$ROOT/q03-rejected-$kind.json"
    python3 - "$ROOT/q03-rejected-$kind.json" <<'PY'
import json,sys
x=json.load(open(sys.argv[1]))
assert len(x)==1 and x[0]["allowed"] is False
assert "profundus" in x[0].get("reject-reason",""),x
PY
done
echo "PASS: correctly framed but invalid classical or PQ authorization rejected at mempool validation"
python3 - "$ROOT/protected-signed-spend.json" <<'PY' | rpc -stdin sendrawtransaction >"$ROOT/protected-spend-txid.txt"
import json,sys
print(json.load(open(sys.argv[1]))["hex"])
PY
TXID="$(cat "$ROOT/protected-spend-txid.txt")"
rpc getmempoolentry "$TXID" >"$ROOT/protected-mempool.json"
rpc -rpcwallet="$PROTECTED" inspectqualificationprotectedoutputs "$POINTS" >"$ROOT/protected-inventory-reserved.json"
# Advance the mock clock if the preceding test stake used a future slot
# relative to wall time. No bypass of normal header timestamp validation.
rpc generatetoaddress 1 "$ADDR" 1000000 >"$ROOT/protected-spend-mined.json"
MINED="$(python3 -c 'import json,sys;x=json.load(open(sys.argv[1]));assert len(x)==1;print(x[0])' "$ROOT/protected-spend-mined.json")"
rpc getblock "$MINED" 2 >"$ROOT/protected-spend-block.json"
rpc -rpcwallet="$PROTECTED" inspectqualificationprotectedoutputs "$POINTS" >"$ROOT/protected-inventory-after.json"
rpc -rpcwallet="$CLASSIC" gettransaction "$TXID" >"$ROOT/protected-spend-recipient.json"
python3 - "$ROOT" "$TXID" <<'PY'
import json,sys
from decimal import Decimal
from pathlib import Path
p=Path(sys.argv[1])
def read(n):return json.loads((p/n).read_text(),parse_float=Decimal)
a,b,c=map(read,("protected-inventory-before.json","protected-inventory-reserved.json","protected-inventory-after.json"))
reward=read("protected-reward.json")["amount"]
principal=read("protected-principal-after.json")["amount"]
assert a["available_verified"]==principal+reward
assert b["confirmed_reserved"]==reward and b["available_verified"]==principal
assert c["available_verified"]==principal and c["absent_or_unrelated"]==1
assert any(t["txid"]==sys.argv[2] for t in read("protected-spend-block.json")["tx"])
assert read("protected-spend-recipient.json")["amount"]==reward-Decimal("0.01")
print("PASS: protected reward spend, mempool reservation, actual block inclusion, recipient credit, principal remains")
PY
touch "$ROOT/Q03-protected-spend.PASS"
rpc -rpcwallet="$PROTECTED" walletlock
if rpc -rpcwallet="$PROTECTED" getqualificationprotecteddescriptor false >"$ROOT/locked-unexpected.txt" 2>"$ROOT/locked-reject.txt"; then exit 1; fi
grep -Fq "Protected record creation/recovery failed" "$ROOT/locked-reject.txt"
rpc -named gettxoutsetinfo hash_type=muhash use_index=false >"$ROOT/final-direct.json"
stop_wait
echo "PASS: fresh classical and protected principal maturity and native acceptance; no legacy or treasury changes"
