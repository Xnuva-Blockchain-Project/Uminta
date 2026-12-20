# Beta-STD-02H — Startup, shutdown and recovery

Date: 2026-12-20. Reference rockets: Aurzola (PoW), Uminta (PoW/PoS). Isolated candidate only; no main/Alpha tag/operational database changes.

## Seven-coin source reconciliation

| Coin | Inspected Beta commit | Native source root | Startup/recovery diversity |
| --- | --- | --- | --- |
| Aurzola | `14245ac75b4d186951628d2ef2e325ee301f2406` | `aurzola-core/src` | Existing native PoW startup and daemon-specific PID name. |
| Uminta | `57d5923393522b31bc865a453076b793f87829cf` | `core/src` | Founding profile checks, native verified history, headless staking stop/join ordering; distinct wallet load. |
| Denzuve | `b52118de4a57451697c975250fceff32f47f0ddc` | `denzuve-core/src` | Common startup/recovery and wallet load components. |
| Duprezo | `1168f48509e54ab75a957b0489b812a8bc5ffbfe` | `src` | Common startup/recovery and wallet load components. |
| Asveru | `51627b4db943c3305efe7388379591e0e6f07b57` | `asveru-core/src` | Daemon-specific PID name and distinct wallet init. |
| Sestovi | `8534a3a1febb7a6ee63db500b0bf31d9f4118156` | `sestovi-core/src` | Explicit local qualification and production profiles, history/identity preflight, no offered automatic reindex for production candidate; distinct wallet load. |
| Numoneta | `1ec2aa7b7114bbcb66d3cd8c1271f75e2905a65b` | `native/src` | Genesis smoke, offline historical and fixed revival profile interlocks; replay report/exit status. |

All seven native node/chainstate.cpp files have identical blob ff3de2982271d4dddced76a7f0cc22ed1310d74b; util/signalinterrupt.cpp also identical (76db5591604325042edd182e7bd8ee5c44005205), as are common/init.cpp and node/interface_ui.cpp. Five wallet/load.cpp files are identical; Uminta and Sestovi differ. All init.cpp blobs differ; all share the same startup recovery question and shutdown reset sequence, with Sestovi's extra production guard. Preserve the existing per-coin safeguards, identity, wallet loading, historical and monetary policy. Full file-level equality is not a claim of runtime equivalence.

## Defect and implementation

AppInitMain previously checked ShutdownRequested before asking the operator whether to rebuild a failed block database, and then reset the shutdown signal after confirmation. Because the question can block, a request arriving while the question is pending could be discarded, allowing recovery to proceed despite cancellation. InitAndLoadChainstate also previously created the ChainstateManager (which may open or wipe a database) before testing its interrupt flag.

Both reference candidates:
- Use the same dependency-free node/startup_recovery.h decision helper; check shutdown before and after confirmation. No prompt if already cancelled; decline is distinct from interruption.
- Do not reset the asynchronous shutdown signal in recovery. A pending cancellation wins over operator confirmation and is preserved for the normal shutdown path.
- Check shutdown at entry to InitAndLoadChainstate and again immediately before constructing ChainstateManager. Check again between successful load/verification and before publishing the loaded notification.
- Fail initialization rather than proceed if an interrupted load is unexpectedly reported with no shutdown request.
- Retain the original one-retry, generic-failure-only eligibility, explicit reindex options, UI message, normal load/verify settings and all coin-specific gating and teardown order. Sestovi's stricter production no-reindex rule is not changed; prospective propagation must keep it.

The change removes the signal-erasing race and reduces work after cancellation. It does not guarantee cancellation of synchronous database I/O already started or make the check and DB constructor atomic. A request in the remaining interval may still allow a previously authorised operation to begin; its signal is not cleared. This is not a proven cause of reported Alpha failures, nor a complete recovery or corruption repair.

## Evidence

Both reference candidates passed the same dependency-free 13-assertion fixture twice (normal C++20 strict-warning compilation, and undefined-behaviour sanitizer with recovery disabled). Tests cover accepted/declined retry, interruption before confirmation, interruption during accepted/declined confirmation, no prompt after cancellation and preserved stop state. Also added identical native node_init_tests.cpp regression using the actual util::SignalInterrupt; native test is NOT yet built or run.

Run fixture from root with CORE=aurzola-core/src (Aurzola) or core/src (Uminta):
```sh
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -I"$CORE" beta-standardisation/tests/startup_recovery.cpp -o /tmp/startup-recovery
/tmp/startup-recovery
```

## Native/regression gate before integration and propagation

- Independent Dot review of cancellation, lifecycle ordering and any remaining race, plus a consolidated native build with wallet, IPC, RandomX and Quantum Shield.
- Run native node_init_tests, chainstate tests, and functional feature_init, feature_reindex_init, feature_reindex, feature_shutdown, wallet_reindex and relevant wallet load tests.
- Isolated datadir: successful normal startup, recoverable failure with approved/declined retry, SIGTERM before and during startup/recovery prompt, no cancellation clearing, no second retry or spurious loaded notification; verify no wipe for unapproved recovery. Test same-tip restart, flush and recovery after controlled interruption using disposable copies only.
- Test wrong network/genesis, incompatible DB, missing/corrupt index, insufficient verification cache, shutdown during verification, wallet rescan, protected record load and producer stop before teardown. Compare historical anchors, balance/UTXO/issuance invariants, and node/wallet logs.
- Reconcile remaining wallet/load and staking shutdown differences separately; preserve every production and historical qualification guard. No automatic reindex of live wallets or databases without owner-approved recovery. No main/Alpha or deployment changes.

Earlier STD-02A corrected native reference runs at 14245ac (Aurzola) and 57d5923 (Uminta) have both completed successfully: Actions runs 50659296918 and 50659300473. These runs do not qualify the later independent STD-02B–H candidates.
