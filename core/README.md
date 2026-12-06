# Uminta Core — native application source

**E pluribus unum**

Uminta Core is the independently maintained native client of Uminta (UMTA), developed by the XNUVA Blockchain Project using the Profundus engineering architecture.

**Development software — not approved for production deployment.**

The active source directory is `core/`. See the [project specification](../README.md), [build instructions](../INSTALL) and [engineering register](../UMINTA-ENGINEERING-REGISTER.md).

## Independent blockchain

Uminta is a new blockchain, not a continuation or reset of a donor blockchain. Its founding design specifies:

- Independent genesis, zero genesis issuance and no unrestricted premine.
- Maximum lifetime issuance of 100 million UMTA, inclusive of conditional migration and restitution allowances.
- 100 million Prince per UMTA.
- RandomX V2 CPU mining and selective proof of stake.
- 180-second target block interval and 256-year nominal ordinary emission.
- Quantum Shield consensus protection required before production release.

These are design requirements, not a claim that all native consensus rules are implemented. The isolated development regtest genesis proof has been solved and recorded; native parity, full consensus integration and mainnet genesis remain outstanding. Network startup is held pending qualification.

## Shared engineering

Shared RandomX, localisation and Profundus dependencies must remain pinned to reviewed revisions. Changes require targeted qualification.

## Build and safety

Use separate build and data directories. Do not open existing production wallets or connect experimental software to live networks. See [INSTALL.md](INSTALL.md) and the [security policy](SECURITY.md).

## Provenance and licence

This native client derives from Bitcoin Core and prior XNUVA modernisation work. Original attribution, licence notices and historical engineering evidence are preserved. Donor histories are not Uminta consensus or deployment instructions.

See [COPYING](COPYING) and the [repository MIT licence](../LICENSE). Historical source is retained under [legacy evidence](../programme/legacy-evidence/).

*E pluribus unum.*
