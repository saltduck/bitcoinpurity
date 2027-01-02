# Block requests to limited peers: compatibility contract

- **P2P.** No message, service bit or protocol version changes. After a
  headers message the block download no longer sends `getdata` to a limited
  peer for a block 286 or more below the best block it knows that peer to
  have. Requests for blocks within that range are unchanged. The one request
  by which a node on Purity Signet checks a peer's chain is not part of the
  block download. For a limited peer it follows the
  [contract of the chain check](purity-signet.md#chain-check-of-peers).
- **Peers.** A pruned peer no longer disconnects a node for such a request.
  A node that needs older blocks gets them from peers that announce
  `NODE_NETWORK`, as the regular block download already arranged.
- **RPC and options.** None added or changed. `getblockfrompeer` still sends
  the request the operator asks for, to any peer.
- **Logs.** With the `net` category, a limited peer logged
  `Ignore block request below NODE_NETWORK_LIMITED threshold` before
  disconnecting. This node's block download no longer causes that line on its
  peers.
- **Data.** No change to stored data.
