# Beta-STD-02A — native qualification campaign

Follow-up to STD-02A-P2P-TRANSPORT.md. Place the optional default-off flag last in CConnman::Options to preserve positional aggregate compatibility. Place the pure policy regression in a non-node-fixture Boost suite; retain existing network fixture suite unchanged.

The identical beta-reference-native.yml runs only on Beta source pushes (or explicit dispatch), Ubuntu x86-64, contents: read. Reuses existing pinned OpenSSL 3.5.10 and Cap'n Proto 1.5.0 dependency procedure. Builds test_bitcoin with the native CPU mining, wallet, IPC, RandomX and Shield features enabled, non-production profile. Runs peer_qualification_policy_tests and net_peer_connection_tests; uploads evidence only. No release publication or mainnet start is part of this campaign. Workflow YAML parsed and all Bash step bodies passed syntax check locally; native result pending. No propagation to derivative rockets until evidence is green and independently reviewed.
