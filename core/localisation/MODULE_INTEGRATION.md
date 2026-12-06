# Uminta shared localisation integration

Status: development integration; wallet qualification pending.

Repository:
https://github.com/Xnuva-Blockchain-Project/Localisation

Dependency path:
modules/localisation

Pinned revision:
73233b44e093f07a3a43dded29f9fc06cc71d6a2

The Git submodule commit is authoritative.
Do not automatically follow development branches.

## Application-owned inputs

- identity/uminta.json
- source-inventory.ts

The existing source inventory is inherited and must be regenerated and reviewed against current Uminta source. Do not present its old count as current qualification evidence.

Inherited language catalogues remain immutable.

## Shared responsibilities

- Identity validation.
- Portable source-key migration.
- Deterministic catalogue generation.
- Translation corrections and filtering.
- Native Qt QM compilation.
- Shared CMake resource generation.

## Outstanding qualification

- Complete Uminta wallet compilation.
- Actual wallet language selection and fallback.
- Translation and placeholder review.
- Cross-platform qualification.
- Final full application regression.

No consensus or monetary changes are authorised.
