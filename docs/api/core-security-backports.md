# Security backport compatibility contract

There are no new RPCs, P2P messages, configuration options or consensus rules.
Configured send/receive buffer thresholds retain their meaning. Peers paused
for sending continuously for more than 20 minutes are disconnected, including
legacy peers lacking nonced ping support. TCP urgent data cannot bypass a
receive pause on select platforms. Since the
[bitcoin/bitcoin#36716](https://github.com/bitcoin/bitcoin/pull/36716)
follow-up, only a pending non-blocking connect monitors select's exception set,
which Windows needs to report a failed connection; established connections
never do, so urgent data does not wake them at all.

Block/undo offsets and file byte counters become uint64_t internally. Existing
VARINT-encoded positions retain identical bytes; block/undo payloads, indexes
and RPC output schemas are unchanged. Rebuild consumers of the internal C++
BlockInfo interface because its data_pos member widens. No routine reindex,
rescan or database conversion is required for healthy data.

As in the upstream fix, non-Windows 32-bit file-positioning limits and FAT32's
4 GiB file limit remain. See the
[upstream undo advisory](https://bitcoincore.org/en/2026/10/28/disclose-undo-overflow/).

Since [bitcoin/bitcoin#36906](https://github.com/bitcoin/bitcoin/pull/36906),
RPCs return a decoding error for transactions with more than 24,390 inputs or
111,111 outputs, rather than decoding them or reporting `bad-txns-oversize`.
P2P messages containing such a transaction, or one without inputs or without
outputs, are ignored as malformed: the peer is no longer disconnected for such
a block, and such a transaction is no longer added to the reject filters.
Through RPC, transactions without inputs or outputs are still decoded, and
rejected by validation with the same reasons as before.

Rebuild and restart the node to activate these fixes. Existing corruption is
not detected or repaired by this backport. No release, upload or deployment
is part of TASK-029.

## IPC message contents in debug.log (Core #37036)

`-loglevel=trace` and `-loglevel=ipc:trace` no longer add the contents of IPC
requests and responses to `debug.log`; for IPC messages they act like debug
level. The IPC schemas, RPCs and options are unchanged. A `debug.log` written by
an earlier version with IPC trace logging may contain wallet passphrases and
private keys; the node does not remove them.
