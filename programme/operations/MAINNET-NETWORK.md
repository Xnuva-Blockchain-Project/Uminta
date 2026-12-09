# Uminta mainnet network deployment

Development mainnet, executable checkpoint c4cefa9e9143ea8471092b7f29b801ff6bed6d82 (all three permanent nodes upgraded 9 December 2026). Public production release remains unapproved.

## Canonical network configuration

Use native dual-stack defaults: -listen=1 -port=28342 without restrictive explicit -bind or -whitebind. Core binds IPv4 and IPv6 wildcard listeners when neither option is set; actual socket availability depends on the host. Keep RPC private with -rpcport=28341 -rpcbind=127.0.0.1 -rpcallowip=127.0.0.1 and existing authentication. See the [wallet-disabled relay example](systemd/uminta-node.service.example). Adapt paths, account, runtime libraries and existing operational options; do not replace wallet/mining services with this example.

For existing Linux services:
1. Inspect sudo systemctl cat uminta-node --no-pager and systemctl show uminta-node -p FragmentPath -p DropInPaths -p ExecStart --no-pager. Later lexical drop-ins can reset ExecStart and override earlier ones. Inspect daemon configuration for conflicting options.
2. Back up the authoritative file outside the drop-in directory. Remove only the restrictive P2P IPv4 bind argument, preserving unrelated settings. Avoid competing full-command overrides.
3. Reload systemd and restart one node at a time. Allow chainstate startup to finish before testing socket readiness. Confirm active service, both P2P listeners with ss -lnt, original chain identity and private RPC. Restore the previous configuration if startup fails.
4. On a public UFW-managed relay, allow TCP 28342 and verify the rule exists; do not open RPC 28341 or modify legacy rules. Verify reachability from another node.

## Peer discovery and recovery

Manual addnode/connect links can preserve connectivity but are not automatic recovery voters. Existing routable address records can support ordinary automatic selection; enabled DNS/fixed-seed switches alone do not establish discovery when no seeds exist. Use stable public endpoints and ordinary discovery, not a permanent forced topology. The native recovery gate requires positive exact-parent observations from two eligible automatic outbound groups, not merely two sockets, two IP addresses or two manually selected peers. IPv6 may provide a distinct keyed group but is not proof of independent ownership or network infrastructure. Do not manufacture diversity by aliasing a single peer or bypass the reviewed gate.

On 9 December 2026 Contabo's P2P listener was reachable from T620 after its missing UFW rule was added. Its manual peer entry was removed and its existing address database retained. Node01's authoritative peers.conf was corrected to remove IPv4-only binding; operator output confirms IPv4 and IPv6 listeners and active service. The earlier drop-in was superseded by peers.conf; do not repeat that approach. IPv6 reachability, address stability, automatic eligible outbound groups and autonomous next-block acceptance remain unverified. No additional infrastructure, consensus change, mining activation or public release is authorised by this configuration work.

## Candidate default bootstrap (not deployed)

The public-bootstrap feature branch adds the existing Contabo Uminta P2P endpoint as one native BIP155 fixed seed for ordinary mainnet only. It is a discovery hint, not a trusted peer, forced connection, DNS seed or recovery-quorum exception. Custody-only and regtest profiles retain empty seed lists. One stable seed is a bootstrap dependency, not redundancy; Node01's changing IPv6 address is deliberately not pinned. The legacy seed unit assertion is replaced by an Uminta-specific assertion. Source changes require an incremental build and one isolated clean-datadir external automatic-join qualification using default discovery, no addnode/connect/seednode and no wallet. Verify a normal outbound connection, original genesis and matching current block hash; check peer diversity separately. Existing production executables and the 48-hour observation window are untouched. No public release or deployment is authorized by this change.
