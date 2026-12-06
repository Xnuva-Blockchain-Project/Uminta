# Uminta Profundus (UMTA)

**E pluribus unum — One from many.**

An independent cryptocurrency under development by the XNUVA Blockchain Project. Uminta consolidates the engineering foundations of Aurzola, Denzuve, Duprezo, Asveru, Sestovi and Numoneta into one new blockchain and native client.

> [!WARNING]
> Development source only. No production-ready node, live Uminta network, public swap facility or release has been established. Inherited network startup is deliberately blocked until independent genesis and consensus integration are qualified. Do not deploy this source, send assets or share private keys in anticipation of migration.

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

## Consolidation and legacy holders

Independent feature development of the six legacy currency clients has been frozen under the project policy announced on 6 December 2026. Their histories and existing assets are not altered by this repository policy. No network shutdown, forced conversion or guaranteed redemption is announced. Voluntary migration is intended subject to audited liabilities and qualified procedures, including recognised Numoneta historical restitution obligations. No conversion ratios or launch date have been approved for publication. No action is required from holders.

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
