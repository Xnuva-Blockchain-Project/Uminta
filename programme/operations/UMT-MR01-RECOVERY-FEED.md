# UMT-MR01 — authenticated recovery observation

The native miner accepts a temporary, local observation only when explicitly enabled with `-enablemainnetmining=1` and `-recoverstalemainnettip=1`. This does not start a mining session, change consensus or alter global initial synchronisation.

Use an existing independent, separately validating Uminta node over an already authorised private SSH path. Run the writer as the local Uminta node account. Both ends must use local cookie-authenticated CLI access, not a remote RPC endpoint; ensure the node configurations bind their RPC clients locally. The SSH alias must already have a verified host key in that account's known_hosts and noninteractive authentication. No new network ports, public RPC, shared key material, or wallet access are needed.

Example (replace paths and SSH alias with existing deployment settings):

```sh
python3 /absolute/path/uminta-recovery-feed.py refresh \
  --local-cli /absolute/path/uminta-cli \
  --datadir /absolute/path/local-mainnet-data \
  --ssh-host existing-independent-node \
  --remote-cli /absolute/path/remote/uminta-cli \
  --remote-rpc-arg=-datadir=/absolute/path/remote-mainnet-data
```

Use `--local-rpc-arg=-conf=...` and/or `--remote-rpc-arg=-conf=...` (and the actual local RPC port/cookie path) where the installed service requires them. The local datadir must be owned by the node account, private, and the actual native mainnet directory. The helper uses Python 3 on each existing node and sends its read-only observer over SSH stdin; no remote script installation is required. Do not create an SSH trust relationship automatically or copy credentials.

For unattended refresh, invoke the same command every 30 seconds through the existing trusted local management scheduler, preventing overlapping invocations (for example a single systemd oneshot service and timer, not a mining service). Allow the command to finish or time out before another refresh. The native reader accepts evidence no older than 120 seconds; a failed refresh removes its previous observation and leaves recovery fail-closed. The helper does not renew a timestamp unless both nodes report the same fully validated height, hash, genesis and chainwork. Machine IDs must differ. The observation is not a cryptographic proof of global network agreement and does not substitute for local chain validation. A healthy fresh-tip miner does not require a recovery observation.

If SSH, chainstate, or data-directory checks fail, fix the existing management path rather than weakening the native guard. Before deploying, configure the scheduler and verify that the local observation is created by the node account. No change to existing wallet ownership, mining Start/Stop semantics, module pins, or other currencies.

Implementation committed to development main; deployment, compilation and live acceptance are not implied.
