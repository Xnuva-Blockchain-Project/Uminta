# Beta-STD-02F — hybrid producer lifecycle reconciliation

Date: 2026-12-20. Reference: Uminta (hybrid PoW/PoS). Aurzola is PoW-only and is not in scope. Engineering candidate only; no Alpha, main, production deployment or derivative propagation.

## Source reconciliation

| Coin | Inspected source baseline | Local producer path | Distinct rules/guards to preserve |
| --- | --- | --- | --- |
| Uminta | `57d5923393522b31bc865a453076b793f87829cf` | `core/src/node/founding_staking.h` | Founding policy, issuance tracking, production identity, Shield/witness gate, chain readiness, stop token, per-node admission mutex and wallet guard. |
| Asveru | `35cda8b4a682ee3fb664c2efca999e184f9492a8` | `asveru-core/src/wallet/asveru_staking.cpp` | Legacy-compatible stake kernel, eligible script/UTXO, selected unlocked wallet, timestamp slots, reward/maturity, producer loop and peer conditions. |
| Sestovi | `6e25fe089db6a9d8c32dd37ac62f5a7026abe3b5` | `sestovi-core/src/node/sestovi_stake_producer.cpp` | Authenticated producer request, explicit network/production policy, canonical identity, current parent and native rechecked admission. |
| Numoneta | `e5d8da4f8fb9c240125b0c4c4814f90ca9f21499` | `native/src/wallet/rpc/wallet.cpp` (`stakeprotected`) | Explicit bounded current-slot attempt, reconciled inventory, encrypted/unlocked wallet, peer and shutdown guard, admission-time wallet/mempool conflict checks, additional scripts-valid postcondition. |

## Common contract and implementation

Every inspected native submission path calls ProcessNewBlock, then under cs_main resolves the candidate hash and confirms active-chain membership before reporting success. A block that is merely indexed is insufficient. Every path also checks current parent (at different points and with different surrounding guards).

The new dependency-free `core/src/node/stake_producer_lifecycle.h` extracts these two common predicates. Uminta calls both inside the unchanged cs_main scopes. The helper returns the active index or null; this permits Numoneta to retain its additional BLOCK_VALID_SCRIPTS requirement. No helper performs admission, consensus validation, locking, wallet access or permission checks. Preserve existing call order and caller lock contract.

Do not replace Asveru's legacy staking format, Sestovi's authentication, Numoneta's protected staking inventory or Uminta's founding accounting with a shared policy. Preserve all monetary policy, difficulty, maturity, reward splitting, fork choice, activation, signatures, scripts, history, network identity and stop/admission behavior. The remaining actor/driver lifecycle differences merit a separate review of eligibility, cancellation and wallet synchronization before further extraction.

## Scoped evidence

The dependency-free fixture tests null/current/stale parents, active and side-chain index lookup, missing index and simulated active membership change (10 assertions). Both normal and UBSan runs passed in the engineering workspace. Reproduce from repository root:

```sh
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Icore/src beta-standardisation/tests/stake_producer_lifecycle.cpp -o /tmp/stake-producer-lifecycle
/tmp/stake-producer-lifecycle
```

This fixture is NOT a native-node consensus or reorg test. It neither starts a daemon nor submits a real block.

## Gates before integration and propagation

- Review exact two-predicate extraction, cs_main ownership, const index use and unchanged surrounding admission guards.
- Native Uminta build with wallet, Shield, RandomX and IPC enabled; run relevant native hybrid/stake regressions.
- Isolated native tests: current vs stale candidate parent, admitted active vs indexed side-chain stake, cancellation and wallet lock after construction, reorg around confirmation, reward/maturity and issuance invariant, restart/recovery. Confirm no historical or monetary divergence.
- Independent Dot review; consolidate with preceding STD-02 candidates only when each gate is satisfied. Adapt Asveru/Sestovi/Numoneta only after reference qualification with their extra checks intact.
- No production network or Alpha ref changes; separate owner approval for live Beta ignition.
