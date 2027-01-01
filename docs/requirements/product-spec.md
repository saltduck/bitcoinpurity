# Bitcoin Purity Product Specification

## Post-quantum signatures, version 4: shared authorization (regtest prototype)

Specified in
[doc/purity-pqc-v4-shared-authorization.md](../../doc/purity-pqc-v4-shared-authorization.md)
and implemented as a regtest prototype on top of version 3, which is described
in the next section and unchanged for every transaction that does not use it.

From a second height H4, at or above the version 3 height, a transaction whose
inputs all spend the exact 34-byte single-signature script may share
authorization among inputs with the same script. The first input of each
script carries the 1952-byte public key and the 3310-byte signature element;
every other input of that script carries the script alone. The signature is
ML-DSA-65 over the BIP143 `SIGHASH_ALL` digest of that first input with the
context `"P2WSH/ML-DSA-65/group/v1" || U || LE32(index)`, where U is the
SHA-256 of all spent outputs. A transaction with such a script-only input must
satisfy these rules completely; there is no fallback to version 3. Every other
transaction, including the dual-path and multisignature scripts, follows
version 3.

A transaction of N inputs over G scripts weighs 386 + 200N + 5268G weight
units with two outputs: 25,654 for 100 inputs of one script instead of
547,186. Inputs with different scripts gain nothing. The change is a hard
fork with no activation height on any public network, adds no replay
protection and leaves block weight, the witness discount and signature
operation counting as they are. Regtest activates it with
`-testactivationheight=pqcshared@<height>`, which needs `pqc@<height>` at or
below it. The mempool applies the rules of the next block and drops shared
transactions and their descendants after a reorganization below the height.

Wallets are expected to keep giving out dual-path addresses for receiving
and to create post-quantum-only outputs only from transactions shown to be
impossible on a chain without these rules. No wallet support exists.

## Post-quantum witness storage (regtest prototype)

Specified in
[doc/purity-pqc-witness-storage.md](../../doc/purity-pqc-witness-storage.md)
and implemented as a regtest prototype with
`-pqwitnessstorage=off|split|prune` and `-pqwitnesskeep=<n>`.

A local storage mode with three settings: original files, split, and split
with deletion. For a fully validated block buried at least 2016 blocks by
default, the node moves the bodies of the ML-DSA-65 public keys and signatures
that validation verified into a separate file and may later delete that file.
Headers, transactions without witness, scripts, ordinary witness elements,
length prefixes, hash type bytes and the original wtxids stay. Only the
single-signature script, the ML-DSA branch of the dual-path script and the
multisignature script are recognized; anything else is kept whole. Deleting
one pair saves about 5227 bytes.

A node that has deleted bodies cannot return those blocks or transactions in
full and reports the data as unavailable; it does not announce full history,
cannot be combined with `-prune` or `-txindex`, and needs a complete archive
source for deep reorganizations, reindexing and initial download by others.
It will not disconnect a block with deleted bodies: a competing chain that
would need it waits until the complete block is supplied, which restores it.
A restored block is not deleted again, and a block whose stored records are
damaged is repaired the same way. When every block is restored the datadir is
an ordinary complete one again.
`getpqstorageinfo` reports the state and the blocks waited for,
`getpqblockview` shows what is kept of a block, and `exportpqstorage` rebuilds
the original block files when nothing is missing. The mode changes no
consensus rule and no network message, and does not reduce what a node first
downloads.

## Post-quantum signatures (regtest prototype)

Consensus rules are specified in
[doc/purity-pqc-consensus.md](../../doc/purity-pqc-consensus.md); see also the
[architecture](../architecture/pqc-signatures.md) and the
[policy and test contract](../api/pqc-signatures.md).

From `nPQCActivationHeight`, an input spending a native P2WSH output may
authorize with ML-DSA-65. `OP_CHECKSIG` and `OP_CHECKSIGVERIFY` verify
ML-DSA-65 when the top operand is a 32-byte SHA-256 hash pushed immediately
before the opcode in the witnessScript; the 1952-byte public key and the
3310-byte signature element (3309-byte signature plus one of the six existing
hash type bytes) come from the witness, the key must hash to that value, and
the message is the BIP143 digest with the pure FIPS 204 interface and an empty
context. A failed check fails the script.

An input may carry k public keys and k signatures beyond the normal element
limit. It must then execute exactly k such checks, with distinct hashes and
distinct signatures, and its `OP_IF` arguments must be minimal. Every
oversized element is therefore used by one successful verification and bound
to a hash the output committed to. All other scripts, `OP_CHECKMULTISIG`,
sigop counting, block weight, addresses, transaction serialization and the
signature hash are unchanged. There is no replay protection.

On top of these rules wallets are expected to use three scripts, none of them
a consensus template: a 34-byte single-signature script, a 62-byte dual-path
migration script, and an M-of-N script that counts signers on the altstack and
reveals only the keys that sign. A 2-of-3 input is about 2707 vB and a 3-of-5
input about 4045 vB; the opcode limit allows up to 33 keys and wallets use at
most 20. Wallets should give out dual-path addresses for receiving payments,
so that coins received on a chain without these rules can be spent there.

The height is unset on mainnet, testnet and signet, so nothing changes there.
Regtest activates with `-testactivationheight=pqc@<height>`. The mempool
applies the rules of the next block and drops ML-DSA-65 spends after a
reorganization below the activation height. Relay policy deducts the
serialized pairs from the witness size limit and exempts them from the witness
element limit.

Wallet support, public-network activation, threshold signing and an ECDSA
sunset are not part of this change.

## Purity Signet chain check of limited peers

- On Purity Signet a peer is verified once it has supplied a block at or above
  the activation height that this node has fully validated. Service bits verify
  nothing.
- When the headers of a peer reach the activation height, the node asks that
  peer once for such a block: the block at the activation height.
- A limited peer announces `NODE_NETWORK_LIMITED` without `NODE_NETWORK`, has to
  keep only its last 288 blocks and disconnects a peer that asks for a block
  more than 290 below its tip. The node asks it for the most recent block of
  its chain that the node itself has validated, if that block is less than 286
  below the last header the peer sent, the range the block download uses for
  such a peer. It does not ask after a full headers message, which more
  headers can follow. If it cannot ask, it does so after a later headers
  message of that peer.
- The block that verifies a peer is checked in the same way whatever its
  height, and a peer that is not verified is treated as before, limited or not:
  as an outbound peer it is not protected from eviction, and an automatic
  outbound connection to it ends after 20 minutes.
- No option, RPC, message or service bit is added. See the
  [architecture](../architecture/purity-signet.md#chain-check-of-peers), the
  [contract](../api/purity-signet.md#chain-check-of-peers) and
  [TASK-20261226-0110-01](../tasks/TASK-20261226-0110-01.md).

## Block requests to limited peers

- A limited peer announces `NODE_NETWORK_LIMITED` without `NODE_NETWORK`. It
  has to keep its last 288 blocks and disconnects a peer that asks for a block
  more than 290 below its tip.
- The block download never asks a limited peer for a block 286 or more below
  the best block it knows that peer to have. This holds for the regular
  download and for the fetch that follows a headers message.
- Blocks within that range are requested from a limited peer as before. Older
  blocks come from peers that announce `NODE_NETWORK`.
- Not restricted: `getblockfrompeer`, which is the operator's own request. The
  one request by which a node on Purity Signet checks the chain of a peer has
  its own rule for limited peers, see
  [Purity Signet chain check of limited peers](#purity-signet-chain-check-of-limited-peers).
- See the [architecture](../architecture/limited-peer-block-requests.md) and
  the [compatibility contract](../api/limited-peer-block-requests.md).

## HTTP request completion deadline

A client of the RPC and REST server has `-rpcservertimeout` seconds (default
30) to send a complete request, counted from the first bytes of that request.
The node closes the connection of a client that is still sending the request
when that time has passed, however regularly its bytes arrive, and does not
handle a request that is completed later. Once a request is complete in time,
the time the node takes to answer it is not limited, and the next request on
the same connection gets a new deadline. Idle connections are closed after the
same time, as before. With `-rpcservertimeout=0` neither limit applies. This
follows Bitcoin Core [#36204](https://github.com/bitcoin/bitcoin/pull/36204).
See the
[architecture](../architecture/http-request-deadline.md), the
[compatibility contract](../api/http-request-deadline.md) and
[TASK-20261222-0010-01](../tasks/TASK-20261222-0010-01.md).

## IPC message contents in debug.log

With `-debug=ipc`, `debug.log` names the type of each IPC call. No log level
writes the contents of IPC requests or responses, which can include wallet
passphrases and private keys passed to `Rpc.executeRpc`. See
[TASK-20261221-2329-01](../tasks/TASK-20261221-2329-01.md) and the
[compatibility contract](../api/core-security-backports.md#ipc-message-contents-in-debuglog-core-37036).

## Transaction deserialization limits (Core #36906)

Transactions with more than 24,390 inputs or 111,111 outputs, which can never
fit in a block, fail deserialization everywhere before their inputs or outputs
are read. `tx`, `block`, `cmpctblock` and `blocktxn` messages containing a
transaction without inputs or without outputs also fail deserialization, and
are ignored like other malformed messages. RPC can still decode transactions
without inputs or outputs, for example for funding. Consensus is unchanged.
See [TASK-20261221-2330-01](../tasks/TASK-20261221-2330-01.md), the
[architecture](../architecture/core-security-backports.md) and
[compatibility contract](../api/core-security-backports.md).

## Native tests for cross-compiled CI binaries

The CI workflow runs Linux-built macOS arm64 and Windows x86_64 binaries on
their target operating systems. Native test results cover Qt, the core unit
suite, kernel chainstate, secp256k1, UniValue and functional tests. macOS also
exercises multiprocess IPC and previous-release compatibility. See
[TASK-20261217-1150-01](../tasks/TASK-20261217-1150-01.md).

The `tidy` job runs clang-tidy with the bitcoin-tidy plugin and the dependency
check. It does not run include-what-you-use, so that it finishes within its
limit on every agent. See [TASK-20261231-0357-01](../tasks/TASK-20261231-0357-01.md).

## Manual wallet transaction rebroadcast

Call `rebroadcastwallettx` with a transaction ID or select one transaction and
choose **Rebroadcast transaction** in the Qt context menu. Both entry points
attempt to relay the selected wallet's unconfirmed incoming or outgoing
transaction. The wallet must have broadcasting enabled and the transaction
must be eligible for mempool submission. A `null` RPC result means the node
attempted to relay a transaction it accepted into the mempool or already had
in the mempool. The relay attempt may queue zero announcements if no
connected peers can receive them or all such peers already know the transaction.
Rebroadcast may reveal to peers that the node is involved in the transaction.
See the [RPC contract](../api/wallet-transaction-rebroadcast.md) and
[TASK-20261217-0043-01](../tasks/TASK-20261217-0043-01.md).

## Default RPC binding without IPv6

With default RPC settings (`-rpcbind` and `-rpcallowip` not both given) the
node binds `::1` and `127.0.0.1`. A default endpoint whose address family the
host does not support, such as `::1` on a kernel without IPv6, is skipped and
logged as ignored, like a default endpoint whose address is unavailable, and
the node starts on the remaining endpoint. Hosts with IPv6 loopback bind both.
An explicitly configured `-rpcbind` endpoint that cannot be bound fails
startup. See [TASK-20261116-0125-01](../tasks/TASK-20261116-0125-01.md).

## Catch-up-aware deep-reorg parking

- A block is protected (`BLOCK_PARK_PROTECTED`, persisted) when connected to
  the active chain outside catch-up, and unprotected when connected during
  catch-up. Missing flags mean unprotected (ordinary most-work selection).
- Catch-up begins at every start and ends once per run: not in IBD, at least
  `-parkcatchuppeers` (default 3, minimum 1) qualifying peers (automatic
  full-relay, block-relay-only and manual outbound, excluding demoted
  stale-consensus peers) report our tip as best known, and none reports a
  non-failed, non-parked block with more work. Block timestamps and tip age
  are not used. Two conditions delay the end until the node's view of its
  peers has settled: a connected qualifying peer that has not
  reported a block yet is waited for (up to 2 minutes, including during its
  handshake), and all of the above must hold for an unchanged tip for
  `-parkcatchupsettle` seconds (debug option, default 60).
  Outside IBD the node requests headers (rate-limited to every 5 seconds) from
  qualifying peers that have not reported its tip while in catch-up, except
  peers whose chain-sync eviction timer is running.
- A competing chain is parked when the protected active blocks above the fork
  exceed `parkreorgdepth` (default 3). No automatic unparking; manual RPCs,
  persisted flags and `getchaintips.parked` are unchanged.
- A node warning (RPC warnings, GUI, `-alertnotify`) is present while a parked
  branch has more work than the active tip; `getblockchaininfo.parkcatchup`
  reports the catch-up state.
- Automatic outbound selection prefers bit-25 records only from the tried
  table (handshake-confirmed services), via the normal bucket walk; gossip-only
  claims are not preferred.

## Guix release manifest artifacts

The release manifest generator accepts Guix `bitcoinpurity-` and legacy
`bitcoin-purity-` names. For each supported platform it selects a Linux binary
tarball, macOS application ZIP or Windows ZIP. macOS `-unsigned.zip` and
Windows `-pgpverifiable.zip` are accepted; final codesigned ZIPs take priority
when present. Source/debug/codesigning archives, installers and macOS CLI
tarballs are excluded. Equally preferred copies with matching filenames, byte
sizes and SHA256 digests are merged; conflicting artifacts fail. Version filtering,
platform IDs and unsigned schema 1 fields retain their existing contract.
The artifact directory defaults to `./guix-build-<version>/output` in the current
working directory, with the leading `v` removed from `--version`;
`--artifacts-dir` can override it.
See [TASK-030](../tasks/TASK-030.md) and the
[CLI contract](../api/official-packages.md#software-release-manifest-generator).

## October 2026 security backports

Apply Core #36665 (receive-only select exception monitoring), #36667
(disconnect after more than 20 minutes of continuous send-buffer pause), and
#36669 (64-bit block/undo offsets and file sizes, including Windows file I/O).
Continuing sends/receives and additional queued messages do not extend an
existing pause. Draining the buffer ends it; a new pause gets a new timer.
Keep consensus, wire/RPC formats, buffer configuration and VARINT disk encoding.
See [TASK-029](../tasks/TASK-029.md), the
[architecture](../architecture/core-security-backports.md) and
[compatibility contract](../api/core-security-backports.md).

## First-use data directory confirmation

`bitcoin-qt` asks before its startup wizard uses an existing non-empty data
directory. Cancel is the default, and the choice is not stored. Nodes that
skip the wizard start as before.

`bitcoind` keeps a separate record in the network `settings.json`:

```json
{"purity-cli-datadir": {"schema": 1, "status": "created"}}
```

`created` means the directory was missing or empty. `approved` means the
operator answered `y` for a non-empty directory. A manual start, including
`-daemon` and `-daemonwait`, asks before forking when that record is missing.
Enter, `n`, EOF, and a missing terminal do not approve. systemd is detected
from `INVOCATION_ID`. launchd is detected when it starts `bitcoind` directly
(parent pid 1, session id 1, and a job label in `XPC_SERVICE_NAME`). `-daemon`,
`nohup`, and `ssh` do not qualify. Other service managers, and a launchd
wrapper script, pass `-service-mode=1` on the command line; the same setting
in `bitcoin.conf` is ignored. Skipping the prompt does not write `approved`.
See [init scripts](../../doc/init.md).

## Node configuration defaults

The wallet fallback fee is 1 sat/vB. Mining templates default to 3985000 bytes
and 3985000 weight units, retaining the existing block reservation. Mainnet
assumevalid is block 961631:
`00000000000000000000807f9dc917442a67910426d79ebb2f8aa2149327ce8a`.
Default relay, incremental replacement and mining fee rates are respectively
0.1, 0.01 and 0.4 sat/vB. The DATUM fixed share difficulty defaults to 262144
in both the daemon and Qt settings. Explicit overrides and the opt-in
`corepolicy` profile retain their existing behavior. See TASK-027.

## Mainnet DNS seed

The only built-in mainnet DNS seed is `seed.bitcoinpurity.org`. Other networks'
DNS seeds and explicit peer configuration retain their existing
behavior. See [TASK-025](../tasks/TASK-025.md).

## Unsigned mainnet package manifest generator

The local `generate-packages-manifest.py` tool generates a single-package
unsigned `official-packages-mainnet.json` from a finished node-data ZIP. It
accepts no private-key argument, performs no signing, and requires only Python's
standard library. Output contains `packages` without a `signature` field. It reads package
identity, snapshot height/hash and prune target from metadata at the detected
data root (ZIP root or a common enclosing directory), or requires
explicit values when absent; conflicting overrides are rejected. SHA256 is
streamed over the ZIP, and compressed/uncompressed byte sizes are calculated.
It requires an official HTTPS download URI and rejects invalid metadata and
unusable or ambiguous archive layouts. It does not extract/modify the ZIP, replace existing
outputs, upload files, expose private keys or change client validation. See
[CLI contract](../api/official-packages.md) and TASK-024.

## Default maximum tip age

The default `maxtipage` is 604800 seconds (7 days). Nodes use this tolerance
without an explicit setting; configuration and command-line overrides remain
available. Other initial block download conditions remain unchanged.
The minimum-chain-work regression uses an explicit one-day tip-age tolerance
to keep its final node in IBD with a two-day clock offset.

## Wallet transaction removal

Backport Bitcoin Core PR #34358 as a standalone correctness fix. Removing a
transaction preserves input spend records belonging to surviving conflicts,
including multi-input replacements. In-memory cleanup remains exclusively in
the successful database-commit callback. Existing uint256 interfaces, wallet
formats, RPC errors, locks, notifications, consensus and mempool policy remain
unchanged. Normal upgrades require no migration, rescan or reindex. Previously
inconsistent runtime state is not automatically repaired. See
[wallet transaction removal](../architecture/wallet-transaction-removal.md).

## Embedded solo mining

Bitcoin Purity includes an optional embedded DATUM Gateway Stage 1 subsystem
that serves external SHA256d miners, including common ASICs, over Stratum V1 and
uses the same node's localhost JSON-RPC `getblocktemplate` and `submitblock`
interfaces.

The compile-time feature `BUILD_DATUM` is enabled by default. Runtime activation
is disabled by default and requires the operator to set `datum=1`, a valid fixed
Purity payout address, authentication credentials, and usable localhost RPC
credentials when authentication is enabled. Authentication is disabled by
default; enabling the compiled feature must not alter consensus behavior or
ordinary node operation while runtime activation is disabled.

The subsystem preserves the mining, share-validation, version-rolling,
extranonce, coinbase, Merkle, endian, nonce, and block-submit behavior of DATUM
Gateway commit `dbc3b143589842feb606a409b40cd70f67117b45`. Upstream-derived
sources remain C and are isolated from Purity C++ by a thin C ABI bridge.

Release acceptance requires a real external SHA256d miner to hash production
Stratum jobs and submit a share through the normal block-validation path. A
physical ASIC is not required; an external GPU miner is an accepted verifier.
This acceptance policy does not remove the product requirement to remain
compatible with common SHA256 ASIC clients.

## Bitcoin-Qt main window and Settings

In wallet mode the main window uses a fixed left navigation rail with Overview,
Send, Receive, Transactions, Address Book, and Mining entries. Pairing moves to
the Window menu. Address Book embeds Sending and Receiving views while the
existing standalone address windows remain available. Mining mode uses the
reference three-region composition: the navigation rail, a compact overview of
the current wallet, and the Mining dashboard. Other navigation entries retain
the normal full-width wallet page.

When `BUILD_DATUM=ON`, Mining opens a read-only dashboard backed by
`DatumStatusSnapshot`. It displays runtime state, estimated miner hashrate,
current height, a difficulty-derived chance per block, session share results,
block-candidate results, and the existing miner/job diagnostics. Aggregate
hashrate is calculated from cumulative accepted share difficulty using actual
elapsed time and a rolling window of up to five minutes. Sampling begins with a
baseline, occurs once per visible minute, keeps at most 24 hours in memory, and
resets when Bitcoin-Qt restarts. Missing or incomplete inputs are shown as
unavailable. `BUILD_DATUM=OFF` builds contain no Mining entry or dashboard.

The Qt Settings dialog preserves the complete upstream/master Settings surface
(including Main, Wallet, Network, Mempool, Spam filtering, Mining, and Display)
and adds a `DATUM` tab when `BUILD_DATUM=ON`. The tab configures the embedded
runtime gate, Stratum listener, dedicated DATUM UPnP mapping, authentication,
bounded client counts, fixed Purity payout address, share difficulty, coinbase
tag, and optional loopback RPC credentials. Changes are written to the
read/write config file, credentials are not written to `settings.json`, and a
restart is required only for configuration changes other than the runtime
share-difficulty, payout-address, and Coinbase-tag updates. The Qt fields use
the same runtime update path while DATUM is running.

Mining status is presented only in the main-window Mining page; the Window menu
does not expose a separate DATUM status window. The page refreshes only while
visible and shows runtime and actual port-mapping state, session share totals,
current job/template data, connected workers, and block-submit diagnostics.
The active runtime payout address and Coinbase tag update immediately after a
hot configuration change. Worker names, IP addresses, and user agents remain
local to the GUI; the status RPC exposes aggregate data only. Session counters
survive miner disconnects but reset on the next DATUM run. The cumulative
accepted-difficulty input, GUI-derived hashrates and chance, and Best Share are
internal-only and do not extend `getdatuminfo`.

`datumupnp=1` is an explicit opt-in that maps only the configured DATUM TCP
port, independently of the node's P2P `upnp` setting. It uses miniupnpc when
an SSDP/IGD service is available and falls back to PCP/NAT-PMP, matching the
node's existing port-mapping behavior. It requires a build with UPnP support
and a non-loopback IPv4 DATUM listen address (or `0.0.0.0`). It does not
enable Stratum authentication, but startup fails unless `datumauth=1` is set;
public deployments should configure a strong unique password.

With `datumauth=0`, Stratum accepts connections only from loopback, private and
link-local source addresses (including IPv4-mapped IPv6 forms), whatever the
listen address. Failed authentication is tracked per IPv4 address and per IPv6
/64 in a 1024-entry table that never evicts a source in active cooldown; while
every entry is in cooldown, sources without an entry share an allowance of
authorization attempts (64 at once, 8 per second), and each of their
unauthorized connections gets one attempt. The
payout address must produce an output script that RDTS accepts in a coinbase
(at most 34 bytes) and must not be an unknown witness version; startup and hot
reload reject other addresses.

While DATUM is running, the `setdatumdiff` RPC or the Qt share-difficulty field
can hot-reload the fixed Stratum share difficulty (1 through 2147483647), and
the Qt payout address and Coinbase tag fields can hot-reload the coinbase
template. The selected values are persisted as `datumdiff`, `datumaddress`, and
`datumcoinbasetag`; authorized miners receive a clean `mining.notify` for the
coinbase changes, while difficulty changes also send `mining.set_difficulty`.
The network consensus target is unchanged. A restart loads the persisted values
when DATUM is not running.

The public protocol, configuration defaults, security controls, lifecycle,
verification criteria, and non-goals are normative in
[`input/requirements.md`](../../input/requirements.md).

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
  catch-up parking section) for the first 20 attempts. If there are none, use normal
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

Low-work headers sync (presync and redownload) validates post-activation
`nBits` exactly against ASERT, as full header validation does, so a peer cannot
flood it with minimum-difficulty headers. The ASERT anchor comes from the local
block index or from the headers received in the same phase. On ASERT networks
headers more than 2 hours in the future abort the sync, so timestamps cannot
be used to lower the difficulty. Pre-activation headers keep the inherited
4x-per-retarget bound; testnet and regtest are unchanged. Consensus is
unchanged.

## Validation and signed-manifest corrections

- Active-chain manual parking/rewind is deferred. `parkblock` rejects active
  blocks without changing chain state; park-first ordering tests use inactive
  branches. Existing automatic parking and state-independence coverage remains.
- Automatic deep-reorg parking is decided in `AcceptBlock`, before block data
  can propagate most-work candidates. The active-tip/fork rewind exceeding
  `parkreorgdepth` parks the first competing block; headers may already exist
  while its body is missing. Persisted parked ancestry excludes descendants.
  `ActivateBestChain` has no automatic parking decision or approval override;
  `unparkblock` clears flags and invokes normal activation. Delivery order and
  `pblock` do not affect parking. `getchaintips.parked` and local-policy
  semantics are retained. The default `parkreorgdepth` is 3; rewinds of 3 or
  fewer protected blocks proceed normally, while deeper rewinds are parked. Explicit thresholds
  remain supported; no automatic unparking is implemented.
  Restart and chainstate-only rebuild retain flags. Full reindex reconstructs
  local status from scratch and may select a previously parked branch when
  there is no deep rewind against an established active tip.
- Permanent RDTS's intended grandfather boundary is fixed at activation
  (mainnet 961637). The user selected correction activation at 961637 as well;
  all mainnet blocks from that height use the fixed boundary. Earlier blocks
  retain historical validation. Candidate screening through 967297 was reported
  by the user; complete historical revalidation has not been established here.
- Signed manifests reject duplicate keys recursively before verification/use.
  GitHub release downloads are restricted to saltduck/bitcoinpurity; each
  redirect and final URI are validated. Signature, size, SHA256, package-host
  restrictions and manual installation remain enforced.
- Scope excludes replay protection. Detailed
  consensus compatibility and historical audit procedure are in
  [purity-consensus.md](../../doc/purity-consensus.md).

## CoinStatsIndex overflow correction

The optional CoinStatsIndex follows the selective Core #30469 backport specified
in `input/requirements.md`. Three cumulative transaction-flow amounts use
`arith_uint256` and the upstream fixed-width DBVal wire format. The current
Purity BaseIndex, Chain, undo and BIP30 interfaces remain in place.

The new optional database is `indexes/coinstatsindex/db/`. Enabled startup warns
about a legacy `indexes/coinstats/` without reading, renaming or deleting it.
The new index synchronizes from genesis using available local block data.
Disabled startup (the default) does not inspect either optional database, start
index work, require history downloads, migration or reindex. This applies to
full and pruned nodes.

Ordinary gettxoutsetinfo output and non-indexed scans retain their contracts.
Unspendable totals are derived from constituent amounts. Indexed RPC rejects
per-block flow differences above INT64_MAX instead of returning truncated
amounts. See [architecture](../architecture/coinstatsindex.md),
[RPC/upgrade contract](../api/coinstatsindex.md) and [TASK-018](../tasks/TASK-018.md).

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


## Purity Signet

All requirement, architecture, API, task, operational and review documents
maintained for this change must be written in English.

The existing `signet` chain directly uses Purity consensus. There is no separate
chain type or Purity mode. Inherit official Bitcoin Signet through H-1, keep its
genesis, magic and powLimit, then switch to a fixed bare 2-of-3 challenge,
permanent RDTS and aserti3-1d (600/86400). Grandfather boundaries are H.
Mainnet consensus and its original ASERT/224-bit assertion remain unchanged.

Chain parameters are loaded from a Signet-only JSON configuration; the owner
authorized explicitly labelled simulated initial values. Simulation is not an
official release. Public configuration contains no private keys. Official
parameters and first-block pin must be audited before release.

Signet signatures are height-aware on all acceptance, disk, replay and reorg
paths. Only internal unsigned template construction may omit the unfinished
solution. The selected canonical bare-multisig BIP141/BIP325 Coinbase output
has a maximum 195-byte exception after H; other outputs retain 34/83 limits.
Use a Signet-only 239-bit ASERT entry, GBT bits, real PoW, shared-prefix peers
and bounded post-fork peer isolation without punishing normal old-chain forks.

The independent miner emits timestamped operational status on stderr, including
remaining wait time, signer requests, quorum/proposal checks, periodic PoW
elapsed time, submission, acceptance, stale work and retry delays. Stdout remains
one JSON record per accepted active-chain block. Status never includes RPC
credentials, PSBTs, signatures or raw block/header payloads, and does not change
the mining interval, required bits, signed fields or consensus checks. See
[TASK-PS-009](../tasks/TASK-PS-009.md).

The miner accepts two or three distinct signer CLI arrays. Three endpoints
enable automatic pair failover in order 1+2, 1+3, 2+3 without a process restart.
Each pair starts with the original PSBT; a failed or invalid endpoint is skipped
for the rest of that attempt. Incomplete quorums try the next pair. The optional
positive integer `signer_timeout_seconds` defaults to 30 seconds per signer RPC;
it does not limit PoW or change the polling interval. Node finalization and
proposal checks still enforce actual signatures. See
[TASK-PS-011](../tasks/TASK-PS-011.md).

See [requirements](purity-signet-requirements.md),
[architecture](../architecture/purity-signet.md),
[configuration and RPC contract](../api/purity-signet.md), and TASK-PS-000..011.

Validation evidence: [acceptance matrix](../purity-signet-acceptance.md).
Freeze and recovery: [operator procedure](../purity-signet-operations.md).
The [English deployment guide](../purity-signet-deployment.md) translates the
external Chinese instructions, including signer setup, preflight, history
synchronization, bounded-memory freeze, first-block pinning and recovery. It
uses public placeholders and current interfaces; publishing it does not deploy
a network or alter consensus. The Chinese original remains outside the repository.

Select H only when signing wallets, software, peers and inherited history are
ready. Schema v2 preparation uses explicit null activation_height, parent_hash,
anchor and activation_hash together. It validates original Signet and refuses
mining/templates. Version 1 fixed files remain supported. Complete unpruned
sync with assumevalid=0 validates inherited history. At freeze, pause networking,
scan all stored blocks and undo data with verifychain(2,0), and check recent
chainstate consistency with verifychain(4,288); then freeze T. This separates
full-history validation from a bounded-memory UTXO consistency check.
prepare.py derives H=T+1, A=H-5, actual hashes/bits/parent time and T chainwork,
records both verification results and requests normal shutdown. The default
one-hour parent-age policy is configurable
and does not affect consensus. Restart the same independent datadir with fixed
parameters (simulation=true, null first pin); revalidate cached H+ candidates,
isolate conflicting inactive branches and reject incompatible active history.
After mining/validating H, pin its hash and set simulation=false. No dynamic
activation, online parameter changes or new chain selection rule is introduced.
H=318621 is obsolete rehearsal data. Defaults remain 38333/38332 and signet/;
concurrent clients need separate base datadirs and listener overrides.
See [TASK-PS-008](../tasks/TASK-PS-008.md) for conversion and acceptance.

Complete audit and actual evidence: [Signet source review](../purity-signet-review.md).

## Embedded Stratum V2 pooled mining

Provide an in-process gateway from existing Stratum V1 miners to a Purity-chain
SV2 pool using locally selected transactions and Full-Template Job Declaration.
Support mainnet and regtest, daemon and Qt on Linux, macOS and Windows. Preserve
DATUM Solo and make the two runtimes mutually exclusive. Default BUILD_SV2 to ON
and runtime sv2 to false. BUILD_SV2=OFF must require no Rust dependencies.

Use Bitcoin Core v32.1 mining semantics and assess PRs #33819, #34568, #34184,
#34644, #34672, #34020 and #33745. Preserve Purity consensus, Knots transaction
selection. Use the Core v32.1 IPC wire contract (TASK-038). Use unmodified SRI protocol libraries
pinned to release v1.14.0, commit 1b04bb2941c9496aed06bf78c8071ee9f7c29cb8
(originally d1d30f3e755b0a5108633e1be7012034a8caaecd; TASK-20261230-1907-01); implement lifecycle and policy
in this repository using a Rust static library and C ABI. Pin Rust 1.96.0 and
commit Cargo.lock for reproducible dependency resolution.

`sv2identity` and the hosts of `sv2pool` and `sv2jds` are printable ASCII (0x20
to 0x7E), as the SV2 STR0_255 fields that carry them require; other values fail
startup. Stratum V1 notifications carry `"id":null`.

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


## Restore optional IPC builds

Restore WITH_MULTIPROCESS as a default-OFF option. Reproduce enabled compiler
failures and fix only this project's integration. Use the unmodified libmultiprocess
snapshot from Bitcoin Core #37168 and unpatched Cap'n Proto 1.6.1 (Core #37217;
originally 1.2.0, then 1.5.0 with three backports that 1.6.1 includes). The
native compiler tools and the target runtime library use the same release. Align IPC with Core v32.1 while preserving Purity
consensus, single-process binaries and embedded SV2 behavior. Reference Core
v32.1 where useful. Validate enabled daemon/Qt, actual IPC/mining calls, disabled
build and SV2 compatibility. Track concrete failures and evidence in TASK-050.


## TASK-049 hosted acceptance and release archives

Validate the pushed SV2 branch on native Linux/macOS/Windows, including MSVC/Qt,
ON/OFF builds and extracted release binaries/application bundles. There is no
release workflow; releases are built with Guix and published manually. Change
project integration and packaging sources only; dependency sources remain
unchanged. Account-level CI restrictions are external blockers, not successful acceptance.

Pre-release review follow-up: [TASK-037](../tasks/TASK-037.md) tracks F1–F4 correctness fixes.
PR #44 remains draft. Existing local fixture results do not establish independent
CKPool interoperability or native Windows acceptance.

The 2026-11-02 decision supersedes preservation of the inherited IPC wire layout:
Core v32.1 is the single target contract (TASK-038). Existing IPC clients must
regenerate bindings and update calls; no parallel legacy socket is planned.
Purity consensus and in-process SV2 behavior remain project-owned. CKPool's
v31-era binding must be updated externally; its current layout is not the target.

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
