# UMT-REL-09E6 — historical keg restoration

Base: b9c5dd253c16a753ef1ca3f04b6a0aa474f22060
Failed run: https://github.com/Xnuva-Blockchain-Project/Uminta/actions/runs/48827728861/job/150133451912

The fd-3 correction reached OpenSSL 3.5.9 and its bottle checksum passed. Homebrew refused to install an already-present target version and the step exited 1. Later pins were not reached.

The common restoration helper handles the four manifest entries and Qtbase. It records prior versions and opt links, unlinks the formula, quarantines only the exact existing target keg outside the Cellar, clears the formula-specific opt symlink, installs the previously checksum-verified local bottle, and requires the exact physical active path plus receipt. Other version directories are retained. No global forced linking, error suppression or source fallback is introduced. Quarantined data is confined to the disposable runner. Failure remains fatal.

Existing checksum records, fd-3 isolation, four-entry count and manifest comparison, original artifact integrity, Qt checks, 23 dependency checks and downstream bundle/runtime/signing/archive checks remain unchanged. New restoration evidence supplements the existing records.

Review focus: Homebrew unlink/install semantics, absent and multiple kegs, quarantine and opt-link safety, existing target version, Qt parity, and preservation of all gates. Native execution remains unverified. GO requested only for one packaging campaign; no compilation, deployment or publication.
