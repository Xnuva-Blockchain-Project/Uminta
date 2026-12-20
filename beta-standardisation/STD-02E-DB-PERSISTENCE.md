# Beta-STD-02E — shared database staging candidate

Independent reference-rocket candidate based on STD-02A-F01 (IPC fix), not stacked with unqualified STD-02B/C/D. Five coins have identical txdb.cpp blobs in the original inventory. Uminta and Numoneta use the same B/H interrupted-transition markers and dirty-coin loop but additionally stage immutable branch-keyed issuance/hybrid records before partial writes and select synchronous durability when records are tracked.

Extract only shared B/H marker staging and dirty-coin iteration into identical txdb_batch_helpers.h. Preserve B/H key values and vector order [new_tip, old_tip], original coin key serialization, spent erasure, dirty-only writes, cursor advancement, strict greater-than batch threshold, entry count, partial/final write order, logging and simulated-crash handling. Existing callbacks retain the exact previous WriteBatch arguments: Aurzola default durability; Uminta sync_issuance. Leave Uminta's entire immutable issuance-record validation/parent linkage/lookup/required-record check and final sync decision unchanged. Numoneta's separate record format, historical boundary and Follows checks are not changed or propagated here. No database migration, chainstate format change, money-policy change or historical replay change intended.

Evidence: standalone C++20 fixture compared the extracted staging helpers with previous operations across all 256 four-entry dirty/spent patterns and eight batch thresholds (2,048 scenarios); checked cursor progression, markers, writes, partial flush trace and residual size, plus explicit write-failure propagation. Native dbwrapper_tests/chainstate_transition_marker_reopen added to both references, using real on-disk database close/reopen, synchronous marker and witness-record persistence, and final marker publication. This is orderly close/reopen, not crash or power-loss qualification. Local fixture uses synthetic batch/cursor stand-ins; no live database touched. Reproduce from repository root:
```sh
c++ -std=c++20 -Wall -Wextra -Werror -I<active-source-root>/src beta-standardisation/db_staging_fixture.cpp -o /tmp/db-staging-fixture
/tmp/db-staging-fixture
```

Required before merge: native dbwrapper_tests, coins_tests_dbbase and applicable chainstate/replay/flush tests, forced partial writes and interruption/restart on isolated historical replay, compare tip/UTXO/accounting, and Uminta issuance-specific persistence/rollback tests. Independent review and qualified reference gate before derivative propagation. No main/tag/live modifications.
