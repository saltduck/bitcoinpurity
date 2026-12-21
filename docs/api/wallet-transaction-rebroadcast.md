# Manual wallet transaction rebroadcast RPC

`rebroadcastwallettx "txid"` takes one 64-character hexadecimal transaction ID
and acts on the selected wallet. `listtransactions` includes wallet transaction
IDs. The RPC accepts both incoming and outgoing transactions, including those
already in the local mempool.

- `null` means the transaction was accepted into the local mempool or was
  already there, and the node attempted to relay it. The node may queue zero
  announcements if no connected peers can receive transaction announcements or all
  such peers already know the transaction. Peer receipt is asynchronous.
- `-8` means the transaction ID is invalid or the transaction is absent from the
  wallet, abandoned, a coinbase, confirmed, or conflicted on chain.
- `-1` means wallet broadcasting is disabled or the node rejected the submission.

Rebroadcasting may reveal to peers that the node is involved with the transaction.
