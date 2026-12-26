# Block requests to limited peers

## The two sides

A limited peer announces `NODE_NETWORK_LIMITED` without `NODE_NETWORK`
(`IsLimitedPeer` in `src/net_processing.cpp`). It has to keep its last
`NODE_NETWORK_LIMITED_MIN_BLOCKS` (288) blocks.

- **Serving.** `PeerManagerImpl::ProcessGetBlockData` of a node that is
  itself limited ignores a request for a block more than 288 + 2 below its tip
  and disconnects the peer, unless the peer has the `noban` permission. It
  does so to keep its prune height private.
- **Requesting.** Two places of the block download choose blocks to request:

  | Function | When | Rule for a limited peer |
  |---|---|---|
  | `FindNextBlocks` | Regular download, from `SendMessages` | Skips a block 288 − 2 or more below the peer's best known block (Bitcoin Core #28120) |
  | `HeadersDirectFetchBlocks` | After every headers message that connects, when the tip is recent | The same rule, added here |

  The two blocks on either side leave room for the tips of the two nodes to
  differ for a moment.

## What went wrong

`HeadersDirectFetchBlocks` walks back from the last header of the message to
the active chain and collects the blocks it lacks and has not requested, up
to 17. If the walk reaches the active chain it requests them, oldest first.

A node more than 288 blocks behind a limited peer downloads the recent blocks
through `FindNextBlocks`. While they are missing, the walk collects more than
16 of them and gives up. Once they have arrived or are in flight, the only
blocks left to collect are the older ones that the regular download leaves
out. There are few of them when the node is not far beyond the range, so the
walk reaches the active chain and the node asks the limited peer for exactly
the blocks it will not serve. The peer disconnects.

One headers message at the wrong moment is enough. During catch-up of the
deep-reorg parking the node asks qualifying peers for headers every 5 seconds
(`PARK_CATCHUP_QUERY_INTERVAL`), so the moment comes soon. Whether the last
recent blocks arrive before the disconnection is a race; under sanitizers it
made `p2p_node_network_limited.py` fail now and then, with the node left
without the tip.

## The change

The walk leaves out a block that the limited peer would refuse, by the same
expression as `FindNextBlocks`. `pindexBestKnownBlock` is set when the walk
runs: `UpdatePeerStateForReceivedHeaders` records the last header of the
message just before.

Leaving the block out, and not ending the walk, keeps the fetch of blocks
within the range: a newly announced tip is still requested at once. The walk
can then pass more index entries than before, as it already does over blocks
whose data is present; it only follows `pprev` under `cs_main`.

## Limits

- The rule measures from the best block the node knows the peer to have. A
  peer whose tip is more than a few blocks above that can still be asked for
  a block it refuses. The regular download has the same limit.
- A block 286 to 290 below the peer's tip would be served and is not
  requested. The regular download leaves the same gap. It matters only to a
  node whose tip is recent and that is nevertheless that far behind its only
  peer.

## Other requests

The block download has no other place that asks a limited peer for old
blocks: block inventory leads to a headers request, and the compact block
paths ask for the announced block near the tip.

Two requests outside the block download are not covered. `getblockfrompeer`
sends what the operator asks for. On a signet with the Purity rules,
`UpdatePeerStateForReceivedHeaders` asks each peer once for the block at the
activation height, to check which chain the peer is on, whatever that peer
keeps; a pruned peer more than 290 blocks beyond that height refuses and
disconnects.
