#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Consolidated integration checkpoint; not a production release.
# Only the new protected stake and authenticated competing-stake deltas.
set -euo pipefail
umask 077
ROOT_SOURCE="$(git rev-parse --show-toplevel)"
BUILD="$(realpath -e "$1")"
GUI="$(realpath -e "$2")"
RECOVERY="$(realpath -e "$3")"
ROOT="$(mktemp -d "$HOME/uminta-batch1-integration.XXXXXX")"
trap 'echo "Batch 1 integration evidence: $ROOT"' EXIT
trap 'echo "FAIL: integrated checkpoint at line $LINENO; preserve prior PASS evidence" >&2' ERR
exec > >(tee "$ROOT/checkpoint.log") 2>&1
echo "=== BATCH 1: EXACT SOURCE AND EXISTING BUILD PREFLIGHT ==="
git -C "$ROOT_SOURCE" rev-parse HEAD | tee "$ROOT/source.txt"
git -C "$ROOT_SOURCE" diff --quiet HEAD --
for p in umintad uminta-qt uminta-node; do
    if pgrep -x "$p" >/dev/null; then
        echo "An Uminta process is running; refusing the isolated checkpoint" >&2
        exit 1
    fi
done
test "$(realpath -e "$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "$BUILD/CMakeCache.txt")")" = "$(realpath -e "$ROOT_SOURCE/core")"
SSL="/opt/openssl-3.5.10"
CAPNP="/opt/capnproto-1.5.0"
export PATH="$CAPNP/bin:$SSL/bin:$PATH"
export LD_LIBRARY_PATH="$CAPNP/lib:$CAPNP/lib64:$SSL/lib:$SSL/lib64:${LD_LIBRARY_PATH:-}"
"$SSL/bin/openssl" version | tee "$ROOT/openssl.txt"
grep -F "OpenSSL 3.5.10" "$ROOT/openssl.txt"
"$CAPNP/bin/capnp" --version | tee "$ROOT/capnp.txt"
grep -F "1.5.0" "$ROOT/capnp.txt"
flags() {
    for flag in ENABLE_IPC XNUVA_NATIVE_CPU_MINING XNUVA_ENABLE_RANDOMX XNUVA_ENABLE_QUANTUMSHIELD ENABLE_WALLET BUILD_GUI BUILD_TESTS; do
        grep -Fx "$flag:BOOL=ON" "$BUILD/CMakeCache.txt"
    done
}
flags
Q="$ROOT_SOURCE/programme/qualification/uminta-foundation"
bash -n "$Q/qualify-authenticated-side-stake.sh"
bash -n "$Q/qualify-fresh-mature-principals.sh"
echo "=== ONE INCREMENTAL BUILD OF THE ACCUMULATED NATIVE DELTA ==="
cmake --build "$BUILD" --parallel "${UMINTA_BUILD_JOBS:-6}" --target \
    xnuva_daemon xnuva_rpc_cli xnuva_wallet_gui xnuva_founding_hybrid_delta \
    2>&1 | tee "$ROOT/build.log"
flags
for p in umintad uminta-cli uminta-qt; do
    test -x "$BUILD/bin/$p"
done
mapfile -d '' DELTAS < <(find "$BUILD" -type f -name uminta-hybrid-delta -executable -print0)
test "${#DELTAS[@]}" -eq 1
sha256sum "$BUILD/bin/umintad" "$BUILD/bin/uminta-cli" "$BUILD/bin/uminta-qt" "${DELTAS[0]}" | tee "$ROOT/binaries.sha256"
ldd "$BUILD/bin/umintad" | tee "$ROOT/daemon-ldd.txt"
grep -F "$SSL/" "$ROOT/daemon-ldd.txt"
echo "PASS: integrated daemon, CLI, GUI and new native hybrid delta compilation"
echo "=== NEW PROTECTED STAKE AUTHORIZATION DELTA ONLY ==="
"${DELTAS[0]}" "$ROOT/protected-stake-db" --protected-stake-only | tee "$ROOT/protected-stake.log"
grep -F "PASS: protected stake dual authorization" "$ROOT/protected-stake.log"
echo "=== NEW AUTHENTICATED SIDE-STAKE DELTA ONLY ==="
bash "$Q/qualify-authenticated-side-stake.sh" "$BUILD" "$GUI" "$RECOVERY" \
    2>&1 | tee "$ROOT/side-stake.log"
grep -F "PASS: changed-path bounded side-stake admission" "$ROOT/side-stake.log"
echo "PASS: Batch 1 integrated checkpoint (compilation, protected proof and authenticated side-stake scope)"
echo "No prior full hybrid, GUI, interrupted-write or maturity campaign repeated."
echo "Native custody backup test, fresh maturity, protected spend and staking service remain separate outstanding deltas."
