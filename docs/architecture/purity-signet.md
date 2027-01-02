# Purity Signet architecture

Baseline: cc85cfad90dea5447ff313f3158147ebb7bf1b47.

`signet` directly selects Purity consensus; no extra mode or chain type. The
owner authorized a parameter JSON and simulated initial values after approving
the plan. Preserve original history, genesis, magic 0a03cf40 and powLimit.

The [deployment guide](../purity-signet-deployment.md) gives the operator sequence
for these components, translated from the external Chinese instructions. It
keeps signer custody separate from the miner and documents the existing
preparing-to-fixed transition without changing the architecture.

- Parameter construction: validate a fixed process configuration (H, parent
  hash, anchor tuple, three compressed public keys, activation pin, chainwork,
  ports and seeds). Keep spacing 600 and half-life 86400. Mainnet is unaffected.
- Signature checks: use parent/index height, historical challenge before H,
  new challenge at/after H. Repeat in ConnectBlock and indexed disk reads.
  Context-free caches cannot cache a height-sensitive verdict. Unsigned
  template checking is internal and cannot authorize submissions.
- RDTS: all three activation/grandfather heights are H. Keep the ordinary
  CheckOutputSizes function. Only the selected canonical BIP325 Coinbase
  commitment can exceed 83 bytes, up to 195.
- DAA: use a separate Signet calculator, identical integer formula and order,
  with powLimit < 2^239. Leave the original mainnet calculators untouched.
  Only activation permits a harder target; other heights require exact bits.
- P2P: check pinned boundaries before Signet DAA classification. Keep valid
  shared headers on a mid-batch fork, use H-1 chainwork for bootstrap, bound
  stale peers, and qualify peers by pinned-chain/full-block evidence.
- Miner: independent 2-of-3 wallet PSBT pipeline, exact GBT bits, immutable signed
  template apart from nonce, actual SHA256d work and 600s scheduling.
  Timestamped stderr logs expose waiting, signing, quorum/proposal checks,
  elapsed PoW, submission, acceptance, stale work and retries. The same PoW
  child is polled with communicate timeouts solely to report elapsed time;
  it is not restarted or cancelled by heartbeat expiry. Interrupts reap the
  child. Stdout keeps accepted-block JSON, and imports leave logging setup to
  the caller. No signing payloads, RPC credentials or raw blocks are logged.
  Two-endpoint configs remain supported. Three-endpoint configs try pairs 1+2,
  1+3, 2+3, each from the original PSBT, skipping failed or invalid endpoints
  until the next attempt. Each signer RPC has a configurable positive timeout
  (default 30 seconds); subprocess timeout kills and reaps the CLI child.
  Incomplete finalization advances to the next pair; coordinator RPC failures
  abort the attempt. Only the first finalized quorum proceeds to the unchanged
  full signed-proposal/PoW/submission path. No authority or consensus changes.
- Storage: signet/; defaults P2P/RPC 38333/38332, matching Bitcoin Signet.
  Concurrent external Core processes need separate base datadirs and port
  overrides. No AssumeUTXO in the first release; preserve replay semantics.
- Preparation: schema v2 accepts only a complete null activation group. Keep
  H at the existing inactive sentinel internally, retain historical challenge
  and Bitcoin DAA, and block assembly/mining RPCs. RPC exposes nulls and
  preparing state. No new chain type or alternative runtime chain is added.
- Freeze: prepare.py pauses P2P, requires completed unpruned sync with
  assumevalid=0, verifies all stored blocks/undo with verifychain(2,0), then
  checks recent chainstate consistency with verifychain(4,288). This keeps the
  UTXO overlay bounded while the level-2 disk scan covers full history. It
  snapshots the active parent, H-5 anchor and parent time, sets minimum work to
  parent chainwork and requests shutdown. It never derives from a header-only
  tip or changes time/bits. Operator age/readiness checks are not consensus.
- Conversion: block-index DB key S stores a Signet rule fingerprint. Preparing
  may become fixed once. Fixed H/parent/anchor/keys cannot change in that DB;
  filling the H hash is permitted and independently enforced; an existing pin
  cannot be removed or replaced. On conversion,
  recheck stored header constraints and full H+ data, downgrade cached script
  validity so candidate connection rechecks UTXOs/scripts. Failed branches and
  descendants are excluded. Validate active coins/replay heads before replay;
  incompatible active state requires backup restoration or explicit reindex.
  Missing legacy fingerprints with active H+ require chainstate revalidation.
  Revalidated stored indexes are synced before publishing the rule fingerprint,
  so a crash cannot publish the context while retaining stale legacy flags.
  Mainnet does not read/write this key and retains its activation-pin failure.
- Launch: H=318621 is obsolete; H=T+1 is frozen just before mining. H=11 remains
  the fast regression fixture. First-block pin/custody/seeds still require actual
  operational evidence. Frozen parameter changes require restoring a clean
  preparation backup or full reindex, not an online edit.

Stages: S0 -> S1 -> {S2,S3} -> {S4,S5} -> S6 -> S7. See the task index.
Generic implementation and local simulation have passed their recorded checks.
S6/S7 future official parameters, full future-height history, all-platform
release builds and public deployment remain gated on their actual evidence.
The acceptance record includes macOS/Linux ASERT comparisons, UBSan, official
Core 28.0 prefix/UTXO sync, adversarial disk/cache cases and parameter freeze.

## Chain check of peers

Bitcoin Signet and Purity Signet share the magic and the history below H, and
service bits are unverified claims (FR-07), so a node verifies each peer by
block data. The request to limited peers is from
[TASK-20261226-0110-01](../tasks/TASK-20261226-0110-01.md).

- **Evidence.** `PeerManagerImpl::ProcessBlock` sets
  `CNode::m_signet_chain_verified` when a peer supplies a block at height H or
  above that this node has validated up to its scripts and whose supplied bytes
  carry a valid Signet solution for that height. Any such block counts, however
  it arrived: in answer to the request below, through the block download or as
  a new block the peer relays. A validated block above H proves what the block
  at H proves, because its chain contains a valid block at H.
- **What depends on it.** While a peer is not verified,
  - an outbound full-relay peer is not protected from eviction for a lagging
    chain (`UpdatePeerStateForReceivedHeaders`);
  - an automatic outbound connection ends 20 minutes after it was made, or
    after this node's tip reached H-1 if that came later (`SendMessages`);
  - the peer does not count as offering the wanted services when an inbound
    connection is chosen for eviction (`m_has_all_wanted_services`);
  - `getpeerinfo` reports `signet_chain_verified=false`.
- **Request.** A synced node gets no block from a new peer until the next one
  is mined, so `UpdatePeerStateForReceivedHeaders` asks for one. It sends one
  `getdata` per peer, after a headers message whose last header is at H or
  above, for a block of the chain that header is on: the block at H, the first
  one that can verify.
- **Limited peers.** A peer that announces `NODE_NETWORK_LIMITED` without
  `NODE_NETWORK` has to keep its last 288 blocks. Asked for a block more than
  290 below its tip, it refuses and disconnects (`ProcessGetBlockData`). The
  node asks such a peer for the most recent block of the peer's chain that it
  has validated itself: the last block that the chain of the header and the
  node's own active chain share. It asks only if that block is at H or above
  and less than 286 below the last header of the message, the range
  `FindNextBlocks` uses for a limited peer. It does not ask after a full
  headers message, which more headers can follow: only the end of the peer's
  chain tells its range. A request that is not sent is left for a later
  headers message of that peer.

### Options weighed for limited peers

The request used to be for the block at H from every peer. Once the tip was
more than 290 blocks above H, every pruned peer disconnected the node right
after the handshake.

| Option | Decision |
| --- | --- |
| Verify a limited peer by a block it serves | Chosen. `ProcessBlock` already takes any block from H on, so only the request changes. The evidence and all that depends on it stay as they are. |
| Treat limited peers as a class of their own, verified without a block or exempt from the rules above | Rejected. Either a service bit would stand in for chain evidence, which FR-07 rules out, or eviction and the timeout would need a second set of rules. |
| Leave limited peers unverified and do not ask | Rejected. The disconnection would stop, but an automatic outbound connection to a pruned peer would never be protected and would end after 20 minutes unless that peer happened to deliver a new block first. |

Of the blocks a limited peer serves, the node asks for the most recent one it
has validated. The answer verifies the peer at once, and the peer can connect
up to 290 more blocks before it refuses. The oldest block of the range, 285
below the last header, was weighed as well: a node that is some blocks behind
holds it too. It leaves the peer only 5 blocks, which a pruned node in its
initial sync can connect before the request arrives.

### Limits

- A limited peer that is still connecting blocks refuses when its tip has
  moved more than 290 blocks above the requested block by the time the request
  arrives. For a node at or above the tip the peer announced, that is 290
  blocks of progress, and fewer by one for every block the node is behind.
- A node that has validated no block within 285 of the last header of a
  limited peer does not ask. It asks after a later headers message of that
  peer, and the peer is also verified by any block it supplies that the node
  validates on receipt.
- A peer that is not limited is asked for the block at H at once, also by a
  node whose tip is below H-1 and which cannot validate the answer yet. The
  request is not repeated. Such a peer is verified by a block it supplies
  later, as before.
- When the node rejects a header in the middle of a headers message, it takes
  the last header it accepted for the end of the peer's chain, here as in the
  rest of `UpdatePeerStateForReceivedHeaders`. A limited peer whose tip is
  further on can refuse the request.
- If the tip of a limited peer is the last header of a full headers message,
  the request waits for the next headers message of that peer, normally its
  announcement of the next block.
- A peer of any kind that has used up its `-maxuploadtarget` for old blocks
  disconnects a node that asks for a block more than a week older than its
  best header (`ProcessGetBlockData`). The request for the block at H is such
  a request once H is that old. This was so before and is not changed here; it
  follows from the code and has not been reproduced.
- `getblockfrompeer` still sends the request the operator asks for.
