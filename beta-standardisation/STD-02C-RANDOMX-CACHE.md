# Beta-STD-02C — canonical RandomX digest cache candidate

Isolated reference-rocket candidate based on STD-02A native qualification commit, independently of STD-02B. The reference adapters were already identical. Extract their existing process-local digest cache into one identically hashed, portable C++ module (crypto/pow/randomx_digest_cache.h). Keep the exact 80-byte serialized header plus full seed ID key, 8,192-entry clear-on-full policy, duplicate insertion behaviour, per-thread light VM ownership, seed changes, complete digest bytes, target/ancestry checks outside the cache, and cancellation/accelerated mining behaviour. No proof or validity verdicts are cached. No seed schedule, target, activation, wire encoding or consensus change.

Derivative reconciliation (not implemented or deployed here):
- Denzuve: same thread-local light hasher structure without digest memoization; cancellable preparation uses portable rather than accelerated mode. Keep portable mode pending parity/performance qualification.
- Asveru/Sestovi: matching alternate adapter without memoization; source compatibility namespace aliases must remain until consumers are migrated and native tests pass.
- Duprezo/Numoneta: separate raw/context cache adapters; preserve per-chain seed rules and existing error/resource contracts; require a separate contextual proof parity campaign rather than bulk copying the reference wrapper.

Local C++20 fixture (no RandomX dependency) matched the previous container behaviour across 20,000 deterministic insert/lookup operations and 256 concurrent insert/lookup pairs. The native Boost randomx_digest_cache_tests suite exercises full key separation and capacity behaviour. Actual cryptographic proof parity is NOT established by the local fixture. Required native qualification before merge: build and run xnuva-randomx-selftest (includes independent hashing, complete seed identity, A-B-A, concurrent equivalence and light/full equivalence), xnuva-randomx-wrong-seed-test, randomx_digest_cache_tests, and applicable contextual header synchronization/boundary tests on both references. Retain production opt-ins and existing security gates. Do not propagate or deploy unqualified candidate; no changes to main, Alpha tags or live networks.

Reproduce standalone fixture from repository root:
```sh
c++ -std=c++20 -pthread -Wall -Wextra -Werror -I<active-source-root>/src beta-standardisation/randomx_cache_fixture.cpp -o /tmp/randomx-cache-fixture
/tmp/randomx-cache-fixture
```
