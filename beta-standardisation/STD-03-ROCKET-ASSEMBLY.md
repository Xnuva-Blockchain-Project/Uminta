# Beta-STD-03 — Reference rocket assembly

Date: 2026-12-20. Owner direction: complete reconciled standardisation before referral to Dot. Engineering integration candidate only; not a release, not merged into development/beta, no main/Alpha changes or deployment.

## Pinned source inputs

| Stage | Aurzola | Uminta |
| --- | --- | --- |
| STD-02A corrected native baseline | `14245ac75b4d186951628d2ef2e325ee301f2406` | `57d5923393522b31bc865a453076b793f87829cf` |
| STD-02B | `f99fa67ebe027139b1b55d068f69e01b1dfc370c` | `1f81d123c7121e696899a7787f510d02118816fa` |
| STD-02C | `3814af014930611f4f89eab5183ec1976751f8d8` | `34a958b2a2987ccbd9b64ab06a1b276d5d81ea26` |
| STD-02D | `7c2593fd7d18ab4a48994650b211b8962c4977f0` | `cf018d737676f216414b470180ad38a847e06a79` |
| STD-02E | `bf7fe7be9f97c4f15988d55eee035a257f41adce` | `c09d868cbe6c1792501e1d0ca61cfddface8bf2d` |
| STD-02F | Not applicable: pure PoW | `4896b780569bbef0069f67d5d2b1e08f9a7aa1ac` |
| STD-02G | `0c3b91c0d15ef318da5e71bb08f6a8554168f25a` | `9edeee3c0fcb3627d3d78c5c316d4814bfd2210b` |
| STD-02H | `ac488a7106252763cfd6198d8210c42e262312e3` | `be8dd7056a39ee2061cfe8b4aa4852c98805f8ba` |

All candidate changes were derived against their actual parent trees, not copied as complete stale trees. Earlier B/C candidates were based on the pre-IPC-fix STD-02A commit; all their changed paths have matching corrected baseline blobs. The corrected IPC schema and guard remain intact.

Exactly one overlap per rocket: wallet/profundus_records.cpp changed by STD-02D and STD-02G. A clean Git three-way merge is byte-identical to STD-02D's extracted Shield record store plus STD-02G's CheckedAdd replacement in AddAmount. All other application/test/document blobs imported unchanged. Pin each original candidate as an additional merge parent. Integration changes 30 existing/new paths in Aurzola and 34 in Uminta (including the prior reports and tests), plus this assembly report, fixture runner, and consolidated CI workflow in each. No deletes, gitlink changes or untouched-file replacements.

## Scope and preserved diversity

- Shared historical readiness, RandomX digest cache, Shield record store, chainstate staging, wallet accounting safety, and startup recovery; Uminta additionally has the hybrid stake producer predicates.
- Network identities, historical replay, activation schedules, monetary limits, reward/maturity, seed/target and fork-choice rules, production admission safeguards, wallet record schemas and live data remain outside the assembly change scope. Verify with native tests and historical replay before release; this is not proof of equivalence.
- No derivative propagation until reference qualification and planned reconciliation review.

## Local assembly evidence

Four scoped fixtures per Aurzola and five per Uminta, each normal and UBSan, passed (8 and 10 runs respectively, 18 total). Includes 20,000 RandomX differential cache operations and 256 concurrent pairs per run, 2,048 synthetic DB staging scenarios per run, wallet and startup assertions and Uminta staking predicates. Reproduce with `bash beta-standardisation/run-assembly-fixtures.sh aurzola-core/src` or `bash beta-standardisation/run-assembly-fixtures.sh core/src`. This tests standalone helpers only, not cryptography, native integration, actual wallets, crashes, or consensus. STD-02A native workflows 50659296918/50659300473 passed at their pinned baseline; they do not qualify these assembly commits.

## Consolidated qualification

The existing identical reference workflow is extended on this isolated branch. It runs the portable fixtures, builds the native test executable and configured node/IPC/RPC/wallet tools, RandomX selftest/wrong-seed and header-sync diagnostics, wallet/Shield, readiness, mining, PoW, database, chainstate and node-init regression suites, Uminta-specific founding issuance/ledger/stake/hybrid tests, and disposable regtest startup/reindex/shutdown/wallet-reindex tests. The workflow preserves the earlier pinned dependency build and evidence upload. Native failures are to be corrected rather than hidden; stop on a failed gate. No production candidate flag, packaging, release, live networking or actual wallet access is authorised.

Outstanding gates: exact-commit CI evidence; independent reconciliation against all five derivative coins (preserve distinct policies); isolated historical replay and real copied wallet/UTXO reconciliation at a pinned tip, stake/mine acceptance, restart/recovery and sustained operation; Dot review at the end of reconciled standardisation as directed by owner; separate owner-controlled mainnet ignition. Do not modify main, historical branches, Alpha tags or existing live data. This branch is not permission to ship.
