# Aurzola (AUZV)

Formerly Europa (ERA) | XNUVA Blockchain Project

**Status — 29 November 2026: Transition Release 2 development. RC1 (Frankenstein) is publicly available for experimental non-mining node testing only. Existing Europa wallets and mining remain on their existing software.**

Aurzola is the intended modernised identity of the existing pure Proof-of-Work Europa blockchain, inspired by the Roman aureus. The objective is continuity, reliability and independent project-owned development, not a new chain, token sale, re-genesis or coin swap.

## Release objective — 29 November 2026

Transition Release 2 targets a fully qualified production release because legacy Europa reliability issues affect wallets, nodes, treasury and explorer operations. Internal experimental builds are intermediate milestones, not the finishing point. No production cutover or RandomX mainnet activation is authorised until applicable Golden Standard gates pass and separate approval is recorded.

## Priorities

Investigate reported disappearing wallet balances, synchronisation and RPC instability, explorer interruptions and treasury accounting problems before changing consensus or wallet logic. These reports are symptoms, not proof that coins were destroyed or that a particular defect exists.

Preserve the historical chain, genesis, legitimate balances, UTXOs, keys, signing domains, network identity, issuance schedule and original monetary policy. Any proposed future consensus change requires separate approval, evidence and forward-only activation planning. RandomX must not activate on mainnet during experimental development.

## Development foundations

- [Golden Standard Handbook](https://github.com/Xnuva-Blockchain-Project/Golden-Standard-Modernisation): reliability first, release second.
- [Denzuve experimental reference](https://github.com/Xnuva-Blockchain-Project/Denzuve/releases/tag/v0.9.0-alpha): reusable architecture, not transferable test certification.
- [Shared RandomX engine](https://github.com/Xnuva-Blockchain-Project/Xnuva-RandomX-Engine): exact reviewed dependency pins required.
- [Shared localisation](https://github.com/Xnuva-Blockchain-Project/Localisation): preserve inherited catalogues and attribution.

## Roadmap and evidence

See [initial qualification plan](docs/ROADMAP.md) and [incident investigation protocol](docs/ERA-INVESTIGATION.md). All checkpoints are open until evidence is recorded. Keep the original Europa repository and production infrastructure intact; use isolated disposable test environments. No private keys, wallet backups, RPC credentials or raw sensitive logs belong in this public repository.

## Licence

Project-owned code is MIT licensed; inherited and third-party code retains its original notices and terms. The source import must include provenance and applicable licences.

No binaries are offered yet. No claims of monetary value or production readiness.

**Reliability first. Release second.**
