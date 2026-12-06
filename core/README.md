# Aurzola Core modernised application source

Development source for Aurzola Transition Release 2.

Active source path: `aurzola-core/` within the repository.

NOT APPROVED FOR PRODUCTION DEPLOYMENT.

## Historical chain

Aurzola preserves the original Europa (ERA) blockchain.

Authoritative maintained Europa reference:

https://github.com/Xnuva-Blockchain-Project/Europa

Historical source commit:

f4ad062b85bf33205c726b4612714b4ea70c41b8

## Modernisation foundation

The application is derived from Bitcoin Core 31.1 and
the preserved XNUVA Blockchain Project modernisation work.

Historical Bitcoin Core reference:

9be056a8a72b624dae9623b2f7bded92c2a21c91

Preserved Aurzola functional foundation:

20fc7ddd5933ffe6770b54f4815f93e368213f85

## Mainnet compatibility requirements

- Original Europa genesis and blockchain history.
- Historical Scrypt proof-of-work validation.
- Original mainnet network identifiers and ports.
- Original address and private-key compatibility.
- Historical signature-message compatibility.
- Original monetary schedule and issuance ceiling.
- Independently qualified legacy recovery mechanism.

RandomX is enabled for isolated development qualification,
not mainnet activation.

## Shared components

The RandomX and Localisation dependencies are maintained
independently and pinned to reviewed Git revisions.

Application builds must not automatically advance
dependency revisions.

## Development safety

Use isolated development data directories.

Do not open or migrate an original Europa wallet or
blockchain directory without verified backups and an
approved migration procedure.

Do not connect experimental builds to the live network
without explicit qualification authorisation.

## Release qualification

The final branded candidate must satisfy the Golden
Standard Cryptocurrency Modernisation Handbook.

See the repository-level README for release gates.

Upstream copyright notices and applicable licences
must be preserved.
