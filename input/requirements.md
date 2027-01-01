# Embedded DATUM Solo Mining

## Witness storage: regtest prototype (2026-12-23)

Implement the local storage mode of
[doc/purity-pqc-witness-storage.md](../doc/purity-pqc-witness-storage.md),
rules ST1 to ST15, as a regtest prototype on its own branch stacked on the
shared authorization prototype (owner, 2026-12-23).

- `-pqwitnessstorage=off|split|prune` and `-pqwitnesskeep=<n>` (default 2016,
  minimum 291), regtest only, refused together with `-prune` or `-txindex`.
- Validation records which witness elements it verified as keys and
  signatures of the three wallet scripts. Sealed block files buried deeper
  than the retention depth are split into kept records, body records and
  complete copies; in prune mode the body records are then deleted.
- A block with deleted bodies is reported as unavailable, never served with
  holes. The node announces limited service, refuses `-reindex`, `-prune` and
  `-reindex-chainstate` where they cannot work, and will not disconnect such a
  block. A complete copy of the block from any source restores it, and
  repairs a block whose stored records are damaged; a restored block is not
  deleted again.
- Before the pull request the change is reviewed by independent agents and
  every confirmed finding is fixed with a test where one is possible
  (2026-12-23).
- RPCs to inspect the state, run a pass, view what is kept of a block and
  rebuild the original block files.
- Unit tests for the record formats, and a functional test with three nodes
  that stops the node at every step of every operation. Tracked in
  TASK-20261223-0928-04.

## Shared authorization: regtest prototype (2026-12-23)

Implement the shared authorization rules of
[doc/purity-pqc-v4-shared-authorization.md](../doc/purity-pqc-v4-shared-authorization.md)
as a regtest prototype, tests first. The witness storage candidate is not part
of this.

- A second activation height, unset on every network. Regtest sets it with
  `-testactivationheight=pqcshared@<height>`; the node refuses to start unless
  `pqc@<height>` is set at or below it.
- Rules SA1 to SA12 in consensus, limited to the exact single-signature
  script. Version 3 behaviour is unchanged for every transaction without a
  script-only input.
- The mempool applies the rules of the next block and, after a reorganization
  that leaves the next block below the height, removes shared transactions
  and their descendants.
- The signature cache keeps signatures made with a context apart from
  ordinary ones. Relay policy needs no new exemption.
- Unit tests and a functional test with signatures from the independent
  Python implementation. Tracked in TASK-20261223-0928-03.

## Post-quantum signatures, version 4 candidate: shared authorization (2026-12-23)

Record the owner's draft "Bitcoin Purity PQC v4, 4.0-draft.1" as a candidate
specification, documents only. The rules are in
[doc/purity-pqc-v4-shared-authorization.md](../doc/purity-pqc-v4-shared-authorization.md).
Version 3 stays the specification the code must match. No code change and no
activation on any network.

Owner decisions for version 4:

- From a second height H4 ≥ H3, a transaction whose inputs all spend the exact
  single-signature script T1 may authorize the inputs that share one script
  with one ML-DSA-65 key and one signature, carried by the first of them; the
  others carry only the script.
- Shared authorization is open to exact T1 only. The ML-DSA branch of the
  dual-path script T2 is not included (2026-12-23).
- The shared path is an exact consensus template, allows `SIGHASH_ALL` only and
  signs with the context `"P2WSH/ML-DSA-65/group/v1" || U || LE32(a)`, where U
  commits to every spent output. This departs from version 3 on the shared
  path only; the ordinary path keeps general script, six hash types and the
  empty context.
- Hard fork, regtest only. No new opcode, witness version, output type,
  address format, transaction version or serialization, no chain identifier,
  no replay protection. Block weight, witness discount and static signature
  operation counting are unchanged.
- Wallets apply strict isolation checks before creating post-quantum-only
  outputs and keep giving out T2 addresses for receiving.
- The local witness storage scheme of the same draft is a separate candidate
  specification, [doc/purity-pqc-witness-storage.md](../doc/purity-pqc-witness-storage.md):
  after full validation and burial, a node may store apart and later delete
  the bodies of verified ML-DSA-65 keys and signatures, keeping every other
  byte of the block, and must then stop announcing or serving complete
  history. It is local, changes no consensus rule and is independent of
  shared authorization.
- Tracked in TASK-20261223-0928-01 (shared authorization) and
  TASK-20261223-0928-02 (storage).

## Post-quantum signatures, version 3 design (2026-12-22)

Revise the post-quantum design from version 2 to version 3, first as documents
only and, after the owner's review on 2026-12-22, in code. The rules are in
[doc/purity-pqc-consensus.md](../doc/purity-pqc-consensus.md), which now
describes version 3. No activation on any public network.

Owner decisions for version 3:

- Keep ML-DSA-65. ML-DSA-87 from the task brief is not adopted; it may be
  revisited before a mainnet activation.
- An ML-DSA-65 check takes a 32-byte SHA-256 public key hash as its top
  operand, with the public key and signature below it. The hash must be the
  literal pushed immediately before the check opcode in the witnessScript, so
  consensus enforces the commitment.
- Allow M-of-N multisignature in script: the oversized witness elements are k
  public keys and k signatures, exactly k checks run, and the checks have
  distinct hashes and distinct signatures. This replaces the limit of one
  check per input.
- In an input carrying such elements the `OP_IF` argument must be minimal by
  consensus.
- The single-signature, dual-path and multisignature scripts are wallet
  standards, not consensus templates; general script stays available.
- Wallets give out dual-path addresses for receiving payments, so that coins
  received on a chain without these rules can be spent there (2026-12-23).
- The existing signing RPCs do not keep a complete ML-DSA-65 witness. This is
  left to the wallet work and recorded as a known limitation (2026-12-23).
- Everything else of version 2 stays: native P2WSH only, fixed-height hard
  fork with no public activation, no new opcode, witness version, output
  type, address format or transaction version, unchanged BIP143 and no replay
  protection, existing witness discount and block weight.
- Documents are in English and follow the existing document flow. Tracked in
  TASK-20261222-0557-09 (design) and TASK-20261222-0557-10 (implementation).

## Post-quantum signatures: consensus and policy prototype (2026-12-22)

Implement the reviewed post-quantum signature design as a regtest prototype.
The normative rules are in [doc/purity-pqc-consensus.md](../doc/purity-pqc-consensus.md).

- Fixed-height hard fork with no activation height on mainnet, testnet or
  signet; regtest uses `-testactivationheight=pqc@<height>`.
- No new opcode, witness version, output type, address format or transaction
  version. Keep the signature hash algorithm and add no replay protection.
- Only inputs spending native P2WSH outputs. `OP_CHECKSIG` and
  `OP_CHECKSIGVERIFY` verify ML-DSA-65 (FIPS 204, pure interface, empty
  context) for a 1952-byte public key and a 3310-byte signature element whose
  last byte is one of the six existing hash types; the message is the BIP143
  digest. A failed check fails the script.
- The witness stack may hold oversized elements only as exactly one such key
  and one such signature, and at most one ML-DSA-65 check runs per input; with
  the oversized pair present exactly one must run. `OP_CHECKMULTISIG`, sigop
  counting, block weight and the witness discount are unchanged. Keep general
  script functionality; multisignature is by off-chain threshold signing.
- Mempool rules follow the height of the next block. After a reorganization
  below the activation height, remove transactions carrying the oversized
  pair. Standardness deducts the serialized pair (5268 bytes) from the
  `-maxscriptsize` witness limit and exempts the pair from the 80-byte witness
  element limit; other limits are unchanged. No separate relay switch.
- Verify with an unmodified copy of the `mldsa` directory of mldsa-native
  v2.1.0, built without native backends so all platforms run the portable C
  code. Add a pure-Python ML-DSA-65 to the functional test framework as an
  independent implementation.
- Use TDD and reviewable commits under TASK-20261222-0557-01 through -08.
  Wallet support, signet or mainnet activation, threshold signing, an ECDSA
  sunset and optimized backends are out of scope.

## SRI Stratum V2 protocol libraries v1.14.0 (2026-12-30)

Raise the unmodified SRI protocol libraries of the embedded SV2 gateway from
commit d1d30f3e755b0a5108633e1be7012034a8caaecd (ten commits before v1.13.0) to
release v1.14.0, commit 1b04bb2941c9496aed06bf78c8071ee9f7c29cb8. This
supersedes the commit named under "Embedded Stratum V2 pooled mining". Keep
pinning by commit, Rust 1.96.0 and every crates.io version in the lockfiles.
Update both lockfiles and the depends crate list together. Adapt only this
repository's code to the changed library interfaces; dependency sources stay
unmodified.

The release enforces the SV2 rule that a STR0_255 field holds printable ASCII
(0x20 to 0x7E). The gateway sends `sv2identity` and the hosts of `sv2pool` and
`sv2jds` in such fields, so they must be printable ASCII. Other values fail
startup like any invalid SV2 configuration, instead of failing every connection
attempt. Stratum V1 notifications (`mining.notify`, `mining.set_difficulty`)
carry `"id":null`, as the release emits them. Other options, RPC fields, share
counters and the SV2 messages the gateway sends are unchanged.

Add failing tests first. Verify the Rust tests, the offline depends build, a
node build with `feature_sv2.py`, and the gateway against a pool built with the
previous commit. See TASK-20261230-1907-01.

## Purity Signet chain check of pruned peers (2026-12-26)

On Purity Signet a node asks each peer once, after a headers message from that
peer, for the block at the activation height, to check that the peer is on the
Purity chain. It asks whatever the peer keeps. A peer that announces
`NODE_NETWORK_LIMITED` without `NODE_NETWORK` (a pruned node) only has to keep
its last 288 blocks and disconnects a peer that asks for an older one. Pruning
is not forbidden on Signet, so once the tip is more than 290 blocks above the
activation height, every pruned peer disconnects the node right after the
handshake.

The chain check must not ask a limited peer for a block outside the range that
peer has to keep. Not asking is not enough: an outbound peer that is not
verified is not protected from eviction and is dropped after 20 minutes, so a
limited peer must still be able to pass the check, by a block it can serve.
The check must not become weaker for peers that can serve the activation
block, and service bits alone must still verify nothing. No option, RPC or
message is added.

A functional test, written before the fix, must show a full node that stays
connected to a pruned Signet peer whose tip is more than 290 blocks past the
activation height. Track in TASK-20261226-0110-01.

## Block requests to limited peers after a headers message (2026-12-25)

A peer that announces `NODE_NETWORK_LIMITED` without `NODE_NETWORK` keeps only
its most recent blocks and disconnects a peer that asks for an older one. Since
Bitcoin Core [#28120](https://github.com/bitcoin/bitcoin/pull/28120) the
regular block download leaves such blocks out when it asks a limited peer. The
fetch that follows a headers message must follow the same rule: a node that is
more than that range behind must not ask a limited peer for the blocks below
it, however many headers messages the peer sends. Blocks within the range are
still fetched at once. No option, RPC or message changes. The single request
by which a node on Purity Signet checks a peer's chain is not part of this.

The functional test `p2p_node_network_limited.py` must show it: after the node
has downloaded the recent blocks from a pruned peer, a further headers message
from that peer leaves the two connected.

## HTTP request completion deadline (Core #36204)

Bring the behavior of Bitcoin Core [#36204](https://github.com/bitcoin/bitcoin/pull/36204)
(merge `90895b370b047d7419a57ff192d76c65520173f3`) to the HTTP server that
serves RPC and REST. A client that keeps sending bytes without ever completing
a request must be disconnected once `-rpcservertimeout` has passed since the
first bytes of that request arrived. Later reads must not extend this deadline.
The deadline ends when the request is complete, so a slow RPC keeps its
connection, and every request on a persistent connection gets its own deadline.
`-rpcservertimeout=0` keeps meaning no timeout.

Review of the first implementation (2026-12-23) adds: once the deadline has
passed, bytes that keep arriving must not delay the disconnection, and a
request that is completed after its deadline must not be handled. The deadline
of a request whose first bytes arrive together with the previous request must
not wait for further bytes; it starts when the previous response is complete.

The upstream commits cannot be cherry-picked. They change the socket-based HTTP
server that Core wrote to replace libevent, while this branch serves HTTP with
libevent's evhttp. Before implementing, verify with a test whether the libevent
versions in use already limit such clients. Use public libevent interfaces and
do not modify libevent sources. Add no option, RPC or log category, and keep
the idle timeout, response handling and request size limits. Add the regression
test before the fix. Track in TASK-20261222-0010-01.

## IPC message contents in debug.log

Backport Bitcoin Core [#37036](https://github.com/bitcoin/bitcoin/pull/37036).
Never write the contents of IPC requests and responses to `debug.log`,
including with `-debug=1 -loglevel=trace`: `Rpc.executeRpc` calls can contain
wallet passphrases and private keys. Keep logging the type of each call at debug
level. Add a regression test before the implementation. Do not modify
libmultiprocess. Track in TASK-20261221-2329-01.

## Transaction deserialization limits (Core #36906)

Backport Bitcoin Core [#36906](https://github.com/bitcoin/bitcoin/pull/36906).
Fail deserialization of a transaction as soon as it claims more inputs or
outputs than fit in a block, before allocating memory for them. In transactions
received from P2P peers, also reject missing inputs or outputs during
deserialization. Do not change consensus rules or the serialization of valid
transactions. Track in TASK-20261221-2330-01.

## Native tests for cross-compiled CI binaries

Backport Bitcoin Core #35774 and #37178 to CI. Build macOS arm64 and Windows
x86_64 binaries on Linux and run the archived executables on their target
systems in the same workflow run. Cover Qt, the core unit suite, kernel
chainstate, secp256k1, UniValue and functional tests. Exercise macOS
multiprocess IPC and previous-release compatibility. Track acceptance in
TASK-20261217-1150-01.

## Manual wallet transaction rebroadcast

Backport Bitcoin Core [#36481](https://github.com/bitcoin/bitcoin/pull/36481).
Add the wallet RPC `rebroadcastwallettx` and a Qt transaction context-menu
action for a single wallet transaction. Allow both incoming and outgoing
unconfirmed transactions. Respect `-walletbroadcast=0` and reject transactions
outside the wallet, coinbase transactions, abandoned transactions and those
confirmed or conflicted on chain. Report mempool rejection and document the
privacy implications of reannouncement. Verify reannouncement to a regtest
peer and resubmission after mempool eviction. Track in TASK-20261217-0043-01.

## Default RPC binding without IPv6 (2026-11-16)

Since the embedded SV2 change (#44) resolves numeric RPC bind addresses without
`AI_ADDRCONFIG`, a host whose kernel has no IPv6 address family (for example
`ipv6.disable=1`, or a container without it) cannot start with default RPC
settings: creating the `::1` socket fails with `EAFNOSUPPORT`, which is counted
as a bind failure. Skip a default loopback endpoint whose address family is
unsupported, as for other unavailable default endpoints, and log that it was
ignored. Hosts with IPv6 loopback keep binding both `::1` and `127.0.0.1`.
Explicitly configured `-rpcbind` endpoints that cannot be bound still fail
startup. Use the Windows error code on Windows. Add the regression test to
`test/functional/rpc_bind.py` before the fix; its bind-address helper must not
require `/proc/net/tcp6`, which such hosts lack. Tracked in TASK-20261116-0125-01.

## TASK-049 hosted acceptance and release archives

Push the current SV2 branch and run native Linux/macOS/Windows CI, including
MSVC/Qt, enabled/disabled builds and actual release archive checks. Fix project
integration and packaging failures without modifying dependency source trees.
Keep TASK-049 open until native runs and packaging acceptance pass.

## Restore optional IPC builds

Restore WITH_MULTIPROCESS as a default-OFF option. Reproduce enabled compiler
failures and fix only this project's integration. Use the unmodified libmultiprocess snapshot from Core v32.1 and
Cap'n Proto 1.2.0. Align IPC with Core v32.1 while preserving Purity
consensus, single-process binaries and embedded SV2 behavior. Reference Core
v32.1 where useful. Validate enabled daemon/Qt, actual IPC/mining calls, disabled
build and SV2 compatibility. Track concrete failures and evidence in TASK-050.

## Embedded Stratum V2 pooled mining

Provide an in-process gateway from existing Stratum V1 miners to a Purity-chain
SV2 pool using locally selected transactions and Full-Template Job Declaration.
Support mainnet and regtest, daemon and Qt on Linux, macOS and Windows. Preserve
DATUM Solo and make the two runtimes mutually exclusive. Default BUILD_SV2 to ON
and runtime sv2 to false. BUILD_SV2=OFF must require no Rust dependencies.

Use Bitcoin Core v32.1 mining semantics and assess PRs #33819, #34568, #34184,
#34644, #34672, #34020 and #33745. Preserve Purity consensus, Knots transaction
selection. Use the Core v32.1 IPC wire contract (TASK-038). Use unmodified SRI protocol libraries
pinned to d1d30f3e755b0a5108633e1be7012034a8caaecd; implement lifecycle and policy
in this repository using a Rust static library and C ABI. Pin Rust 1.96.0 and
commit Cargo.lock for reproducible dependency resolution.

Authenticate Mining and JDS connections using configured authority public keys.
Declare local templates, supply missing witness-encoded transactions, and wait
for pool acknowledgement before publishing work. Allocate unique extranonces;
separate local-valid, upstream-accepted, rejected and pending share counters.
Submit network-target solutions locally through normal validation and to the
pool. Preserve ASERT, RDTS, mandatory version bits and complete coinbase witness.

On remote failure disconnect miners, invalidate outstanding work and retry the
same pool with bounded backoff. Never fall back to Solo or pool-selected work.
Interrupt and join gateway work before node dependencies stop. Default the V1
listener to 127.0.0.1:23334 and limits to 32 total / 4 per IP. Provide optional
local authentication, one Mining/JDS endpoint pair and upstream identity.
Passwords must not enter settings.json; status must not expose miner identities
or credentials. Add getsv2info and Qt mode, configuration and backend status.
Configuration changes require restart.

Use TDD and reviewable commits under TASK-048 and TASK-031 through TASK-033, TASK-049 and TASK-051. Acceptance
requires an independent local test pool/JDS, actual external V1 proof of work,
upstream share acknowledgement and block propagation to a second regtest node.
Cover faults, reorgs, shutdown, protocol/FFI fuzzing and three-platform ON/OFF
builds. Real pool interoperability and production deployment are separate gates.
No native downstream SV2, backup pool or Signet signer integration is included.

## Catch-up-aware deep-reorg parking (audit H-1)

Parking must protect only history this node accepted while it agreed with the
network. Blocks connected while the node was catching up (after every start,
during IBD) must not shield an attacker's short extension and park the honest,
longer chain.

- Persist `BLOCK_PARK_PROTECTED` on a block when it is connected to the active
  chain outside catch-up; clear it when connected during catch-up. Missing
  flags (upgrade, crash before flush, reindex) mean unprotected, which degrades
  to ordinary most-work selection rather than locking a chain.
- Catch-up starts on every start and ends once per run, never re-entered:
  not in IBD, at least `-parkcatchuppeers` (default 3, minimum 1) qualifying
  peers report our tip as their best known block, and no qualifying peer
  reports a non-failed, non-parked block with more work than our tip.
  Qualifying peers are automatic full-relay, block-relay-only and manual
  outbound peers, excluding demoted stale-consensus peers. Block timestamps
  and tip age are not used. "Conservative catch-up end" below adds
  two conditions that only delay the end.
- During catch-up outside IBD, request headers (at most every 5 seconds) from
  each qualifying peer that has not reported our tip, so agreement can be
  observed on a quiet chain. Skip peers whose chain-sync eviction timer runs so
  existing outbound eviction keeps its getheaders slot.
- Park when the number of protected active blocks above the fork exceeds
  `parkreorgdepth`. Keep default 3, no automatic unparking, manual
  `parkblock`/`unparkblock`/`invalidateblock` semantics and persisted flags.
  Blocks protected before a restart remain protected during the next catch-up.
- Raise a node warning (RPC warnings, GUI, `-alertnotify`) while a parked
  branch with more work than the active tip exists; re-evaluate at startup and
  after `unparkblock`, `invalidateblock` and `reconsiderblock`.
- `getblockchaininfo` adds boolean `parkcatchup`.
- Consensus, P2P messages and disk formats are unchanged; the new status bit
  uses existing nStatus serialization.

## Verified-only Purity peer preference (audit M-2)

- The first 20 automatic outbound draws prefer bit-25 records only in the
  tried table, where services were confirmed by a past handshake, and select
  them through the usual tried bucket/position walk. New-table (gossip-only)
  bit-25 claims receive no preference. Without matching tried records, use
  normal selection immediately. Feelers (`new_only`) are unchanged.

Add failing regression tests first (H-1 lagging-node race, synced parking with
warning, restart protection, peer-agreement exit, AddrMan gossip-only claims).

## SV2 miner sources without authentication

With `sv2auth=0`, the embedded SV2 gateway accepts Stratum V1 connections only
from loopback, private (IPv4 RFC 1918, IPv6 `fc00::/7`) and link-local source
addresses, including IPv4-mapped IPv6, matching `datumauth=0`. Other sources
are closed on accept and need `sv2auth=1`. Configuration, RPC fields and the
upstream protocol are unchanged.

## SV2 miner connection limits

- `sv2maxperip` and the tracking of failed authorizations count per source: an
  IPv4 address, or an IPv6 /64 prefix. IPv4-mapped IPv6 addresses count as
  their IPv4 address. This matches the DATUM listener's authorization tracking.
- When `sv2maxclients` or the per-source limit is reached, a new connection
  takes the place of the oldest connection that has not authorized (of the
  same source for the per-source limit). Authorized miners are never closed
  for this; if only they remain, the new connection is refused. The number of
  connections never exceeds the limits.
- The per-connection serial that prefixes a miner's extranonce is unique among
  connected miners and is reused after a miner disconnects, so the listener
  keeps accepting connections however many it has served.
- Configuration options, RPC fields and the upstream protocol are unchanged.

## GitHub Actions workflow conventions

- Workflows reference actions of other repositories by a full commit hash,
  with a comment that names the version.
- Workflows set their top-level token permissions without write access.
- A lint check enforces both points.
- Build steps, triggers, runners and caches are unchanged.
- There is no release workflow. Releases are built with Guix, and the manifest
  is generated, signed and published manually (see `doc/software-updates.md`).

## tidy CI job without include-what-you-use (2026-12-31)

The `tidy` job must finish within its 240-minute limit on every agent of its
queue. Remove the include-what-you-use step and its installation: it never
fails the job, and it takes 50 to 120 minutes. Keep the clang-tidy checks, the
bitcoin-tidy plugin and the dependency check. See TASK-20261231-0357-01.

## DATUM authorization while the tracking table is full

- While every entry of the authentication tracking table is in cooldown, a
  source without an entry is not in cooldown and can connect.
- The authorization attempts of all sources without an entry share one
  allowance: 64 attempts at once, refilled at 8 per second. An attempt uses
  one unit whatever the credentials are, and is refused when none is left.
- A connection of such a source gets one attempt: if it fails, the connection
  is closed, unless it is already authorized. The miner can connect again.
- Sources in cooldown keep their entries and stay refused. A source gets an
  entry again as soon as one is free.
- Configuration options, RPC fields and the Stratum protocol are unchanged.

## Conservative catch-up end

Catch-up should end only once the node's view of its qualifying peers has
settled, because outbound connections are established one after another.

- A qualifying peer that is connected but has not reported any block we know
  delays the end of catch-up, until it reports one or until 2 minutes
  (`HEADERS_RESPONSE_TIME`) after it was first considered during catch-up
  outside IBD. A peer that is still in its version handshake counts as such a
  peer.
- The conditions for ending catch-up must hold without interruption and for an
  unchanged tip for `-parkcatchupsettle` seconds (default 60) before catch-up
  ends. An interruption or a new tip starts the interval again.
- `-parkcatchupsettle=<seconds>` is a debug option (listed by `-help-debug`).
  Negative values are treated as 0, which disables the interval. Functional
  tests that are not about the interval use 0.
- Both waits run on the node's own clock and only delay the decision.
  Agreement is still established only by what qualifying peers report; block
  timestamps and tip age remain unused.
- A longer catch-up leaves newly connected blocks unprotected for longer, which
  degrades to ordinary most-work selection rather than locking a chain.
- Consensus, P2P messages, RPC fields and disk formats are unchanged.

Add regression tests first (the interval, and a qualifying peer that has not
reported a block).

## Guix release manifest artifacts

Adapt `contrib/official-packages/generate-releases-manifest.py` to Guix names
as published in v1.1.2, retaining legacy `bitcoin-purity-` archive names.
Select Linux binary tarballs, macOS application ZIPs (including `-unsigned.zip`)
and Windows ZIPs (including `-pgpverifiable.zip`). Prefer the final codesigned
ZIP when both variants exist. Exclude installers, macOS CLI tarballs, source,
debug and codesigning archives. Merge equally preferred copies only when their
filenames, byte sizes and SHA256 digests match; reject conflicting artifacts.
Keep version filtering, platform IDs, SHA256, sizes and unsigned schema 1 output.
Add CLI regression tests before implementation. Publishing and workflow
changes are outside this task.
`--artifacts-dir` defaults to `./guix-build-<version>/output` relative to the
current working directory, using `--version` without the leading `v`;
an explicit path overrides it.


## Bitcoin Core October 2026 security backports

Backport Bitcoin Core #36665, #36667 and #36669, adapting to this branch's
socket event names, seconds-based peer clock and existing BlockInfo location.
Only monitor select exceptional conditions for sockets requesting receive.
Disconnect peers whose send buffer remains paused for more than 20 minutes;
record each new pause without refreshing its timer while already paused.
Widen flat-file offsets, block/undo sizes and dependent interfaces to uint64_t,
including file positioning and truncation on Windows. Preserve VARINT disk
encoding, P2P/RPC formats, consensus and configured buffer thresholds.
Add regression tests before implementation. Rebuild/restart is required; no
automatic repair of previously damaged undo files or deployment is included.

## First-use data directory confirmation

Warn before Bitcoin Purity uses an existing, non-empty data directory for the
first time. GUI and CLI policies are independent. This does not change
consensus, P2P, mining, or database compatibility checks.

The GUI wizard confirms on Start. A missing or empty directory continues. A
non-empty directory asks, with Cancel as the default; Enter and Esc cancel.
The official data package warning names `blocks/`, `chainstate/`, and
`bitcoin.conf`. Nothing about this choice is stored. Existing nodes that skip
the wizard are unchanged.

`bitcoind` stores only `{"schema": 1, "status": "created"|"approved"}` under
`purity-cli-datadir` in the network `settings.json`. It stores no absolute
path. `created` is written when the network directory was missing or empty.
`approved` is written only after an explicit `y`. Manual `-daemon` and
`-daemonwait` ask before fork. No TTY, EOF, Enter, and any answer other than
`y` or `Y` stop the process. systemd's `INVOCATION_ID`, a process launchd
itself started, and command-line `-service-mode=1` skip the prompt and must
not write `approved`. launchd detection requires parent pid 1, session id 1,
and an `XPC_SERVICE_NAME` other than `0`. `-daemon`, `nohup`, a missing
terminal, and `ssh` do not qualify. A wrapper script that launchd starts in
front of `bitcoind` still passes `-service-mode=1`.
`bitcoin.conf` cannot enable service mode. `-nosettings` and a settings file
outside the network directory do not reuse or store approval. GUI Reset keeps
the CLI record but does not use it. A missing record on an existing node
prompts once for a manual start and does not stop a recognized service.

## Node configuration defaults

- `fallbackfee`: 0.00001 coin/kvB (1 sat/vB).
- `blockmaxsize`: 3985000 bytes; `blockmaxweight`: 3985000 weight units.
- Mainnet `assumevalid`: block 961631,
  `00000000000000000000807f9dc917442a67910426d79ebb2f8aa2149327ce8a`.
- `minrelaytxfee`: 0.1 sat/vB; `incrementalrelayfee`: 0.01 sat/vB;
  `blockmintxfee`: 0.4 sat/vB.
- `datumdiff`: 262144, including the Qt settings default.

Explicit overrides and the opt-in `corepolicy` profile keep their existing
behavior. Do not alter `minimumchainwork`, fee-estimator buckets, wallet
`mintxfee`, block reservation, or consensus limits.

## Mainnet DNS seed

Keep only `seed.bitcoinpurity.org` in the built-in mainnet DNS seed list.
Remove every other mainnet DNS seed. Other networks' seeds and
explicit peer configuration remain unchanged.

## Mainnet fixed seeds

Mainnet fixed seeds are archive endpoints only. Keep an address only when its
current VERSION advertisement includes `NODE_NETWORK`. Remove every endpoint
that advertises `NODE_NETWORK_LIMITED` without `NODE_NETWORK`.

On 2026-10-29 these previously listed endpoints answered without
`NODE_NETWORK` and were removed:

- `207.244.247.51:8333`
- `node1.bitcoinpurity.org:8333` (`51.79.241.169:8333`, resolved 2026-10-12)
- `76.13.13.187:8333`

On 2026-10-29 these endpoints were also removed because no VERSION message
could be read. Two IPv6 addresses had no route from the checking host, two
ports refused connections from multiple regions, one timed out everywhere, and
`46.7.6.219:8333` accepted TCP but sent no VERSION bytes:

- `[240e:390:6ee0:f370::b40]:8333`
- `[2a02:4780:79:909::1]:8333`
- `36.25.72.251:8333`
- `45.77.139.7:8333`
- `46.7.6.219:8333`
- `57.129.53.78:5890`

The remaining endpoints are:

- `185.184.223.247:8333`
- `node0.bitcoinpurity.org:8333` (`159.195.92.32:8333`, resolved 2026-11-14; port 8334 no longer used)
- `[2a0a:4cc0:120:506:68c5:f1ff:fea6:1e03]:8333`
- `[2403:71c0:2000:1d46::a]:8333`
- `195.154.208.43:8333`
- `[2001:bc8:1200:14:dac4:97ff:fe68:a7e]:8333`

`185.184.223.247:8333` and `159.195.92.32:8333` advertise `NODE_NETWORK`.
The two IPv6 endpoints were added on 2026-10-30.
`195.154.208.43:8333` and `[2001:bc8:1200:14:dac4:97ff:fe68:a7e]:8333` were
added on 2026-11-14. Synchronize that source list
with the compiled mainnet array, retaining the other networks' seed arrays,
DNS seeds and explicit peer configuration.

## Purity Signet hard fork

All documentation maintained for this change must be written in English.

Maintain an English [deployment guide](../docs/purity-signet-deployment.md)
translated from the operator's Chinese deployment instructions. Preserve the
external Chinese original, use public placeholders, and align commands with the
current preparation, signing and first-block freeze implementation. This is a
documentation update only; it does not deploy a network or change consensus.

Latest owner decisions (2026-10-15): select H=T+1 immediately before mining,
where T is the frozen, fully validated original Signet tip. H=318621 is only
an obsolete rehearsal record. Keep ports 38333/38332 and the signet/ directory.
Schema v2 permits preparation only when activation_height, parent_hash, anchor
and activation_hash are all explicitly null. Preparation validates original
history and disables block generation/templates. Schema v1 fixed files remain
supported. Freeze networking, record H-5 anchor evidence and T chainwork, stop,
then restart the same independent datadir with fixed parameters. Recheck cached
post-H indexes and isolate conflicting inactive branches without trusting prior
validity. After the first signed block, pin its hash and disable simulation.
Do not introduce dynamic activation or another chain/mode. Default preparation
policy rejects a parent older than one hour; this is not a consensus rule.
The launch example retains explicitly simulated authorities and endpoints.


- In this client, `-signet` / `-chain=signet` selects the Purity consensus chain.
  Keep `ChainType::SIGNET`, `[signet]` and RPC `chain=signet`; do not add a
  separate chain type, runtime mode or Purity switch. Bitcoin Signet remains
  an external reference/history source, not another mode in this client.
- Inherit official Bitcoin Signet blocks and UTXOs through H-1, switch from
  the original challenge to a fixed bare 2-of-3 challenge at H, permanently
  activate RDTS at H and use aserti3-1d (600s spacing, 86400s half-life).
- Preserve the official genesis, SHA256d PoW, 234-bit powLimit and original
  magic 0a03cf40. Keep Mainnet consensus parameters, acceptance results and
  original ASERT calculation/224-bit assertion unchanged.
- Verify height-dependent signatures on every acceptance, disk-read, replay,
  reorg and validation path. Only internal unsigned template construction may
  omit an unfinished solution; submissions and proposals cannot select that
  exemption. Context-free block caches must not bypass contextual signatures.
- Limit the RDTS Coinbase exception to the highest-index BIP141 commitment
  with one canonical BIP325 bare 2-of-3 solution, empty solution witness and
  no unrelated bytes, at most 195 bytes. Other outputs retain 34/83-byte limits.
- Use signet/ in the selected base datadir, preserve original-magic historical P2P
  sync, classify expected competing H blocks without discouragement and
  require chain evidence rather than unauthenticated service bits.
- Provide an independent PSBT signing/mining pipeline using GBT bits and
  600-second target scheduling, with real PoW, two independent signers and
  backup/recovery. Do not add replay protection or change address formats.
- Emit timestamped miner status on stderr: remaining wait time, signer requests,
  signature quorum/proposal checks, periodic PoW elapsed time, submission,
  acceptance, stale work and retries. Preserve stdout block JSON and omit RPC
  credentials, PSBTs, signatures and raw block/header payloads. Logging must not
  change scheduling, difficulty, signing rules or consensus validation.
- Allow the standalone miner to configure three distinct signer CLI endpoints
  and automatically use any available pair without a restart or authority change.
  Keep existing two-endpoint configurations supported. Bound signer RPC waits,
  isolate each pair's PSBT, retain immutable-field and signature/proposal checks,
  and never solve or submit without a valid 2-of-3 quorum. Report failures and
  selected pairs without credentials or signing payloads. Add regressions before
  implementation; do not commit, push or create a PR for this change.
- H, H-1 hash, H-5 anchor tuple, public keys/order, first block hash, ports and
  seeds must be frozen from real evidence before public operation. The owner
  requested a Signet-only chain-parameter JSON file with simulated initial
  values; label them explicitly and never treat them as official. Mainnet
  must not read the file; missing or malformed Signet configuration fails closed.
- Implement test-first in stages S0-S7 and satisfy AT-01 through AT-17 in
  docs/requirements/purity-signet-requirements.md. Deployment, key generation
  and consensus parameter freezing need real owner-provided inputs.

## Unsigned mainnet package manifest generator

- Add a local script that generates unsigned `official-packages-mainnet.json`
  from one node-data ZIP, without private-key parameters or signing steps.
- Read package identity, snapshot height/hash and prune target from
  `bitcoinpurity-package.json` at the detected data root; support a shared
  enclosing directory around `blocks/` and `chainstate/`, and reject ambiguous
  roots. Require explicit values when metadata is absent.
  Reject conflicting overrides, invalid metadata and unusable archive layouts.
- Stream the ZIP SHA256, use its byte size and sum uncompressed member sizes.
  Require an official HTTPS download URI. Output has no `signature` field and
  generation requires only Python's standard library, not OpenSSL.
- Do not extract or modify the ZIP, overwrite existing outputs, expose private
  keys, upload files, or change client validation. Document and test the CLI.

## Default maximum tip age

Default `maxtipage` to 604800 seconds (7 days), replacing 86400 seconds.
Users need not set the option to obtain this tolerance. Explicit configuration
and command-line overrides retain their existing behavior.
The minimum-chain-work regression must explicitly keep its final node in IBD,
independently of the default tip-age tolerance.

## Standalone wallet transaction-removal correction

Backport only Bitcoin Core PR #34358's functional fix and regression scenario.
Removing a wallet transaction must erase only its own input spend associations,
preserving surviving conflicting transactions, including multiple inputs.
Keep the existing uint256 interfaces, TxSpends container, wallet locks and
database-commit callback. Preserve wallet formats, RPC behavior, consensus and
mempool policy; no migration, rescan or reindex is required. Test replacement,
confirmation, reload, non-conflicting removal and failed deletion. Existing
inconsistent runtime state is not automatically repaired.

## Goal

Embed the solo-mining and Stratum V1 functionality of DATUM Gateway in
`bitcoinpurityd`, so an external SHA256d miner, including common ASICs, can mine
through the Purity node without a separate `datum_gateway` process.

DATUM Gateway commit
`dbc3b143589842feb606a409b40cd70f67117b45` is the behavioral and source
provenance baseline. Do not silently update it.

## Scope

- Vendor only the upstream-derived C sources needed for non-pooled Stratum V1,
  GBT processing, coinbase construction, share validation, and block submit.
- Keep those sources compiled as C and expose a stable C ABI to a thin Purity
  C++ lifecycle/configuration bridge.
- Keep Stage 1 communication with the node on localhost JSON-RPC using
  `getblocktemplate` and `submitblock`.
- Add `BUILD_DATUM`, default `ON`; `-DBUILD_DATUM=OFF` must remove all DATUM
  sources and DATUM-only dependency requirements.
- Add runtime `datum`, default `0`; disabled startup must not listen, create
  DATUM threads, or require DATUM runtime settings.
- Support `mining.subscribe`, `mining.authorize`, `mining.configure`, and
  `mining.submit`, plus `mining.set_difficulty` and `mining.notify`.
- Preserve extranonce, version rolling/ASICBoost, share-target, network-target,
  coinbase, Merkle, nonce, endian, and block-construction behavior from the
  baseline.
- Support Linux, macOS arm64, and Windows x64 default builds.

## Qt Settings contract

- When `BUILD_DATUM=ON`, Bitcoin-Qt must retain every upstream/master Settings
  tab and option, and add one `DATUM` tab; `BUILD_DATUM=OFF` must not show that
  tab.
- The DATUM tab exposes the runtime gate, Stratum bind/port, dedicated UPnP
  mapping, and authentication, client limits, fixed payout address, share
  difficulty, coinbase tag, and the optional loopback RPC endpoint and
  credentials.
- Saving DATUM settings writes to the read/write config file, keeps sensitive
  credentials out of `settings.json`, and marks the node for restart for all
  settings except the share-difficulty, payout-address, and Coinbase-tag hot
  updates. Those three fields must update a running subsystem immediately.
  Existing configuration-file and command-line precedence remains
  authoritative.

## Qt main window and DATUM mining dashboard

- In wallet mode, Bitcoin-Qt uses a fixed left navigation rail. The navigation
  order is Overview, Send, Receive, Transactions, Address Book, and Mining.
  Pairing remains available from the Window menu.
- When Mining is selected, the main window follows the reference three-region
  composition: navigation rail, a compact current-wallet overview column, and
  the Mining dashboard. Other navigation entries continue to use the normal
  full-width wallet page.
- Address Book is an embedded wallet page with Sending and Receiving tabs. The
  existing standalone sending and receiving address windows remain available.
- Mining is compiled only with `BUILD_DATUM=ON`. Its dashboard shows only
  values derived from `DatumStatusSnapshot`: runtime state, estimated miner
  hashrate, current height, probability of the estimated miner hashrate finding
  one block, session share results, and block-candidate results.
- The dashboard derives aggregate miner hashrate from the change in cumulative
  accepted share difficulty over actual elapsed time. It samples once per
  minute while visible, uses up to five minutes of checkpoints, and requires at
  least one complete minute plus accepted work before publishing an estimate.
- The probability uses the GUI-derived miner hashrate and the estimated network
  hashrate implied by current difficulty and a 600-second target interval.
  Missing, zero, stopped, stale-session, or incomplete inputs render as
  unavailable rather than fabricated success or precision.
- The hashrate graph retains at most 24 hours in memory, preserves gaps between
  hidden periods and DATUM sessions, and does not persist samples across a GUI
  restart. Overview, miner, job, and diagnostic details remain available.
- Mining status is presented only in the Bitcoin-Qt main window. There is no
  standalone DATUM status window or Window-menu DATUM entry.
- The visible Mining page refreshes once per second and stops polling while
  hidden. It shows runtime/listener/authentication and actual port-mapping
  state, active and configured payout addresses and Coinbase tags, mining
  totals, the current template/job, connected worker details, and block-submit/
  last-error diagnostics. Hot configuration changes converge without restart.
- Worker names, remote IP addresses, and miner user agents are local-GUI-only.
  They must never be returned by `getdatuminfo`.
- Session share and block counters reset when DATUM starts, persist when a
  miner disconnects, and are not persisted across DATUM or node restarts.
- Session accepted difficulty follows the same lifecycle, is transported only
  through the internal DATUM status snapshot, and is not added to
  `getdatuminfo`.
- The Mining summary shows Best Share as the highest achieved difficulty among
  accepted shares in the current DATUM session. It resets on DATUM startup,
  survives miner disconnects, and remains internal to the Qt status snapshot.
- The dashboard contains no configuration, start/stop, or difficulty controls;
  those remain in Settings and the existing RPC surface.

## Runtime contract

When `datum=1`, support these settings:

| Setting | Default | Contract |
| --- | --- | --- |
| `datumlisten` | `127.0.0.1` | Public binding requires explicit operator action. |
| `datumport` | `23334` | Valid TCP port only. |
| `datumupnp` | `0` | Explicitly maps only the DATUM TCP port through UPnP, with PCP/NAT-PMP fallback, and requires UPnP build support, `datumauth=1`, and a non-loopback IPv4 listen address. |
| `datumauth` | `0` | Missing Stratum credentials are fatal only when authentication is enabled. When disabled, only loopback, private and link-local source addresses may connect. |
| `datumuser` | empty | Exact user or `user.worker` is accepted. |
| `datumpassword` | empty | Must match; never logged. |
| `datummaxclients` | `32` | Strict global connection bound. |
| `datummaxperip` | `4` | Strict per-IP connection bound. |
| `datumaddress` | empty | Required valid Purity payout address whose output script is accepted by RDTS coinbase rules. |
| `datumdiff` | `262144` | Positive fixed initial/share difficulty; never changes consensus target. |
| `datumcoinbasetag` | `Bitcoin Purity` | Optional operator-controlled coinbase tag. |
| `datumrpcuser` | empty | Explicit localhost RPC credential, with safe `rpcuser` fallback. |
| `datumrpcpassword` | empty | Explicit localhost RPC credential, with safe `rpcpassword` fallback. |
| `datumrpcurl` | current network loopback RPC URL | Optional advanced override. |

The implementation must not derive the payout address from a Stratum username.
It must not reverse `rpcauth` or hard-code an RPC password.

The `setdatumdiff` RPC and the Qt DATUM share-difficulty field must hot-reload
the fixed Stratum share difficulty while DATUM is running. The Qt payout address
and Coinbase tag fields must also hot-reload the running coinbase template.
These values are persisted as `datumdiff`, `datumaddress`, and
`datumcoinbasetag`; when DATUM is not running they take effect on its next
start. Share difficulty must be an integer from 1 through 2147483647, must not
alter the network consensus target, and must cause every currently authorized
miner to receive a new `mining.set_difficulty` followed by a clean
`mining.notify`. Payout and Coinbase changes send a clean `mining.notify`.
Invalid values and calls while DATUM is stopped fail without changing the
active difficulty.
Restart behavior continues to use `-datumdiff` from the normal configuration
precedence chain.

## Security acceptance criteria

- When `datumauth=1`, unauthenticated clients receive no usable mining job and
  submit is rejected before expensive share validation or template work.
- UPnP mapping is opt-in through `datumupnp=1`; it never implicitly enables
  Stratum authentication, and startup fails unless `datumauth=1` is set. Public
  deployments should use a strong unique password.
- When `datumauth=0`, Stratum connections are accepted only from loopback,
  private (IPv4 RFC 1918, IPv6 `fc00::/7`) and link-local source addresses,
  including IPv4-mapped IPv6 forms, whatever `datumlisten` is.
- Authentication must complete within 10 seconds by default.
- A Stratum JSON line is bounded to 16 KiB.
- Failed authentication is tracked per IPv4 address and per IPv6 /64 and
  causes disconnect/cooldown. The tracking table holds 1024 sources and never
  evicts a source in active cooldown. "DATUM authorization while the tracking
  table is full" below covers sources without an entry.
- Share submissions are rate-limited per client/IP without penalizing normal
  ASIC operation.
- Threads, queues, input/output buffers, clients, per-IP clients, and share
  history are bounded.
- Credentials and other secrets never appear in logs or status RPC output.
- The configured payout address is validated with Purity address decoding.
  Startup and hot reload reject destinations of an unknown witness version and
  output scripts longer than the RDTS limit (34 bytes), so a coinbase is never
  built that Purity consensus rejects or that pays an anyone-can-spend output.

## Lifecycle acceptance criteria

- Start only after chainstate permits GBT and the RPC server has left warmup.
- Configuration errors fail node startup clearly; operational failures are
  explicit and never silently disable the subsystem.
- Purity tip updates call an in-process refresh API instead of signaling the
  process; periodic refresh remains as fallback.
- Shutdown stops accepts and clients, wakes workers, joins every DATUM thread,
  and completes before RPC/HTTP teardown.

## Verification

- Build succeeds with `BUILD_DATUM=ON` and `BUILD_DATUM=OFF`.
- Default disabled startup has no port 23334 listener and no DATUM threads.
- Configuration tests cover invalid port/difficulty/limits and missing payout,
  Stratum credentials, and RPC credentials.
- Protocol/auth tests cover subscribe, configure, correct/wrong credentials,
  worker suffixes, pre-auth submit, job gating, and share submission.
- Robustness tests cover oversized/invalid JSON, auth flooding, invalid-submit
  flooding, and disconnect mid-message.
- Integration validation covers enabled startup, external-miner job delivery,
  real hashing, accepted and rejected shares, block-candidate submit, and clean
  shutdown. A physical ASIC is not required for release acceptance; an external
  SHA256d GPU miner using the production Stratum path is sufficient.

## Non-goals

- DATUM Prime, OCEAN pooled mining, accounting, payouts, Web dashboard/public
  management API, vardiff, or a public coordinator in the DATUM backend. SV2 is
  provided by the separate pooled backend specified above. The main-window
  Qt Mining page and non-secret aggregate status RPC are explicitly in scope.
- Direct access to `CBlockTemplate`, `ChainstateManager`, or consensus internals.
- Changes to ASERT, difficulty adjustment, validation, chain selection,
  subsidy, P2P, mempool policy, address consensus, or any other consensus rule.
- Rewriting DATUM C as C++ or broad logger/network/mining refactors.

## Purity P2P discovery service

- Advertise experimental `NODE_PURITY_ASERT = (1ULL << 25)` in local
  VERSION and normal addr/addrv2 service records; RPC names it `PURITY_ASERT`.
- The bit is an unauthenticated discovery hint. The existing block hash at
  height 961637 remains authoritative and must also reject a conflicting
  chain advertised by a bit-25 peer.
- Issue #32: log a received activation-block hash mismatch at DEBUG in the
  validation category, including height and both hashes. Preserve the rejection
  reason and peer handling. A conflicting activation block already stored in
  the local block index must still produce an ERROR and prevent startup.
- Automatic outbound selection prefers known bit-25 tried-table records (see
  verified-only preference) for the first 20 attempts. If there are no matching records, use normal
  selection immediately; after 20 ineligible draws, return to normal selection.
  Existing network diversity, services, recent-attempt and port checks apply.
- Missing bit 25 never independently causes rejection or punishment. Manual
  connections, anchors, feelers and bootstrap retain their existing behavior.
- Keep existing NODE_REDUCED_DATA/stale-peer rules. This service does not make
  all Core peers eligible after the shared pre-activation prefix is synced.
- Keep network magic, message/storage layouts, consensus, transaction relay
  and mempool policy unchanged.
- Test service naming/value, local VERSION/address advertisement, V1/V2 and
  AddrMan persistence, deterministic preference/fallback, legacy handshakes
  and advertised-bit activation-hash mismatches.

## Headers presync ASERT difficulty check

- Headers presync and redownload must not accept arbitrary `nBits` at or after
  Purity activation. On networks with ASERT retargeting (mainnet, Purity
  Signet), each header from the activation height must carry the exact ASERT
  `nBits` computed from the anchor and its previous header, with the activation
  block allowed to be harder, matching full header validation.
- The anchor `nBits` and anchor-parent time come from the local block index
  when the sync starts at or above the anchor height, otherwise from the
  headers received in the same phase.
- On those networks, presync and redownload abort on a header whose time is
  more than `MAX_FUTURE_BLOCK_TIME` (2 hours) ahead of the local clock, so
  future timestamps cannot lower the ASERT difficulty.
- Pre-activation headers keep the inherited transition bound. Networks with
  minimum-difficulty blocks or no retargeting (testnet, regtest) are unchanged.
- No consensus, P2P message or disk-format change. Unit tests are written
  first and fail on the current sources.

## Validation and signed-manifest corrections

- Active-chain manual parking/rewind is deferred. Retain the
  existing RPC rejection and test that it leaves chain state unchanged.
  Run park-first state-order tests on inactive branches; retain validity,
  descendant, restart and automatic deep-reorg coverage. No production change.
- Deep-reorg parking is determined in `AcceptBlock`, after contextual checks
  and before `ReceivedBlockTransactions` can propagate candidates. Use the
  active tip and fork point; park the first competing block when rewind exceeds
  `parkreorgdepth` (default 3), independently of delivery order and `pblock`.
  Persist the root status, exclude parked descendants, and retain the additive
  `getchaintips.parked` boolean. `unparkblock` restores normal activation without
  a special `ActivateBestChain` approval mode. Parking remains local policy;
  no automatic unparking or consensus changes. Cover boundaries, out-of-order
  receipt/import, restart, index rebuild and disabled policy. RDTS and manifests
  are unchanged by this parking architecture follow-up.
- Permanent RDTS uses a fixed UTXO grandfather boundary (mainnet 961637),
  distinct from temporary BIP9. The user selected mainnet correction activation
  at 961637, so blocks from Purity activation use the fixed boundary. Retain
  historical pre-activation and other-network behavior. The reported scan to
  tip 967297 is candidate-screening evidence, not complete historical consensus
  revalidation. Add mainnet parameter/helper regression coverage.
- Reject duplicate keys recursively before signed-manifest verification or use.
  Restrict GitHub update artifacts to saltduck/bitcoinpurity releases and check
  redirects. Preserve package URI policy, signatures, size/SHA256 verification
  and manual installation.
- Add failing regression tests first, then narrow fixes, unit/functional
  verification and consensus/security documentation. Replay protection is
  out of scope.

## CoinStatsIndex cumulative amount overflow backport

- Selectively backport Bitcoin Core PR #30469 (merge
  `1861030bea7f55d08173c34d6fa11a16e6eff454`) onto Purity master.
- Track cumulative spent prevouts, non-coinbase outputs and coinbase outputs
  with `arith_uint256`; use wide intermediate reward arithmetic and upstream
  DBVal serialization, deriving unspendable totals from their constituents.
- Use `indexes/coinstatsindex/db/`; warn about but never modify or deserialize
  legacy `indexes/coinstats/`. Preserve downgrade data. Rebuild only the new
  optional index using existing infrastructure and available historical blocks.
- Keep `-coinstatsindex=0` as the default. Disabled startup must not construct
  the index, inspect legacy data, create directories or start background sync.
  Full and pruned nodes with the index disabled need no migration or reindex.
- Preserve BaseIndex, current Chain/undo/BIP30 APIs, Purity consensus, validation,
  parking, earlier backports and non-indexed UTXO scans. Do not import #32694.
- Preserve ordinary gettxoutsetinfo field names and numeric amounts. Reject
  per-block flow differences exceeding CAmount rather than silently truncate.
- Cover disabled/pruned startup, genuine >INT64_MAX cumulative values, DB
  round trips/reload, reward identities, RPC parity, reorg/re-append/restart,
  legacy coexistence and post-activation permitted unspendable scripts.
- Document that a new index cannot rebuild from missing pruned history; never
  automatically download history, delete old data, migrate in place or force a
  global reindex. Do not commit or modify production data.

## UTXO statistics race fix and follow-up (Core #34451 / #34908)

- Backport the exact merged #34451 correctness fix before #34908 refactoring,
  as two independently built, tested and reviewable commits.
- Current-tip gettxoutsetinfo must not capture an early block index. Historical
  requests retain argument validation and the guarded index-sync height check.
  Indexed block_info obtains its predecessor from the returned stats.hashBlock.
- Create one cursor and resolve its best-block index under cs_main; release the
  acquired lock before scanning. The internal template ultimately constructs
  and returns optional<CCoinsStats>; retain the public signature, all three hash
  modes, record ordering, finalization, disk-size and interruption/error behavior.
- Preserve #30469 wide counters, bounded RPC conversion, index serialization,
  locations and legacy rules. Disabled/full/pruned scans require no index,
  synchronization, reindex, chainstate rebuild or migration.
- Preserve AssumeUTXO snapshot hashes and recursive cs_main callers. Do not
  change consensus, validation, ASERT, RDTS, parking, wallets, P2P or import #34521.
- Add deterministic cursor-snapshot regressions and concurrent functional scans;
  run hash, index/history/reorg/pruning and AssumeUTXO compatibility tests.

### Embedded SV2 pre-release correctness review (2026-11-01)

- Keep PR #44 draft; no merge or production deployment until F1–F4 and the
  independent CKPool/native Windows acceptance gates are satisfied.
- Interpret SetupConnection success flags per protocol, preserve valid jobs on
  same-parent refreshes, attempt local/Mining/JDS solution paths independently,
  and count every parsed local share rejection exactly once.
- Do not modify dependency sources or weaken existing test assertions. Record
  fixture tests, independent implementation tests and production results separately.

### Core v32.1 IPC alignment (2026-11-02)

- Replace the inherited Purity IPC wire contract with Bitcoin Core v32.1's
  Init, Mining, BlockTemplate, Rpc, Echo and common schemas and semantics.
- This intentionally breaks older Purity/Knots IPC clients. Do not add a second
  compatibility socket or preserve conflicting ordinals under the same schema ID.
- Preserve Purity consensus, transaction selection and embedded SV2 operation.
  Core-compatible calls must execute Purity validation, never BTC consensus.
- CKPool must update its own bindings/calls to v32.1, including submitSolution @10
  and reason/debug results. Do not modify CKPool, SRI or libmultiprocess sources.
- Keep PR #44 draft. Native Windows and independent real-pool acceptance remain
  required; F3/F4 acceptance gaps in TASK-037 remain separately tracked.

### Generic SV2 interoperability corrections (2026-11-02)

- Implement TASK-039 through TASK-046 as separate commits, with failing tests
  before each correction. Retain existing F1-F4 and Core v32.1 IPC behavior.
- Separate production/test Cargo outputs; expose bounded, sanitized stage/error
  diagnostics through the shared RPC/Qt snapshot; retain failures until recovery.
- Reset reconnect backoff after a session has ever obtained confirmed custom work.
- Build BIP34 + optional pool/miner pushes + negotiated extranonce data push.
  Tags default empty; UTF-8 encoded tags including push bytes total at most 59.
  Validate actual scriptSig <=100 bytes. Preserve witness, payouts and templates.
- Add sv2pooltag/sv2minertag to CLI/configuration/Qt, effective after restart.
- Unavailable subscribe receives error 20, flushed before close. Preserve client
  limits, deadlines and disconnect of subscribed miners when work disappears.
- Retain generic empty-tag and 12/16/32-byte cases. Do not implement fixed PUSH12
  or a named-pool mode. Independent pool/native Windows acceptance remains open.

External pool operators' own source, configuration, patches, scripts, binaries
and raw logs must stay outside this repository; retain only generic changes
and project-owned acceptance conclusions.

### Periodic SV2 job refresh (2026-11-03)

`sv2jobinterval` is available through CLI, configuration files and Qt. It defaults
to 30 seconds and accepts integer seconds from 30 through 60 inclusive; invalid
values fail startup when SV2 is enabled. Changes require restart and retain
normal command-line/configuration precedence. Ordinary mempool changes are
coalesced until the next refresh deadline, without postponing that deadline.
Even an unchanged mempool gets periodic fresh work. New chain tips/reorgs and
invalid work are handled immediately; upstream target changes retain their
existing immediate job installation and per-job difficulty rules. Work is only
published after a valid Custom Job acknowledgement. Same-parent refreshes retain
valid past work and use clean_jobs=false; parent changes invalidate old work.
The monotonic template refresh interval is not a hard delivery guarantee during
upstream latency or failure. No miner-model detection or pool-specific behavior
is introduced. See TASK-047 for regression evidence.

## Cap'n Proto 1.6.1 (Core #37217, 2026-12-21)

Raise the pinned Cap'n Proto release from 1.5.0 to 1.6.1, following
[Bitcoin Core #37217](https://github.com/bitcoin/bitcoin/pull/37217). Update the
native compiler tools and the target runtime library together. Remove a local
patch only after confirming that 1.6.1 contains an equivalent fix. The
libmultiprocess pin and the IPC wire contract are unchanged. Verify the macOS
ARM64, Linux x86-64, Linux ARM64 and Windows builds that use the dependency, and
the IPC mining, RPC, shutdown and concurrent-disconnect tests. See TASK-20261221-2344-01.
