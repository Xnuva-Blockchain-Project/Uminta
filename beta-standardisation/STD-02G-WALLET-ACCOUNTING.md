# Beta-STD-02G — Wallet accounting and trust reconciliation

Date: 2026-12-20. Reference rockets: Aurzola (PoW) and Uminta (PoW/PoS). Isolated engineering candidates; no main, Alpha tag, live wallet, chain history, or derivative changes.

## Inspected Beta source baselines

| Coin | Commit | Native wallet source root | Maturity and record-load distinctions |
| --- | --- | --- | --- |
| Aurzola | `14245ac75b4d186951628d2ef2e325ee301f2406` | `aurzola-core/src/wallet` | Coinbase maturity; native protected ValidateRecord. |
| Uminta | `57d5923393522b31bc865a453076b793f87829cf` | `core/src/wallet` | Coinbase maturity; founding protected producer and native protected ValidateRecord. |
| Denzuve | `b52118de4a57451697c975250fceff32f47f0ddc` | `denzuve-core/src/wallet` | Coinbase maturity; CheckCustodyRecords. |
| Duprezo | `1168f48509e54ab75a957b0489b812a8bc5ffbfe` | `src/wallet` | Coinbase maturity; CheckCustodyRecords. |
| Asveru | `51627b4db943c3305efe7388379591e0e6f07b57` | `asveru-core/src/wallet` | Coinbase/coinstake maturity, including disconnected/conflicted guard; CheckCustodyRecords. |
| Sestovi | `8534a3a1febb7a6ee63db500b0bf31d9f4118156` | `sestovi-core/src/wallet` | Generated reward maturity including orphan/conflict guard, coinstake fee exclusion and unconfirmed reward trust exclusion; CheckCustodyRecords. |
| Numoneta | `1ec2aa7b7114bbcb66d3cd8c1271f75e2905a65b` | `native/src/wallet` | Origin-height-dependent historical/forward coinbase maturity; native protected ValidateRecord and protected staking inventory. |

Inspected native receive.cpp, wallet.cpp, walletdb.cpp, profundus_records.cpp, consensus/amount.h and available committed arithmetic header. Six of seven receive.cpp blobs are identical (7176dff5275369da0b8c5b16c23d57c8385790a2); Sestovi has two distinct lines for coinstake fee handling and generated reward trust. Preserve those adaptations. Denzuve and Duprezo wallet.cpp are also byte-identical. Protected custody/loading implementations are not identical: reconcile their record schema, ownership, rescan coverage, identity and failure contracts before any replacement. Shared method names do not prove interchangeable formats.

## Concrete candidate changes

1. Every inspected receive.cpp bounds-checks InputIsMine but dereferences the previous output index without a bounds check in CachedTxIsTrusted. Extract a shared FindParentOutput predicate used by both paths within the existing wallet-lock contract. Null wallet transaction, null transaction data or nonexistent output returns null and cannot establish trust or ownership. Valid case keeps the same output pointer. This corrects an unsafe source-level dereference; frequency and contribution to Alpha failures are not established.
2. Reuse the already byte-identical consensus/amount_arithmetic.h CheckedAdd implementation (blob 47d69794d893248f013630e37ae4d9eb901b347a) for wallet credit, debit and change accumulation before arithmetic. Preserve the same throw message on out-of-range values and pass the existing per-coin MAX_MONEY. This avoids signed overflow before the former post-add MoneyRange check. The same helper replaces the duplicated, already safe AddAmount logic for protected-output inventory and migration accounting; failure leaves the total unchanged.
3. No new monetary constant, consensus code, fee treatment, maturity calculation, wallet format, database loader, migration logic, trust cache ordering, chain admission, staking, Shield activation or permission change. Shared helper and fixture are identical across the two reference candidates. No raw wallet data was accessed.

The shared arithmetic header is also present with identical blob in Asveru and Sestovi. It was not found as a committed file in the inspected native tree for Denzuve or Numoneta, although their amount.h includes it; confirm actual module/build provenance before adapting. Duprezo uses a local integer amount definition and range function; reconcile the shared module dependency before propagation. This is not a claim that these builds fail.

## Local scoped evidence

Both reference headers compiled the same 17-assertion fixture with g++ C++20, -Wall -Wextra -Werror -pedantic, and separately with -fsanitize=undefined -fno-sanitize-recover=undefined. All four runs passed. Includes valid and malformed parent indexes, null data, missing/empty parents, exact bound, negative operands, over-limit operands and signed-integer-max addition. The test exercises the actual common arithmetic and lookup headers, not a native wallet or real wallet database.

Reproduce at repository root (CORE=aurzola-core/src for Aurzola, core/src for Uminta):

```sh
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -I"$CORE" beta-standardisation/tests/wallet_accounting_safety.cpp -o /tmp/wallet-accounting-safety
/tmp/wallet-accounting-safety
```

## Required integration/qualification gates

- Independent Dot source review, then consolidated native build with wallet, IPC, RandomX and Quantum Shield.
- Native wallet tests exercising trust, balances and amount exceptions, malformed prevout index, valid/invalid ownership, spent/unspent, unconfirmed/conflicted/reorg and maturity accounting. Verify any additional generated/coinstake handling stays distinct.
- Isolated copied historical wallet baseline: txids, addresses, script ownership, UTXOs, protected flags, balance buckets, immature/staked outputs, spendability, rescan and restart/recovery. Compare before/after at same chain tip. Check active-chain acceptance and wallet credit after simulated mining/staking. Never deploy against a live wallet until authorised.
- Reconcile custody/load/restart variants separately; review remaining direct wallet balance bucket accumulation and generated reward classification without assuming policies are interchangeable.
- Only after reference gates pass, adapt derivatives with their coin-specific rules and monetary limits preserved; release/ignition is a separate owner decision.
