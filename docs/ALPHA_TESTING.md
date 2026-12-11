# Uminta Christmas Alpha — community testing

**Current release:** [v0.1.0-alpha.1](https://github.com/Xnuva-Blockchain-Project/Uminta/releases/tag/v0.1.0-alpha.1), published 11 December 2026. Public mainnet alpha, not full production approval.

> [!WARNING]
> Payments and staking use real UMTA, and software defects can cause permanent loss. Back up your wallet before testing and use only an amount you are prepared to lose.

## Download and verify

| Platform | Archive | SHA-256 |
|---|---|---|
| Ubuntu x86-64 | [ZIP](https://github.com/Xnuva-Blockchain-Project/Uminta/releases/download/v0.1.0-alpha.1/qualification-ubuntu-x86_64.zip) | `95b3d3b49d33ab6636de50dbbcb0c86ced937c4c75c8665c45f28d7464f74d87` |
| Windows x86-64 | [ZIP](https://github.com/Xnuva-Blockchain-Project/Uminta/releases/download/v0.1.0-alpha.1/qualification-windows-x86_64.zip) | `70792a90b9ad993c9fbe83b8ae3cde31d9f41367239be7bca21ef229963fac30` |
| macOS Apple Silicon ARM64 | [Portable ZIP](https://github.com/Xnuva-Blockchain-Project/Uminta/releases/download/v0.1.0-alpha.1/uminta-macos-arm64-portable.zip) | `d45356a35257d18cfce68e4712506618cca685cfb2083da4ee12a9745e103f1a` |

Use sha256sum on Linux, Get-FileHash -Algorithm SHA256 in PowerShell, or shasum -a 256 on macOS against the downloaded file. Do not run a file with a mismatched hash. The packages retain compiled version 0.1.0-foundation-dev. Native hosted startup/shutdown passed on Ubuntu 22.04 x86-64, Windows Server 2025 x86-64 and macOS 15 ARM64; broader desktop compatibility and exact-package public synchronization are not yet established. Mac distribution is ad-hoc signed and not notarized; normal Gatekeeper acceptance has not been established.

Keep a separate Uminta data directory, preserve existing wallet backups, keep RPC local, and verify synchronization and canonical genesis before transacting. Canonical genesis: `2747cbcdc7fe738c13bb2aa2c317a2bc947710dc338a12fbdb5608b6ed5ee6e4`. No compulsory migration or swap facility is active.

## Report successful tests and problems

Use [public GitHub issues](https://github.com/Xnuva-Blockchain-Project/Uminta/issues) for ordinary feedback and [private vulnerability reporting](https://github.com/Xnuva-Blockchain-Project/Uminta/security/advisories/new) for security-sensitive findings. Never publish wallet files, private keys, passphrases, seed material or RPC credentials.

Include platform and OS version, archive name and SHA-256, executable version, relevant redacted logs, reproduction steps, expected/observed result and public block or transaction identifiers if applicable. Successful reports are welcome. Rewards are not guaranteed.

## Outstanding production evidence

| Area | Evidence sought |
|---|---|
| Mainnet staking | Independently accepted mature stake; principal and reward reconciliation; no extra PoW credit |
| Quantum Shield and accounting | Independently accepted protected payment; recipient credit; fee-bearing block reconciliation of 0.5% fee levy and 1% issuance contribution |
| Public connectivity | Exact published package default sync, canonical chain and reconnect; applicable proxy/no-fallback evidence |
| Competing-branch resilience | Isolated disposable-node evidence for branch progress and storage-pressure recovery; never disrupt production infrastructure |
| Sustained operation | Exact-candidate hashes and 24–48h operational evidence; final production identity may require a separate final candidate |
| Desktop usability | Clean install/unpack, loaded wallet usability, safe removal/rollback; macOS distribution limitation remains disclosed |

One fixed IPv4 bootstrap seed is a dependency; IPv6-only cold start is not established. Scratch storage headroom checks are not a hard quota; monitor free space and never delete active chainstate or wallets for scratch recovery. Work-first fork choice is not a guarantee of finality. Do not deliberately stress live nodes or expose other participants to risk.

Prior functional qualification remains accepted within scope. Community reports supplement independent assessment; official production requires applicable Golden Standard acceptance and owner approval. See the [engineering register](../UMINTA-ENGINEERING-REGISTER.md) for source provenance and review decisions.
