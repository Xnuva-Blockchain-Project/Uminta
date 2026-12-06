# Uminta Profundus — authoritative engineering register
Date: 2026-12-06. Status: founding development, NOT a release or a runnable Uminta network.

## Binding founding decisions
- Genesis message and founding motto (exact ASCII text, including punctuation): `E pluribus unum`. Latin only, without an English translation or a trailing period in the genesis transaction. Approved 2026-12-06; embed these exact bytes during U02.
- Zero-value genesis; no unrestricted premine. First spendable issuance must originate in valid subsidy or authenticated migration claims.
- Target average block spacing: 180 seconds (three minutes), approved 2026-12-06; supersedes 120 seconds; adaptive difficulty separately for PoW and PoS. Independent network identifiers, address prefixes, ports and data directories. No scheduled activation forks for mandatory founding features.
- Selective staking: only public mining and staking subsidies originate eligible value, transferable subject to conservation; swaps, restitution, development outputs and inactive reserves originate no staking eligibility.
- Development funding: exactly 1% of new ordinary mining and staking subsidy (integer rounding to be specified), included within the lifetime cap; no levy on fees, claims or existing balances. Approved 2026-12-06; supersedes 5% proposal.
- Public subsidy allocation: exactly 61.8% RandomX mining and 38.2% staking after the 1% development deduction, using rational integers 618/1000 and 382/1000. Approved 2026-12-06. No phased change approved. This is a monetary budget split, not a proof-type block-frequency rule; deterministic scheduling and rounding, bootstrap liveness and cumulative per-category enforcement remain integration gates.
- Ordinary emission: approved 250-year Fibonacci-inspired declining schedule, superseding 30 years, retaining six equal block-count epochs (41 years 8 months nominal each; equal-length epochs retained as an engineering default), with relative gross subsidy weights 1618:1000:618:382:236:146 (sum 4000). At the 180-second target, each epoch spans 7,300,000 blocks (365-day convention); the ordinary subsidy schedule ends after 43,800,000 post-genesis blocks. Calendar duration depends on actual block production. Gradual reductions within each epoch, deterministic integer rounding and proof-type reward scheduling must preserve the approved epoch budgets and cumulative category ceilings; exact smoothing and hybrid bootstrap/liveness rules remain integration gates. No ordinary tail issuance. Conditional claims are separate from this schedule and remain restricted until valid claims. Approved 2026-12-06.
- One independent new blockchain, one native client, one principal branch (main).
- 100,000,000 UMTA maximum lifetime issuance, including all ordinary issuance and conditional claims; 100,000,000 Prince per UMTA.
- Unclaimed swap and restitution allowances remain inactive indefinitely, never transferable, stakable, redistributed or available to developers. No unconditional reserve premine.
- Six voluntary legacy migration paths; preserve recognised Numoneta restitution obligations and prevent double payment.
- RandomX CPU mining, native mining UI, hybrid PoW/PoS and Quantum Shield consensus enforcement from inception; stake participation requires valid eligible mature stake.
- Preserve every legacy network and repository; no legacy deployment or shutdown.
- 72-hour T620 candidate target, not release assurance. Golden Standard: real-network block acceptance, wallet credit, treasury integration, restart recovery, 24–48 h sustained operation.

## Recommended design defaults (not final consensus activation)
Provisional budgets: ordinary swaps 50m, historical restitution 10m, total ordinary issuance 40m UMTA. At 1% development funding, the maximum development allocation is 400,000 UMTA (subject to rounding and actual issuance); 39.6m remains for public mining and staking combined. At the approved 61.8/38.2 public split, provisional lifetime public mining and staking budgets are 24,472,800 and 15,127,200 UMTA respectively. These ceilings depend on final reserve budgets; actual issuance may be lower. Reconcile liabilities before locking allocation or ratios. Fees-first attribution, burns do not restore issuance allowance, and unclaimed scheduled subsidy does not replenish schedule. Verify hybrid liveness, fee eligibility conservation, chain selection and after-emission security. The approved 180-second target is not yet a validated consensus constant. Its symbolic derivation is 600 × φ / (3 + mean(φ, π, e, silver ratio, plastic ratio, √2, √3, first Feigenbaum constant)), approximately 180.5 seconds, rounded to 180 seconds. Consensus must use the exact integer 180, not floating-point evaluation. The proposed 80/20 proof mix remains an open design choice; the 250-year declining emission is approved. At the provisional 40m ordinary budget, epoch gross budgets are 16.18m, 10m, 6.18m, 3.82m, 2.36m and 1.46m UMTA inclusive of development. These sum exactly to 40m; weights remain applicable if the final ordinary budget changes. Fee-only network security after subsidy exhaustion requires qualification; also model early distribution and minimum late-era mining and staking incentives, including the terminal subsidy decline. No extension or additional ordinary issuance is authorised. No production claim verifier or reserve recipient until independently audited.

## Immutable donor baseline
| Donor | Commit | Observed evidence / integration boundary |
|---|---|---|
| Aurzola | 20fb6063a59fafa989847276bceb522b8d6c82af | Campaign evidence, integrated core smoke and GUI qualification successful. Parent has old Europa genesis, RandomX height 19000, old monetary limit and optional Quantum Shield. Not an Uminta production candidate. |
| Denzuve | 22c9e83d3baa48522002d2455825cf124fc2a469 | Native/functional campaign and packaging; no push runs returned at this exact commit. Review wallet/link and validation corrections. |
| Duprezo | 95fad25fe107d28691efb1bfc3d1ea7afe973b13 | PoW consumer migration; no push runs returned at this exact commit. Review protected historical guards; do not import old-chain activation policy. |
| Asveru | ffe6c1d9c6968cf5319c157cfae1ee9950ab9524 | Consolidated production delta failed, run 47655410044. Reuse verified cap and stake components only after checking individual evidence. |
| Sestovi | ea62712d47f6947f1e6d41134dc7e5d7146f2 | Native coinstake/signature qualification success, run 47547824937; competing PoS branch reorganisation and reward rollback regression. |
| Numoneta | 6caab3a343cf64538646d3ab09860398da7e80c2 | Compile-only and full-client integration success, runs 47550168275 and 47550168476. Reuse eligibility, parent-view and issuance code; not claim/PoS mainnet approval. |

## Work register
- U00 repository and exact ancestry: verified.
- U01 founding register, staged identity and cap constants: authored; no native integration or build claim.
- U02 independent network: new genesis, network magic, ports, addresses, chain IDs, data paths, seeds, testnet/regtest; remove legacy consensus exceptions. Explicit RandomX genesis/seed semantics; no historical Scrypt branch.
- U03 donor integration: retain existing MOD-09..17 pins (aurzola-core/cmake/ProfundusModulePins.json), RandomX/resilience/mining pins (XnuvaModulePins.cmake), localisation gitlink. Review actual native mining wiring, Quantum Shield consensus and native PoS integration. Port minimal source and regression tests; preserve provenance.
- U04 monetary integration: replace inherited amount sanity bound, enforce cumulative lifetime and category limits, deterministic reward schedule, branch-aware accounting/undo/reindex and eligibility conservation. Resolve cap/claim allocations and exact hybrid consensus before enabling production.
- U05 production build preflight: mandatory GUI/wallet/native CPU mining/RandomX/PoS/Quantum Shield; verify actual flags, pinned toolchain, no disabled-feature release builds. Consolidate inherited workflows before enabling Actions.
- U06 focused native and multi-node qualification, T620 test candidate. No mainnet deployment until Golden Standard.
- U07 swap service separately: audit liabilities, scarcity conversion, surrender and claim proof, regulatory and security clearance.

## Safety hold
Imported source still contains legacy network identifiers and consensus. Do not run or publish it as Uminta, and do not connect it to any legacy network. No genesis, production compilation, or successful Uminta runtime has been established. Inherited Actions were reportedly disabled during import; repository-level settings could not be independently read through the connector. Leave them disabled until the consolidated workflow is ready.
