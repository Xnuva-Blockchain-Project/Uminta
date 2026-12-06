# Aurzola chain identity and mainnet production guard

The central local block-template guard is separate from historical block
validity and must not change the monetary policy or network consensus.
It protects against mining on a truncated or unintended alternative history.

Known mainnet genesis:
3371d05fac15f3aa5ceb494538e736ea3b9fcb5c78613ef57c0abe3205ac44a3

Candidate fingerprints observed on the legacy Debian Europa node
during the 29 November 2026 migration (independent corroboration still required):

- Block 1: b4bfd0c47191b145e6a74fedc9398cf3b08102418fc23639cca263bb533104e7
- Height 13000: fec01c387598a2323026285963474e4d14e990e3b5a9d4cacae6f93bea847e07
- Work at 13000: 000000000000000000000000000000000000000000000000000046e2d6b92b7d

Do not promote candidate values to active production configuration before
independently corroborating hashes and chainwork on a modern replay and
another authoritative legacy node. Genesis alone is not sufficient.
The runtime policy in aurzola-core/src/chain_identity_security.h remains
fail-closed with production_block_creation_enabled=false.

Before local mainnet block-template creation the node must have a configured
production policy, the correct active genesis, block 1 and buried anchor,
sufficient chainwork, no IBD, and at least one peer. This is a safety check,
not an operator permission system, IP restriction or privileged miner list.
No mainnet activation is authorised here.

Qualify positive and negative paths on disposable isolated copies, then
historical Scrypt template creation and external PoW submission, legacy
node acceptance, reward credit and maturity, recovery policy and treasury.
A successful template alone is not mining qualification. Keep RandomX
mainnet activation separate. Preserve independent currency identity.

The previous TAO-specific text is retained in Git history and is not an
Aurzola chain identity reference.
