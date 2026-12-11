# Uminta (UMTA) — Legacy currency swap ratio proposal

**7 December 2026 | Public consultation draft — not an approved or active swap facility**

> **Current status — 11 December 2026:** This dated proposal is retained for historical consultation only. The approved Uminta production envelope is 50 million ordinary issuance, 50 million inactive migration reserve and zero Uminta restitution issuance; see [consensus limits](../core/src/consensus/founding_issuance.h). The separate 10 million restitution and 40 million ordinary assumptions below are superseded. Historical Numoneta restitution remains separate. No conversion ratio or swap facility is approved or active; the public alpha does not activate swaps.

> No action is required from holders. Do not send coins, wallet files, private keys or recovery phrases. The figures below are illustrative policy proposals, not guaranteed redemption terms, a launch announcement, or a statement of market value.

## Purpose

Provide a transparent, voluntary, scarcity-based conversion route from Aurzola, Denzuve, Sestovi, Duprezo, Asveru and Numoneta into Uminta. All six legacy blockchains and their histories are to be preserved; migration is not compulsory. The intended swap facility has no planned closing date, including following any future individual legacy-chain modernisation, subject to eligible deposits, verified liabilities and available reserved capacity. No reverse swap is implied.

## Proposed monetary allocation

The Uminta founding design sets a maximum lifetime issuance of 100,000,000 UMTA. Within that ceiling, this proposal assumes a 50,000,000 UMTA ordinary legacy swap allowance, a separate 10,000,000 UMTA conditional historical restitution allowance and 40,000,000 UMTA for ordinary emission (including development deductions from ordinary issuance). These proposed migration budgets require formal approval, reconciliation with the founding monetary policy and consensus/accounting qualification. They do not represent circulating coins.

Allocate the ordinary swap allowance equally across the six chains. At 100,000,000 princes per UMTA, an equal whole-prince allocation is 833,333,333,333,333 princes (8,333,333.33333333 UMTA) per chain. Leave the two residual princes unallocated and inactive pending an explicit policy decision.

## Indicative conversion ratios

For each chain:

    UMTA per legacy coin = allocated UMTA / maximum eligible legacy supply

The calculation recognises relative scarcity, not market prices. Equal allocations imply equal UMTA entitlements for equal fractions of each chain's eligible supply; this is a proposed policy choice, not a claim of economic equivalence.

| Legacy currency | Proposed eligible ordinary supply basis | Indicative UMTA per legacy coin (rounded down to 8 decimals) | Indicative UMTA per 1,000 legacy coins (using displayed rate) | Evidence status |
| --- | ---: | ---: | ---: | --- |
| Aurzola | 4,200,000 | 1.98412698 | 1,984.12698 | Documented monetary ceiling |
| Denzuve | 21,000,000 | 0.39682539 | 396.82539 | Unverified working assumption |
| Sestovi | 40,000,000 | 0.20833333 | 208.33333 | Unverified working assumption; tail emission must be addressed |
| Duprezo | 50,000,000 | 0.16666666 | 166.66666 | Unverified working assumption |
| Asveru | 110,000,000 | 0.07575757 | 75.75757 | Documented proposed strict ceiling; activation/audit outstanding |
| Numoneta | 300,000,000 | 0.02777777 | 27.77777 | Documented proposed ordinary ceiling; native audit outstanding |

These displayed rates are indicative only. They are not approved executable constants. Before activation, verify the eligible supply, legacy denominations, actual issuance, burns, historical allocations and future emission rules on each chain. The final specification must choose exact integer conversion arithmetic; the proposed approach is to use the full rational allocation-to-supply ratio and round down only the final entitlement in princes, rather than permanently truncate the rate. Use integer arithmetic, define cumulative rounding/remainder treatment and enforce per-chain and aggregate limits.

## Numoneta historical restitution

The documented Numoneta policy establishes a 300,000,000 NUMT ordinary issuance ceiling and a separate 255,000,000 NUMT conditional historical restitution allowance, giving an absolute 555,000,000 NUMT maximum. The conditional allowance is not a premine or an existing wallet balance.

Propose applying the ordinary Numoneta conversion ratio to authenticated, uncompensated historical restitution entitlements, but charging these against the separate UMTA restitution allowance rather than the ordinary Numoneta swap allowance.

At the full rational ratio, the maximum theoretical entitlement for 255,000,000 NUMT is approximately 7,083,333.33 UMTA, leaving approximately 2,916,666.67 UMTA of the proposed 10 million restitution allowance inactive. Remaining allowance must not be diverted without explicit policy approval.

A claimant must not receive both direct UMTA restitution and a further swap payment for the same underlying legacy entitlement. If restitution is first issued on Numoneta, an eventual UMTA swap must be attributed to the correct restitution allocation with auditable provenance. If ordinary and restitution provenance cannot be reconciled, suspend the affected claim pending resolution; do not assume additional reserve capacity.

## Permanent availability and safeguards

- Participation is voluntary; existing legacy balances and networks are not altered by this proposal.
- Fix conversion ratios only after formal policy approval and monetary audit.
- No planned expiry and no market-price dependency. Indefinite availability does not mean unlimited redemption.
- A finite reserve cannot support unlimited future issuance at a positive fixed rate. For any tail-emission or uncapped currency, define a finite eligible issuance ceiling or equivalent enforceable eligibility rule before approving its rate. Do not promise that all future emissions will qualify.
- Receive eligible legacy coins first into dedicated project-controlled swap custody, verify canonical chain confirmations and ownership/claim evidence as applicable, and reconcile before releasing UMTA. Custodied legacy assets must be segregated from operating treasury funds and excluded from further swaps; no disposal or spending is authorised by this proposal.
- Prevent duplicate claims, deposit reuse and restitution double recovery; qualify chain-reorganisation handling, idempotent accounting, reserve enforcement, custody security and recovery procedures.
- Keep unclaimed allowances inactive. Never increase Uminta's 100 million lifetime ceiling to cover conversion shortfalls.
- Preserve live legacy nodes and explorer listings. There is no compulsory migration or legacy-chain shutdown.
- Publish the final audited eligibility rules, rates, reserve accounting and operational procedure separately only after qualification and applicable regulatory review.

## Outstanding approval gates

1. Verify Denzuve, Sestovi and Duprezo supply figures against canonical source and historical ledger evidence; resolve Sestovi's tail-emission eligibility.
2. Reconcile all six documented monetary policies against actual issuance and approved future schedules.
3. Approve the proposed migration budgets, equal-chain weighting and precise arithmetic/restitution attribution.
4. Qualify reserve limits, deposit and claim authentication, custody, double-claim prevention, reorganisation and payout accounting end to end.
5. Publish an approved operational policy only after Uminta production qualification and swap-specific qualification.

## Source records

- [Uminta founding specification](https://github.com/Xnuva-Blockchain-Project/Uminta/blob/main/README.md)
- [Aurzola monetary policy](https://github.com/Xnuva-Blockchain-Project/Aurzola/blob/main/README.md)
- [Asveru monetary policy](https://github.com/Xnuva-Blockchain-Project/Asveru/blob/main/README.md)
- [Numoneta monetary policy](https://github.com/Xnuva-Blockchain-Project/Numoneta/blob/main/README.md)
- [Numoneta historical restitution](https://github.com/Xnuva-Blockchain-Project/Numoneta-Historical-Restitution)

*E pluribus unum.*
