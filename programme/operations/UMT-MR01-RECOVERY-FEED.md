# UMT-MR01 — authenticated recovery observation

> Historical tooling: superseded for native mining admission by the portable P2P recovery implementation deployed at c4cefa9e9143. This file-based feed does not grant native recovery permission and is not required for public operation. See [current mainnet networking configuration](MAINNET-NETWORK.md).

The native miner accepts a temporary, local observation only when explicitly enabled with `-enablemainnetmining=1` and `-recoverstalemainnettip=1`. This does not start a mining session, change consensus or alter global initial synchronisation.

Use an existing independent, separately validating Uminta node over an already authorised private SSH path. Run the writer as the local Uminta node account. Both ends use direct IPv4 loopback cookie-authenticated RPC; CLI configuration is not read. The SSH alias must already have a verified host key in that account's known_hosts and noninteractive authentication. No new network ports, public RPC, shared key material, or wallet access are needed.

Example (replace paths and SSH alias with existing deployment settings):

```sh
python3 /absolute/path/uminta-recovery-feed.py refresh \
  --local-cli /absolute/path/uminta-cli \
  --datadir /absolute/path/local-mainnet-data \
  --ssh-host existing-independent-node \
  --remote-cli /absolute/path/remote/uminta-cli \
  --remote-rpc-arg=-datadir=/absolute/path/remote-mainnet-data
```

Use explicit `--local-rpc-arg=-rpcport=...` and/or `--remote-rpc-arg=-rpcport=...` and explicit cookie paths if required. Config files are not accepted. The Linux helper requires `ss`, `/proc`, Python 3 and a private IPv4 loopback listener owned by the node account, with a canonical Uminta executable. The CLI argument is retained as a deployment-path parameter only; the helper does not invoke it. The local and remote process identities must be independently established; no new SSH trust relationship is created. The native reader uses a private stable flock file shared with the writer. Revocation and final admission are serialized; already admitted work is not retroactively invalidated. On Windows this operational feed is not available; ordinary fresh-tip mining remains unaffected.

For unattended refresh, use a 30-second idle gap after completion through the existing trusted local management scheduler (for example a single systemd oneshot service and timer, not a mining service). Prevent overlapping invocations. A successful refresh is bounded to 40 seconds, so consecutive successful refreshes use at most 110 seconds of the 120-second observation lifetime, leaving 10 seconds for scheduling margin. Verify actual cadence on the deployed hosts. An unsuccessful refresh attempts serialized revocation; if a native admission holds the lease for more than five seconds, cleanup reports failure and the original observation expires naturally at its fixed 120-second limit. Never consider a failed refresh new evidence. The helper does not renew a timestamp unless both nodes report the same fully validated height, hash, genesis and chainwork. Machine IDs must differ. The observation is not a cryptographic proof of global network agreement and does not substitute for local chain validation. A healthy fresh-tip miner does not require a recovery observation.

If SSH, chainstate, or data-directory checks fail, fix the existing management path rather than weakening the native guard. Before deploying, configure the scheduler and verify that the local observation is created by the node account. No change to existing wallet ownership, mining Start/Stop semantics, module pins, or other currencies.

Implementation committed to development main; deployment, compilation and live acceptance are not implied.
