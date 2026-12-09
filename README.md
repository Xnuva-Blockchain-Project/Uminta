# Uminta Profundus (UMTA)

**E pluribus unum — One from many.**

An independent cryptocurrency under development by the XNUVA Blockchain Project. Uminta consolidates the engineering foundations of Aurzola, Denzuve, Duprezo, Asveru, Sestovi and Numoneta into one new blockchain and native client.

> [!WARNING]
> Development source only. As of 9 December 2026, all three permanent mainnet nodes have been upgraded to executable checkpoint `c4cefa9e9143`; the original first block was preserved. Subsequent operational configuration and documentation commits do not change that executable identity. See the [engineering register](UMINTA-ENGINEERING-REGISTER.md) and [mainnet network configuration](programme/operations/MAINNET-NETWORK.md). Recovery and production release qualification remain outstanding; official production release and public swaps remain unapproved. Do not deploy this branch as a release, send assets or share private keys in anticipation of migration.

## Founding specification

| Parameter | Design |
|---|---|
| Maximum lifetime issuance | 100,000,000 UMTA, including conditional migration and restitution |
| Atomic denomination | Prince (100,000,000 per UMTA) |
| Genesis | Zero value; exact message `E pluribus unum` |
| Block interval | Target 180 seconds |
| Ordinary emission | 256 nominal years; 44,851,200 scheduled blocks; six Fibonacci-inspired epochs |
| Consensus | RandomX CPU mining and selective proof of stake |
| Public subsidy split | 61.8% mining / 38.2% staking, after development deduction |
| Development contribution | 1% of actual ordinary issuance; 0.5% of transaction fees |
| Security | Quantum Shield integration and consensus qualification required from inception |
| Licence | MIT for project-owned code, subject to preserved third-party notices |

The design is not a statement of implemented or independently audited consensus. The full native client has not yet been qualified. Ticker clearance, final migration budgets, claim verification and security remain outstanding.

## Seven-currency development strategy — 8 December 2026

Following the establishment of the Uminta mainnet, the project has approved resumption of the independent modernisation programmes of Aurzola, Denzuve, Duprezo, Asveru, Sestovi and Numoneta. This supersedes the development freeze announced on 6 December 2026. Uminta is an independent currency and the reference technological foundation for future modernisation, not a replacement for the six existing chains. Preserve their separate genesis, histories, ownership, monetary policies and previously qualified work. Complete Uminta first, then modernise the other currencies methodically, one at a time, with independent engineering review and applicable Golden Standard qualification. No live network or consensus changes are authorised by this decision.

Uminta remains the planned permanent voluntary inbound swap option for holders of all six currencies, subject to qualified procedures, verified deposits and entitlements, reserve availability, reconciliation and applicable requirements. Preserve recognised Numoneta historical restitution commitments and prevent duplicate claims. No compulsory conversion, guaranteed redemption, published conversion ratio or live swap activation is announced. Do not send assets or disclose private keys in anticipation of a swap. No action is required from holders.

## Native source

The active native source is [core/](core/). Historical donor source and scripts are preserved under [programme/legacy-evidence/donor-source/](programme/legacy-evidence/donor-source/); they are not Uminta build entry points. See [INSTALL](INSTALL) for development build entry points.

## Development roadmap

1. Independent genesis, addresses, network identifiers and data paths.
2. Integrate pinned RandomX, selective staking and Quantum Shield components.
3. Enforce exact cumulative issuance, reward provenance and reorganisation accounting.
4. Qualify the native wallet, GUI, CPU miner and node with reproducible builds.
5. Test isolated multi-node operation, recovery and sustained operation before release.
6. Audit and qualify voluntary migration separately.

The standalone ordinary emission arithmetic regression is recorded in the engineering register; it does not establish lifetime consensus enforcement or runtime qualification.

## Source and licensing

The repository preserves donor history and attribution. Uminta-specific project contributions are licensed under the MIT licence; see [LICENSE](LICENSE), [COPYING](COPYING) and [native core notices](core/COPYING). Third-party components and submodules remain subject to their own licences and notices. Inherited paths, historical documents and names may still refer to donor currencies; they are not Uminta operating instructions. Do not use inherited deployment scripts as Uminta instructions.

Security-sensitive findings should be reported privately to project maintainers through an available private reporting channel, not posted with credentials or exploitable details.

*E pluribus unum.*
