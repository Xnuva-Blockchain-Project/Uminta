# Uminta (UMTA)

> [!IMPORTANT]
> **Current software:** Use the [Christmas Alpha v0.1.0-alpha.1](https://github.com/Xnuva-Blockchain-Project/Uminta/releases/tag/v0.1.0-alpha.1) for downloads and the [main branch](https://github.com/Xnuva-Blockchain-Project/Uminta/tree/main) for maintained source. Earlier release tags and superseded development branches are historical engineering checkpoints only, not supported versions for new installation or mining.

**Six histories. One currency.**

*E pluribus unum — One from many.*

Uminta is an independent, open-source cryptocurrency developed by the [XNUVA Blockchain Project](https://europazeus.org/). It brings together engineering developed across six legacy currencies into a new blockchain, combining native CPU mining, hybrid consensus and integrated Quantum Shield protection.

## Christmas Alpha — v0.1.0-alpha.1

**Released 11 December 2026 · Public mainnet alpha · Production qualification in progress**

[**Download Uminta Christmas Alpha**](https://github.com/Xnuva-Blockchain-Project/Uminta/releases/tag/v0.1.0-alpha.1) · [Explore the blockchain](https://ezhscan.com/) · [Report a bug](https://github.com/Xnuva-Blockchain-Project/Uminta/issues)

| Platform | Download |
|---|---|
| Ubuntu x86-64 | [ZIP archive](https://github.com/Xnuva-Blockchain-Project/Uminta/releases/download/v0.1.0-alpha.1/qualification-ubuntu-x86_64.zip) |
| Windows x86-64 | [ZIP archive](https://github.com/Xnuva-Blockchain-Project/Uminta/releases/download/v0.1.0-alpha.1/qualification-windows-x86_64.zip) |
| macOS Apple Silicon ARM64 | [Portable ZIP archive](https://github.com/Xnuva-Blockchain-Project/Uminta/releases/download/v0.1.0-alpha.1/uminta-macos-arm64-portable.zip) |

The three packages passed native startup and shutdown qualification; public-network and broader production acceptance remain in progress. Verify the SHA-256 checksums in the [release notes](https://github.com/Xnuva-Blockchain-Project/Uminta/releases/tag/v0.1.0-alpha.1) before use. Executables retain their original compiled version identity, `0.1.0-foundation-dev`. The macOS bundle is ad-hoc signed, not Apple-notarized; Gatekeeper may restrict normal startup.

> [!WARNING]
> This alpha runs on the live Uminta mainnet. Payments and staking use real UMTA, and software defects can cause permanent loss. Back up your wallet before testing and use only an amount you are prepared to lose. Production qualification is still in progress.

## Features

- Native RandomX CPU mining, without an external miner.
- Hybrid proof-of-work and proof-of-stake consensus.
- Integrated Quantum Shield protected receiving, payments and staking. This is not a claim of complete quantum immunity.
- Native graphical wallet, daemon, command-line client and wallet utility.
- Long-term monetary issuance with explicit mining, staking and development accounting.
- Independent genesis, network identity and blockchain history.

## Monetary and network specification

| Parameter | Specification |
|---|---|
| Currency | Uminta (UMTA) |
| Smallest denomination | Prince — 100,000,000 per UMTA |
| Maximum lifetime issuance | 100,000,000 UMTA |
| Ordinary issuance envelope | 50,000,000 UMTA |
| Reserved migration envelope | 50,000,000 UMTA — inactive |
| Uminta restitution issuance | Zero; historical Numoneta restitution remains separate |
| Genesis | Zero value; message `E pluribus unum` |
| Target block interval | 180 seconds |
| Ordinary emission | 256 nominal years; 44,851,200 scheduled blocks; six Fibonacci-inspired epochs |
| Public subsidy allocation | 61.8% mining / 38.2% staking after development deduction; cumulative category limits, not a guaranteed reward per block |
| Development contribution | 1% of actual ordinary issuance; 0.5% of transaction fees |
| Mainnet P2P port | 28342 |
| Mainnet RPC port | 28341 — keep private |
| Licence | MIT for project-owned code, subject to preserved third-party notices |

See the [production issuance limits and accounting implementation](core/src/consensus/founding_issuance.h) and the [engineering register](UMINTA-ENGINEERING-REGISTER.md) for precise rules and qualification scope.

## Getting started

1. Download the package for your platform from the official release.
2. Verify its SHA-256 checksum and follow the release-specific dependency and launch guidance.
3. Keep Uminta data separate from other currencies. Never overwrite a legacy wallet or chainstate.
4. Back up your wallet securely and allow synchronization before transacting. Keep RPC private and protect authentication credentials.
5. Participate voluntarily in mining, staking, ordinary or protected transactions, and report your observations. Rewards are not guaranteed.

Canonical mainnet genesis:

```text
2747cbcdc7fe738c13bb2aa2c317a2bc947710dc338a12fbdb5608b6ed5ee6e4
```

For package provenance, current limitations and the ongoing alpha acceptance checklist, see [Alpha testing guide](docs/ALPHA_TESTING.md).

## Community testing and security

We welcome successful test reports, bug reports, independent code review and constructive criticism. Include your operating system, executable version, reproduction steps and relevant redacted logs. Public block and transaction identifiers may be useful for accounting or network acceptance reports. Never disclose private keys, wallet files, passphrases or RPC credentials.

- [Public issues and test feedback](https://github.com/Xnuva-Blockchain-Project/Uminta/issues)
- [Private vulnerability reporting](https://github.com/Xnuva-Blockchain-Project/Uminta/security/advisories/new)

The alpha retains wallet, mining, staking and Quantum Shield functionality for voluntary mainnet testing. Outstanding production acceptance includes mature staking, protected payment and fee accounting, network and competing-branch resilience, exact final-candidate sustained operation and desktop usability. The production declaration interlock remains in place. The published alpha does not constitute official production approval.

## Seven currencies, shared engineering

Uminta is a new independent currency and a technological foundation for the modernisation of [Aurzola](https://github.com/Xnuva-Blockchain-Project/Aurzola), [Denzuve](https://github.com/Xnuva-Blockchain-Project/Denzuve), [Duprezo](https://github.com/Xnuva-Blockchain-Project/Duprezo), [Asveru](https://github.com/Xnuva-Blockchain-Project/Asveru), [Sestovi](https://github.com/Xnuva-Blockchain-Project/Sestovi) and [Numoneta](https://github.com/Xnuva-Blockchain-Project/Numoneta). Each retains its own blockchain history, ownership and monetary policy.

The project intends to use staged alpha releases for the legacy currencies as their respective candidates become ready, reusing applicable qualified modules and evidence. This is a development strategy, not an announcement that those alpha packages are available.

Uminta is the planned permanent voluntary inbound swap option for holders of the six legacy currencies. Swaps remain inactive pending qualified procedures, entitlement verification, reserve accounting and approval. There is no compulsory conversion, guaranteed redemption or published conversion ratio. Do not send assets or disclose private keys in anticipation of a swap.

## Development and documentation

| Resource | Purpose |
|---|---|
| [core/](core/) | Active native application source |
| [INSTALL](INSTALL) | Development build reference and alpha installation guidance |
| [Engineering register](UMINTA-ENGINEERING-REGISTER.md) | Qualification history, scoped passes and outstanding production gates |
| [Mainnet operations](programme/operations/MAINNET-NETWORK.md) | Network configuration and operational history |
| [Golden Standard](https://github.com/Xnuva-Blockchain-Project/Golden-Standard-Modernisation) | Shared engineering and production acceptance requirements |
| [Historical donor evidence](programme/legacy-evidence/donor-source/) | Preserved historical reference, not a build or deployment entry point |

Use the published alpha archives for end-user testing. Main is the development source; a source commit is not automatically a qualified distribution package. Previously completed functional qualification remains valid within its tested scope.

## Licence and attribution

Uminta-specific contributions are licensed under the MIT licence. See [LICENSE](LICENSE), [COPYING](COPYING) and [native core notices](core/COPYING). The repository preserves donor history and attribution; third-party components and submodules retain their respective licences and notices. Inherited names and historical instructions are not Uminta operating guidance.

---

**Six histories. One currency.**  
[XNUVA Blockchain Project](https://europazeus.org/) · [EZHScan](https://ezhscan.com/) · Christmas 2026
