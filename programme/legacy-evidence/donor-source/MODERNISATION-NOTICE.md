# Aurzola Transition Release 2 — development workspace

Branch: modernisation/aurzola-transition-release-2

This is the successor to the experimental Transition Release 1
("Frankenstein", v1.0.0-rc1). The published release remains available for
experimental non-mining node testing. This branch is not a production release.

- Preserve Europa chain identity, historical blocks, balances, keys and monetary policy.
- Preserve the 4,200,000 AUZV lifetime issuance limit and existing approved recovery schedule.
- Do not reset the chain or introduce a coin swap.
- Preserve historical Scrypt consensus. RandomX mainnet activation remains disabled.
- Do not enable mainnet template creation until the independent chain identity and mining gates pass.
- Do not overwrite existing wallet installations or deploy unqualified binaries.
- Share modular technology, not currency identities. Preserve upstream attribution.
- See programme/docs/AURZOLA-TR2-REGISTER.md for the acceptance requirements.

The inherited TAO workspace notice remains available in Git history; it is
not an Aurzola specification.
