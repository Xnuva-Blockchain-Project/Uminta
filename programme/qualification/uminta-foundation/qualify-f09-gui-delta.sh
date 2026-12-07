#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Only new/changed paths. Never operate on the original evidence or mainnet.
set -euo pipefail
umask 077
BUILD="$(realpath -e "$1")"
SOURCE="$(realpath -e "$2")"
PWFILE="$(realpath -e "$3")"
[[ "$SOURCE" == "$HOME/uminta-staking-cancellation.gitTnV" ]]
[[ "$PWFILE" == "$HOME/uminta-fresh-mature-b1.ueuBHh/disposable-wallet-password" ]]
test -s "$PWFILE"
test -t 0
test -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}"
for binary in umintad uminta-qt uminta-node uminta-gui; do
    if pgrep -x "$binary" >/dev/null; then echo "FAIL: $binary running"; exit 1; fi
done
ROOT="$(mktemp -d "$HOME/uminta-f09-gui-delta.XXXXXX")"
mkdir "$ROOT/a"
cp -a --reflink=auto "$SOURCE/a/regtest" "$ROOT/a/"
rm -f "$ROOT/a/regtest/.cookie"
PORT="$(python3 - <<'PY'
import socket
with socket.socket() as s:
    s.bind(("127.0.0.1",0))
    print(s.getsockname()[1])
PY
)"
WALLET=batch1-fresh-protected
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
rpcport=$PORT
wallet=$WALLET
coinstatsindex=1
persistmempool=0
EOF
rpc() {
    "$BUILD/bin/uminta-cli" -datadir="$ROOT/a" -conf="$ROOT/a/uminta.conf" -chain=regtest -rpcclienttimeout=60 "$@"
}
GUI_PID=""
cleanup() {
    if [[ -n "$GUI_PID" ]] && kill -0 "$GUI_PID" 2>/dev/null; then
        rpc stop >/dev/null 2>&1 || true
    fi
    echo "Preserved prior evidence: $SOURCE"
    echo "New evidence: $ROOT"
}
trap cleanup EXIT
trap 'echo "FAIL: targeted delta at line $LINENO; preserve all evidence" >&2' ERR
BEFORE="$(wc -l < "$ROOT/a/regtest/debug.log")"
LOG="$ROOT/a/regtest/debug.log"
echo "=== START CORRECTED GUI (ISOLATED REGTEST) ==="
XDG_CONFIG_HOME="$ROOT/xdg-config" XDG_DATA_HOME="$ROOT/xdg-data" \
    "$BUILD/bin/uminta-qt" -datadir="$ROOT/a" -conf="$ROOT/a/uminta.conf" -chain=regtest -lang=en >"$ROOT/gui.log" 2>&1 &
GUI_PID=$!
READY=0
for ((i=0;i<600;i++)); do
    kill -0 "$GUI_PID"
    if rpc getblockchaininfo >"$ROOT/opened.json" 2>/dev/null && rpc -rpcwallet="$WALLET" getwalletinfo >"$ROOT/wallet-open.json" 2>/dev/null; then READY=1; break; fi
    sleep 1
done
test "$READY" = 1
rpc getnetworkinfo | python3 -c 'import json,sys; assert json.load(sys.stdin)["networkactive"] is False'
rpc getquantumshieldinfo >"$ROOT/shield.json"
python3 - "$ROOT/shield.json" <<'PY'
import json,sys
s=json.load(open(sys.argv[1]))
assert s["chain"]=="regtest" and s["operational_regtest_enforcement"] is True
assert s["provider_available"] is True
assert s["consensus_integrated"] is False and s["activation_status"]=="not_configured"
print("PASS: operational regtest status distinct from production activation")
PY
printf '%s\n%s\n' "$(cat "$PWFILE")" 86400 | rpc -rpcwallet="$WALLET" -stdin walletpassphrase
rpc -rpcwallet="$WALLET" getqualificationprotectedwallet >"$ROOT/eligible.json"
python3 - "$ROOT/eligible.json" <<'PY'
import json,sys
from decimal import Decimal
x=json.load(open(sys.argv[1]),parse_float=Decimal)
assert x["coverage"]=="full-rescan"
assert x["eligible_amount"]>=0
assert bool(x["eligible"])==(x["eligible_amount"]>0)
print("Eligible protected outputs:",len(x["eligible"]),"eligible amount:",x["eligible_amount"])
PY
echo "=== F08: ACTUAL INVALID PROTECTED STAKE PROOF ==="
TIP="$(rpc getbestblockhash)"
# Selection never submits. Wait for a genuinely valid, fully checked candidate.
if python3 - "$ROOT/eligible.json" <<'PY'
import json,sys
sys.exit(0 if json.load(open(sys.argv[1]))["eligible"] else 1)
PY
then
    POINTS="$(python3 - "$ROOT/eligible.json" <<'PY'
import json,sys
print(json.dumps(json.load(open(sys.argv[1]))["eligible"][:16],separators=(",",":")))
PY
)"
    FOUND=0
    for ((i=0;i<30;i++)); do
        rpc -rpcwallet="$WALLET" selectqualificationprotectedstake "$POINTS" >"$ROOT/protected-candidate.json"
        if python3 - "$ROOT/protected-candidate.json" <<'PY'
import json,sys
s=open(sys.argv[1]).read().strip()
x=json.loads(s) if s else None
sys.exit(0 if isinstance(x,dict) and "hex" in x else 1)
PY
        then FOUND=1; break; fi
        sleep 16
    done
    if [[ "$FOUND" == 1 ]]; then
        python3 - "$ROOT/protected-candidate.json" <<'PY' >"$ROOT/invalid-protected-stake.hex"
import json,sys
b=bytearray.fromhex(json.load(open(sys.argv[1]))["hex"])
n=5366
assert len(b)>n+83 and b[-n-3:-n]==bytes([0xfd,n&255,n>>8])
b[-1]^=1
print(b.hex())
PY
        rpc -stdin submitblock <"$ROOT/invalid-protected-stake.hex" >"$ROOT/invalid-protected-rejection.txt" 2>&1 || true
        grep -F "bad-stake-framing-signature" "$ROOT/invalid-protected-rejection.txt"
        test "$(rpc getbestblockhash)" = "$TIP"
        HASH="$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1]))["hash"])' "$ROOT/protected-candidate.json")"
        if rpc getblockheader "$HASH" >"$ROOT/unexpected-invalid-header.json" 2>&1; then
            echo "FAIL: invalid proof entered block index"; exit 1
        fi
        touch "$ROOT/F08-invalid-protected-proof.PASS"
        echo "PASS: actual invalid protected stake signature rejected without changing tip"
    else
        echo "OPEN: no valid current-slot protected candidate obtained; no negative-proof pass claimed"
    fi
else
    echo "OPEN: no eligible protected output in preserved state"
fi

echo "=== GUI DELTA AND F04 PROTECTED CANCELLATION ==="
echo "Keep CPU mining OFF for this isolated observation only."
echo "Select batch1-fresh-protected, open Staking, tick Use protected staking."
echo "Start and immediately Stop. Keep the wallet OPEN until instructed."
echo "After Stopped, press Enter. Do not close the window."
BASE="$(rpc getbestblockhash)"
read -r -p "Press Enter when Stopped is displayed: " _
kill -0 "$GUI_PID"
STOPPED="$(rpc getbestblockhash)"
sleep 35
kill -0 "$GUI_PID"
test "$(rpc getbestblockhash)" = "$STOPPED"
if [[ "$STOPPED" == "$BASE" ]]; then
    touch "$ROOT/F04-early-observation.PASS"
    echo "PASS: unchanged tip after early stop (manual observation)"
else
    echo "OPEN: block settled before Stopped; deterministic pre-admission cancellation not established"
fi
echo "Now Start protected staking again; after a block is accepted click Stop."
echo "Check graph, rewards, elapsed time, eligible balance and last acceptance."
echo "Keep wallet OPEN. If no eligible output is available, type skip."
BASE="$(rpc getbestblockhash)"
HEIGHT="$(rpc getblockcount)"
read -r -p "Press Enter after Stopped or type skip: " ACTION
if [[ "$ACTION" != skip ]]; then
    kill -0 "$GUI_PID"
    TIP="$(rpc getbestblockhash)"
    NEWHEIGHT="$(rpc getblockcount)"
    test "$TIP" != "$BASE"
    test "$NEWHEIGHT" -gt "$HEIGHT"
    rpc getblock "$TIP" 2 >"$ROOT/accepted-protected.json"
    python3 - "$ROOT/accepted-protected.json" <<'PY'
import json,sys
from decimal import Decimal
b=json.load(open(sys.argv[1]),parse_float=Decimal)
assert b["version"]&(1<<26)
assert b["tx"][1]["vout"][1]["scriptPubKey"]["hex"].startswith("5220")
print("PASS: active protected stake; gross public reward:",b["tx"][1]["vout"][2]["value"])
PY
    sleep 35
    kill -0 "$GUI_PID"
    test "$(rpc getbestblockhash)" = "$TIP"
    touch "$ROOT/F04-protected-observed-stop.PASS"
    echo "PASS: protected block accepted, no further blocks after Stopped"
fi
echo "Inspect Overview and Transactions for distinct icons/labels."
read -r -p "Type yes only if graph, stats, icons and labels display correctly: " VISUAL
if [[ "$VISUAL" == yes ]]; then touch "$ROOT/F09-visual-observation.PASS"; fi
echo "=== F07: GENUINE EXCESS INVALID WORK WARNING ==="
# Real, already mined block range from prior GUI run. Mutate only this clone.
# A warning must still appear if a chain with substantially more work is invalidated.
test "$(rpc getblockcount)" -ge 1142
INVALID="$(rpc getblockhash 1134)"
SAVED="$(rpc getbestblockhash)"
rpc -rpcwallet="$WALLET" walletlock
N="$(wc -l <"$LOG")"
rpc invalidateblock "$INVALID"
tail -n "+$((N+1))" "$LOG" >"$ROOT/F07-invalidated.log"
grep -F "Found invalid chain more than 6 blocks longer" "$ROOT/F07-invalidated.log"
rpc reconsiderblock "$INVALID"
test "$(rpc getbestblockhash)" = "$SAVED"
touch "$ROOT/F07-actual-warning.PASS"
echo "PASS: real excessive invalid-work branch warned; reconsideration restored tip"
echo "Close the wallet normally now."
read -r -p "Press Enter once closed: " _
wait "$GUI_PID"
GUI_PID=""
tail -n "+$((BEFORE+1))" "$LOG" >"$ROOT/new-debug.log"
grep -F "Shutdown done" "$ROOT/new-debug.log"
if grep -Ei "fatal internal error|Failed to rewind coinstatsindex" "$ROOT/new-debug.log"; then exit 1; fi
if grep -F "Warning: Ignoring duplicate -wallet" "$ROOT/gui.log"; then exit 1; fi
echo "=== TARGETED DELTA EVIDENCE ==="
find "$ROOT" -maxdepth 1 -name '*.PASS' -printf '%f\n' | sort
echo "F03 native concurrent fatal-injection, deterministic F04 admission timing and production Quantum Shield remain open unless separately qualified."
