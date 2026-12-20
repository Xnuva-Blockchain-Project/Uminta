#!/usr/bin/env bash
set -Eeuo pipefail
cd "$(dirname "$0")/.."
CORE="${1:?Pass native source include root (aurzola-core/src or core/src)}"
case "$CORE" in aurzola-core/src|core/src) ;; *) exit 2 ;; esac
CXX="${CXX:-g++}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
tests=(
  beta-standardisation/randomx_cache_fixture.cpp
  beta-standardisation/db_staging_fixture.cpp
  beta-standardisation/tests/wallet_accounting_safety.cpp
  beta-standardisation/tests/startup_recovery.cpp
)
if [[ "$CORE" == core/src ]]; then
    tests+=(beta-standardisation/tests/stake_producer_lifecycle.cpp)
fi
for source in "${tests[@]}"; do
    for mode in normal ubsan; do
        flags=()
        if [[ "$mode" == ubsan ]]; then
            flags=(-fsanitize=undefined -fno-sanitize-recover=undefined)
        fi
        "$CXX" -std=c++20 -pthread -Wall -Wextra -Werror -pedantic "${flags[@]}" -I"$CORE" "$source" -o "$work/fixture"
        "$work/fixture"
        printf 'PASS %s %s\n' "$mode" "$source"
    done
done
