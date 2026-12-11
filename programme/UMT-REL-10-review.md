# UMT-REL-10 — native runtime smoke qualification

Manual-only three-platform campaign; exact previously verified artifacts, no compilation. Ubuntu 22.04 runtime packages only; Windows native x64; Apple Silicon macOS 15 with portable package and no Homebrew installation. Each job independently verifies archive and binary registers; macOS additionally verifies the bundle signature before and after execution.

Offline mainnet genesis startup only, temporary data and wallet directories, P2P disabled, loopback RPC, wallet disabled for daemon/GUI, disposable wallet utility create/info, graceful stop and binary revalidation. GUI process RPC readiness is not proof of visual usability. No regtest, mining, staking or production-node modifications. Hosted runner success is not clean consumer-machine acceptance, notarization or Golden Standard mainnet qualification.

Known limits: Ubuntu runtime dependencies may be missing (fail closed, no compilation); native GUI session availability may differ by runner; original qualification artifacts expire December 18. Review exact flags and wallet utility command compatibility against build commits before dispatch. No public release approval requested.

Evidence: per-platform logs, version output, chain/network JSON, shutdown output and result.
