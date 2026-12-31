# Embedded DATUM Migration Report

## PSBT version 2 backport (Core #21283)

Backport Bitcoin Core #21283 (BIP 370 PSBTv2, merge d7ed2840ac) with the
follow-ups #35797 (output metadata updates on a version 2 PSBT that has
outputs but no inputs no longer abort the node), #36539 (the GUI creates
version 0 PSBTs, external signers receive version 2), #36163 and #36224
(tests), plus #34725 (fuzz roundtrip check). This tree has no MuSig2 PSBT
fields (#31247), no PSBT fill options struct (#32876), no #31622 and no
transaction `version` RPC argument (#32896); those parts are adapted, not
imported. The legacy wallet's PSBT filler, which upstream has removed, is
converted the same way as the descriptor wallet's.

`createpsbt`, `converttopsbt`, `walletcreatefundedpsbt` and `psbtbumpfee`
now create version 2 PSBTs by default and accept `psbt_version` (0 or 2).
Because this tree lacks #32896, `psbt_version` is positional argument 5 of
`walletcreatefundedpsbt` and 4 of `createpsbt`, not 6 and 5 as upstream;
named arguments work the same. `decodepsbt` omits `tx` for version 2 PSBTs.
Scripts that read `decodepsbt(...)["tx"]` or pass PSBTs to software without
BIP 370 support must pass `psbt_version=0`. `joinpsbts` rejects version 2
PSBTs. External signers need BIP 370 support (HWI 2.1.0 or newer).

Version 0 PSBTs, including the implicit version 0 PSBTs of the Purity Signet
miner, keep their exact serialization. No wallet or chain database change,
rescan or reindex is needed; rebuild and restart.

Not included: #35665, #36025, #36076, #36113, #36168, #36012, #36329,
#36261, #36591, #35516 and #36384.

## SRI Stratum V2 protocol libraries v1.14.0 (TASK-20261230-1907-01)

The embedded SV2 gateway moves from stratum commit `d1d30f3e755b` (v1.12.0 plus
86 commits, ten before v1.13.0) to release v1.14.0, commit
`1b04bb2941c9496aed06bf78c8071ee9f7c29cb8`, 180 commits later. The old commit
is an ancestor of the release. Dependency sources stay unmodified.

| Crate | Before | v1.14.0 |
| --- | --- | --- |
| stratum-core | 0.7.0 | 0.8.0 |
| binary_sv2 / derive_codec_sv2 | 8.0.0 / 2.0.0 | 9.0.0 / 2.0.1 |
| codec_sv2 / framing_sv2 / noise_sv2 | 8.0.0 / 9.0.0 / 2.1.0 | 9.0.0 / 10.0.0 / 3.0.0 |
| channels_sv2 / handlers_sv2 / parsers_sv2 | 9.0.0 / 0.7.0 / 0.7.0 | 10.0.0 / 0.8.0 / 0.8.0 |
| common_messages_sv2 / mining_sv2 / job_declaration_sv2 / template_distribution_sv2 | 10.0.0 / 13.0.0 / 11.0.0 / 8.0.0 | 11.0.0 / 14.0.0 / 12.0.0 / 9.0.0 |
| extensions_sv2 | 0.4.0 | 0.5.0 |
| sv1_api / stratum_translation | 7.0.0 / 0.6.0 | 8.0.0 / 0.7.0 |

buffer_sv2 stays 4.0.0. No crates.io crate is added, removed or changes
version in either lockfile; `secp256k1` 0.28.2, already locked through
noise_sv2, becomes a direct dependency of the gateway crate. Rust stays 1.96.0.

Interfaces the gateway had to follow:

| Upstream change | Adaptation |
| --- | --- |
| noise_sv2 3.0.0 removes `Responder::from_authority_kp`; `Responder::new` takes the authority key pair and signs the certificate at construction | `Connection::respond` (test pool and test fixtures) builds the key pair, keeps the check that the public key matches, and calls `Responder::new` with the same one-hour validity |
| codec_sv2 9.0.0: the initiator's `step_2` returns the transport and the verified certificate | `Connection::connect` drops the certificate; the handshake has already verified it against the configured authority key |
| channels_sv2 10.0.0: `ExtranonceAllocator::new` takes a number of random bytes and a seed, and derives the channel index from the seed | The test pool passes no random bytes and one constant seed, so the allocator it creates for each job yields the channel's prefix again. The gateway does not allocate prefixes |

Behavior that changes without a code change here:

- binary_sv2 9.0.0 accepts only printable ASCII (0x20 to 0x7E) in a STR0_255,
  when building and when decoding. The gateway sends `sv2identity` and the
  endpoint hosts in such fields. With the old validation a non-ASCII value
  would start the node and then fail every session at `mining-setup`,
  `jds-setup` or `open-extended-channel`, so `Config::validate` now rejects it
  at startup. This is the only configuration that stops working; the pool
  received the raw bytes before.
- sv1_api 8.0.0 serializes notifications with `"id":null`. A comparison of the
  two library versions on the same jobs and targets showed that member as the
  only difference in `mining.notify` and `mining.set_difficulty`; the
  `SetCustomMiningJob` and `NewExtendedMiningJob` messages were identical.
- stratum_translation 0.7.0 returns an error for a zero target (the old
  version produced `"params":[null]`) and for a merkle path of more than 32
  entries. Both end the session as a protocol failure; neither occurs with a
  valid pool target or a real block.
- channels_sv2 10.0.0 keeps seen share hashes across changes of the
  previous-block hash (current and three past ones), so a share repeated after
  a return to an earlier tip is rejected as a duplicate.
- parsers_sv2 0.8.0 rejects a frame whose payload length or channel bit
  differs from its header. The gateway already rejected both.
- noise_sv2 3.0.0 encodes ephemeral keys with key-derived randomness and
  advances the nonce after a failed encryption. The handshake and transport
  formats are unchanged: the v1.14.0 gateway completes `feature_sv2.py` against
  a test pool built with the old commit.

Not used by the gateway, so without effect: the job factory's coinbase witness
rule (the gateway builds its own coinbase and requires the witness reserved
value), the client custom-job scriptSig bound (the gateway
applies the 100-byte limit itself and does not use that channel method),
block-found work credit and best difficulty in the library's share accounting
(the gateway keeps its own counters), TLV extensions, group channels and the
SV1 server/client routers.

Operators: no consensus, database, wallet, RPC or option migration. Rebuild
with the new sources; depends and Guix fetch a new stratum archive
(`sv2_crates` changes its version, so its cache entry is rebuilt). A
configuration with a non-ASCII `sv2identity` or endpoint host must be changed
before the upgrade. See the [architecture](architecture/embedded-sv2.md) and the
[contract](api/sv2.md).

## HTTP request completion deadline (TASK-20261222-0010-01)

Core [#36204](https://github.com/bitcoin/bitcoin/pull/36204) was merged as `90895b370b047d7419a57ff192d76c65520173f3`. Its commits
change `HTTPRemoteClient` and `HTTPServer::SocketHandlerConnected` in Core's
socket-based `src/httpserver.cpp`, the unit tests of those classes and a
functional test that relies on `-rpcmaxconnections`. None of these exist on
this branch, where `src/httpserver.cpp` drives libevent's evhttp. The commits
do not apply, and there is no shared code to cherry-pick.

libevent does not provide the limit by itself:

- Source, 2.1.8, 2.1.12 and 2.1.13: evhttp only sets the bufferevent read and
  write timeouts (`evhttp_connection_set_timeout_tv`), and a read restarts the
  read timeout (`event_persist_closure`). The differences between 2.1.12 and 2.1.13
  in `http.c`, `bufferevent.c`, `bufferevent_sock.c`, `event.c` and `buffer.c`
  do not touch timeouts. `depends` builds 2.1.13, vcpkg 2.1.12, and the minimum
  accepted version is 2.1.8.
- Test, Ubuntu 24.04 with the system libevent 2.1.12: with
  `-rpcservertimeout=2`, a client that sent a request one byte every 0.5
  seconds was still connected after 20 seconds, on the sources before this change.

The deadline uses `evhttp_set_bevcb`, `evbuffer_add_cb`,
`bufferevent_set_timeouts` and `bufferevent_trigger_event`, which are public in
every accepted libevent version. libevent sources and the `depends` patches are
unchanged. See the [architecture](architecture/http-request-deadline.md) and the
[compatibility contract](api/http-request-deadline.md).

Upstream's unit tests drive Core's server classes through mocked sockets and
have no counterpart here. The behavior is covered by
`test/functional/interface_http.py`.

## IPC message contents in debug.log (TASK-20261221-2329-01)

Backport Core [#37036](https://github.com/bitcoin/bitcoin/pull/37036). Core
changes `GetRequestedIPCLogLevel()`; the equivalent here is `IpcLogOptions()`.
Core's functional test needs `bitcoin-cli -ipcconnect`, which Purity does not
have, so the regression test calls `Rpc.executeRpc` in `ipc_tests` instead.
Rebuild and restart `bitcoin-node` and `bitcoin-gui` to adopt the fix. Existing
`debug.log` files written with IPC trace logging are not cleaned and may still
contain secrets. See the
[architecture](architecture/core-security-backports.md#ipc-message-contents-in-debuglog-core-37036).

## Transaction deserialization limits (TASK-20261221-2330-01)

Adapt Core [#36906](https://github.com/bitcoin/bitcoin/pull/36906) to
this branch's transaction.h, coins.cpp and tests, without the unrelated
upstream refactors it is based on. Blocks and transactions that can be valid
serialize and deserialize as before, so no reindex, rescan or configuration
change is needed. RPC clients that decode transactions too large for a block
now get a decoding error; see the
[contract](api/core-security-backports.md).

## Native tests for cross-compiled CI binaries

Backport [Core #35774](https://github.com/bitcoin/bitcoin/pull/35774) and
[Core #37178](https://github.com/bitcoin/bitcoin/pull/37178) to Purity's older
CI layout. The existing Windows cross build uses MinGW and Wine wrappers;
the existing macOS cross matrix entry targets x86_64. Keep the x86_64 entry
and add an arm64 build with IPC enabled. Move the Windows cross build to a
dedicated artifact-producing job and retain its MinGW toolchain.

Purity's kernel predates Core's `test_kernel` target. Exercise the existing
`bitcoin-chainstate` executable with a fresh data directory, alongside
`test_bitcoin`'s unit coverage. Purity's IPC tests use Python sockets and
JSON-RPC and run against `bitcoin-node` and `bitcoin-gui`. The existing
previous-release downloader supports macOS and Linux targets.

## Manual wallet transaction rebroadcast (TASK-20261217-0043-01)

Core [#36481](https://github.com/bitcoin/bitcoin/pull/36481) adds a single-wallet
transaction rebroadcast RPC and Qt action. Purity uses its existing boolean
relay interface and `RPCHelpMan`. RPC help points to `listtransactions`, which
is available on this branch. Wallet eligibility checks and the local mempool
submission path are shared with existing wallet broadcasts. Rebuild and restart
the node to use the feature with existing wallets. No wallet data conversion is
required. See the [architecture](architecture/wallet-transaction-rebroadcast.md)
and [RPC contract](api/wallet-transaction-rebroadcast.md).

## DATUM Gateway upstream fix backports

Six DATUM Gateway fixes merged after the `dbc3b14` baseline (up to
v0.5.1beta) apply to the embedded solo subsystem and are backported: the dupe
table no longer stores a pointer invalidated by its own cleanup (`f9cf9e6`)
and keeps records through the share acceptance window (`8eeff9e`);
`mining.submit` before `mining.subscribe` returns `not-subscribed`
(`93691db`); GBT nbits are validated (`3192475`); and
`roundDownToPowerOfTwo_64(0)` is defined (`4c323f6`). The empty coinbase slot
check (`12f056f`) is defensive here, as solo jobs copy slot 0 into every slot.
Pool, Prime, API, queue and logger fixes do not apply.

Purity follow-ups in the same code: `not-subscribed` rejects are logged and
counted as rejected shares, and are checked after the submit rate limit;
rate-limited submits now return error code 20 instead of 25, which Stratum
reserves for "not subscribed"; a template that fails to parse sets
`getdatuminfo` status to `Error` with `last_template_error`; dupe records read
the extranonce with `memcpy` instead of misaligned casts; and the dupe cleanup
sorts on one snapshot of job times instead of the live job table.

Rebuild and restart; no configuration or data change. Miners must subscribe
before submitting, as standard firmware does. `test_datum` covers the dupe
table, nbits and rounding.

## Default RPC binding without IPv6 (TASK-20261116-0125-01)

Since #44 a node on a host without the IPv6 address family does not start with
default RPC settings. The fix skips the default `::1` endpoint there; rebuild
and restart. No configuration, data directory or RPC change. Hosts with IPv6
loopback and nodes with explicit `-rpcbind` behave as before. A workaround for
unfixed builds is `-rpcbind=127.0.0.1 -rpcallowip=127.0.0.1`.

## Guix release manifest artifacts (TASK-030)

The old release generator recognizes only `bitcoin-purity-` and cannot extract
versions from the Guix `bitcoinpurity-` assets published in v1.1.2. Accept both
prefixes, macOS unsigned application ZIPs and Windows pgpverifiable ZIPs. Use
ZIPs for macOS/Windows and tarballs for Linux; filter auxiliary artifacts before
duplicate checks and prefer final codesigned ZIPs when available. Publishers
can point `--artifacts-dir` at the nested Guix output tree or a release asset
directory. If omitted, it defaults to `./guix-build-<version>/output` in the
current working directory, with the leading `v` removed from `--version`;
existing explicit paths continue to work.
Recursive scanning may find both original outputs and copies in a nested
`release-upload-<version>` directory. Same-name copies are merged only after
matching byte sizes and SHA256 digests; conflicting artifacts still fail.
The output schema, client platform IDs and signing process require
no migration. This task does not change the release workflow or publish files.

## Core October 2026 security backports (TASK-029)

All three vulnerable code patterns are present in the baseline. Adapt Core
#36665/#36667/#36669 without unrelated upstream refactors: RECV/SEND names,
seconds-based peer clock, CBlockFileInfo in chain.h and BlockInfo in
interfaces/chain.h differ from upstream. Preserve disk VARINTs, wire/RPC
formats, consensus and buffer thresholds. Rebuild/restart the node and any
internal C++ BlockInfo consumers. Healthy databases need no migration,
reindex or rescan; previously corrupted undo data is not repaired. No
deployment or dependency source modification is included. See the
[architecture](architecture/core-security-backports.md),
[contract](api/core-security-backports.md) and [task](tasks/TASK-029.md).

## Node configuration default updates

TASK-027 updates wallet fallback, relay, incremental replacement, mining fee,
block-template capacity, mainnet assumevalid and DATUM share difficulty
defaults. Rebuild and restart to adopt omitted defaults; explicit settings
remain authoritative. DATUM Qt settings use the daemon's shared difficulty
constant. No data-format migration, reindex or rescan is required. Existing
fee-estimator buckets, minimum chain work and consensus rules are unchanged.
Block size is measured in bytes; block weight is measured in weight units.

## English Signet deployment guide (TASK-PS-010)

Translate the operator's external Chinese deployment instructions into
docs/purity-signet-deployment.md and retain the Chinese original outside the
repository. Align the older full-history level-4 instruction with the current
verifychain(2,0) plus verifychain(4,288) strategy. Use placeholders, suppress raw
RPC error output in private-descriptor examples, and link the guide from the
requirements, specification, architecture, API contract and indexes. This is a
documentation-only change; it performs no deployment, wallet operation, chain
migration or consensus change.

## Signet miner status logging (TASK-PS-009)

Add timestamped stderr status for waiting, signing, quorum/proposal validation,
elapsed PoW, submission, acceptance, stale work and retries. Preserve accepted
block JSON on stdout, CLI/configuration schema, GBT bits, the 600-second gate,
immutable signed fields, proposal/PoW checks and active-chain acceptance checks.
Poll a single PoW subprocess for heartbeat output without adding a total solver
timeout or restarting work. Reap it on an interrupted call. Logging setup runs
only on direct CLI execution and never logs credentials or signing payloads.
Restart the Python miner to apply this change. No node rebuild, wallet/chain
migration or operational configuration update is required. No deployment,
commit or PR is performed by this implementation task.

## Late Signet activation freeze (TASK-PS-008)

Schema v1 fixed files remain supported. New v2 examples start with four explicit
null activation fields, retain original historical validation and block mining.
The operator tool pauses P2P, scans all stored blocks and undo data with
verifychain(2,0), checks the most recent 288 blocks' chainstate consistency with
verifychain(4,288), then derives H=T+1/H-5 from the validated active state. Full
historical contextual and script validation comes from completed unpruned sync
with assumevalid=0; the bounded level-4 window prevents history-sized memory
growth. The tool records both results and actual chainwork, requests stop and
emits a fixed file. Back up the stopped preparation datadir before its first
fixed-H restart. The block index gains a Signet-only rule fingerprint; cached H+ status
is rechecked during conversion, inactive conflicts are excluded and incompatible
active/replay heads fail. Older fixed databases without the fingerprint and
active post-H state require -reindex-chainstate. A different fixed rule tuple
requires restoration or full -reindex. Adding the first hash pin remains allowed.
H=318621 is historical only. Mainnet parameters, RDTS output rules, ASERT formula
and 224-bit checking path are unchanged. No deployment, commit or PR is implied.

## Unsigned mainnet package manifest generator (TASK-024)

Add an offline Python manifest generator alongside the existing signer. The
generator now outputs only unsigned JSON at the user's request; the private-key
argument, automatic signing and OpenSSL dependency have been removed.
Archives containing package metadata at their data root need no changes.
Detect common enclosing directories around `blocks/` and `chainstate/`, as
already supported by the Qt downloader; the original ZIP need not be repacked.
For older archives
without it, publishers supply identity, actual height/hash and prune target
explicitly; LevelDB data is not parsed. ZIP SHA256 and compressed/uncompressed
sizes are computed automatically, including ZIP64 archives.

The generated JSON uses the existing unsigned catalog format. No node rebuild,
database migration, reindex, client trust-policy change or dependency-source
change is required. Existing remote signature verification and the standalone
signer remain unchanged. No signing, upload or deployment is performed by this
generator.

## Activation-block mismatch logging (issue #32)

Change only the received-header diagnostic from unconditional logging with an
ERROR prefix to validation-category DEBUG. Rebuild and restart to use the new
logging behavior; enable `-debug=validation` to inspect expected chain splits.
Consensus rejection, peer handling and the local-index startup ERROR remain
unchanged. No database format change, migration, rescan or reindex is required
for this logging change. An existing conflicting index still requires the
previously documented recovery. Regression evidence is recorded in TASK-023.

## Default maximum tip age

Change the omitted `maxtipage` value from 86400 to 604800 seconds (7 days).
Rebuild and restart to use the new default. Existing explicit settings remain
authoritative; no persistent-format migration, rescan or reindex is needed.
Update `feature_maxtipage.py` to exercise the seven-day default boundary and
retain the old one-day behavior as an explicit override. See TASK-022.
The full functional suite exposed a one-day default assumption in
`feature_minchainwork.py`: a two-day clock offset no longer keeps node2 in
IBD. Set `-maxtipage=86400` explicitly on that node to preserve the regression
scenario without changing production behavior.

## Baseline and current state

- Purity already provides GBT, submitblock, mempool, block assembly, validation,
  P2P, and network-specific consensus difficulty.
- DATUM Gateway commit `dbc3b143589842feb606a409b40cd70f67117b45`
  is available from `https://github.com/OCEAN-xyz/datum_gateway.git` and is the
  fixed upstream baseline.
- The repository initially contains no embedded DATUM sources or DATUM build
  dependencies.

## Upstream source impact

The non-pooled mining path uses block-template parsing, coinbase construction,
JSON-RPC, Stratum, duplicate-share tracking, block submission, utilities, and
address codecs. The independent daemon entry point, API/Web implementation,
Prime protocol implementation, configuration CLI, and their tests are not
runtime entry points for the embedded subsystem.

The retained solo path directly depends on curl and jansson. It also retains
libsodium's SHA-256 API through the upstream utility implementation;
`libmicrohttpd` remains Web/API-only and is excluded. CMake, depends, vcpkg,
and `BUILD_DATUM=OFF` isolate all three DATUM-only dependencies.

## Lifecycle gap

The baseline starts process-lifetime pthreads and uses infinite loops. It has no
coordinated interrupt/join path. SIGUSR1 merely requests template refresh. The
embedded implementation must add stop flags, wakeups, listener closure, and
thread joins without changing mining algorithms.

Purity starts HTTP/RPC in warmup before loading chainstate and calls
`SetRPCWarmupFinished()` near the end of node startup. DATUM must start only
after that point. Purity currently stops HTTP/RPC early in shutdown, so DATUM
interrupt/stop hooks must precede those calls.

## Security gap

Baseline Stratum authorization accepts a username without the shared-credential
policy required here, and it can emit work before the new authentication gate.
It provides fixed buffers and global client bounds, but Stage 1 additionally
needs per-IP bounds, auth timeout/cooldown, submit throttling, strict pre-auth
gating, and explicit 16 KiB line handling.

## Portability gap

The baseline socket layer uses epoll and POSIX APIs. The embedded source now
uses a bounded `poll`/`WSAPoll` adapter, native Windows socket types, and small
POSIX/Win32 thread and time wrappers while leaving Stratum parsing and
share/mining logic intact. The DATUM C target was cross-compiled with
llvm-mingw, and the complete `bitcoind.exe` was built with GNU MinGW 13 after
qualifying the Windows depends recipes. Static curl is isolated behind a small
interface target that supplies `CURL_STATICLIB` and its Windows system-library
dependencies in link-safe order.

## Data and consensus impact

No persistent format migration is required. No consensus or mempool rule may be
changed. GBT remains the source of `bits` and target, and submitblock remains the
final validation boundary. The only operator-controlled block data are the
validated fixed payout address and bounded coinbase tag.

The embedded coinbase builder preserves upstream behavior at production heights
and emits canonical `OP_1` through `OP_16` encodings for fresh test-chain heights.
An Apple M4 hashing run exposed the upstream small-height data-push encoding as
`bad-cb-height`; after the compatibility fix, the same diff-1 Stratum flow
advanced regtest from height 0 to 1 through the node's normal `submitblock`
validation path.

## Qt main-window migration

The wallet GUI's horizontal tab toolbar is replaced by a fixed left navigation
rail without changing wallet or node models. Address Book becomes an embedded
two-tab wallet view, while Pairing and the existing standalone address windows
remain reachable from the Window menu. The Mining entry is conditional on
`BUILD_DATUM` and reuses the existing bounded status snapshot; no persistent
format, RPC, configuration, mining protocol, or consensus migration is needed.

The hashrate trend is a bounded process-local GUI queue. DATUM exposes an
internal session cumulative accepted-difficulty counter so Qt can calculate
aggregate hashrate from work deltas over a rolling five-minute window. The
counter resets at DATUM startup, survives miner disconnect, is not persisted,
and is not exposed by RPC. The GUI queue is discarded on GUI restart and uses
gaps rather than synthetic zeros across hidden periods and DATUM sessions.
The previous Window-menu DATUM status window is removed; the main-window Mining
page is the only Qt presentation of DATUM status. The summary additionally
carries an internal session maximum of achieved accepted-share difficulty for
Best Share. Mining mode reuses the current wallet's existing Overview page as a
compact middle column beside the dashboard; no wallet data is duplicated.

## Rollout

Runtime defaults off, binds loopback by default, and requires explicit secure
configuration when enabled. Stratum authentication now defaults to off for
local compatibility; `datumupnp=1` is a separate explicit UPnP opt-in and emits
a warning when used without `datumauth=1`. Release qualification requires ON/OFF builds,
disabled/enabled functional tests, protocol and abuse tests, clean shutdown,
and at least one real external SHA256d miner hashing run through production
Stratum and `submitblock` paths. Physical ASIC hardware is not required for
release acceptance; a protocol-only handshake or cross-platform build still
does not substitute for a real submitted share.

## Validation commands

Default feature build:

```bash
cmake -B build-datum -DBUILD_DATUM=ON
cmake --build build-datum -j8
```

Isolation build:

```bash
cmake -B build-no-datum -DBUILD_DATUM=OFF
cmake --build build-no-datum -j8
```

Focused runtime validation:

```bash
python3 test/functional/feature_datum.py \
  --configfile=build-datum/test/config.ini
```

Windows x64 depends build and cross-configuration:

```bash
make -C depends HOST=x86_64-w64-mingw32 \
  NO_QT=1 NO_WALLET=1 NO_ZMQ=1 NO_UPNP=1 NO_USDT=1 -j2
cmake -B build-win \
  -DCMAKE_TOOLCHAIN_FILE=depends/x86_64-w64-mingw32/toolchain.cmake \
  -DBUILD_DATUM=ON -DBUILD_GUI=OFF -DENABLE_WALLET=OFF
cmake --build build-win --target bitcoind -j2
```

## Purity peer discovery service

Add bit 25 without wire or address database migration. Legacy nodes remain
eligible under existing policies; claims never replace the activation hash.
Bounded service preference is scoped to automatic outbound selection and
preserves AddrMan sampling, manual connections, anchors and feelers.
Existing post-prefix NODE_REDUCED_DATA gating is retained.
Validation is tracked in TASK-013.

## Validation and signed-manifest corrections

The default automatic parking threshold changes from 6 to 3 blocks. Existing
configurations with explicit `-parkreorgdepth` retain their chosen threshold.
On mainnet, a competing chain that rewinds 4 or more active blocks is now
parked for manual review; rewinds of up to 3 blocks proceed normally. Test
chains remain disabled by default. This changes node-local chain selection,
not consensus validity or persisted parking status. See TASK-028.

Automatic parking is now decided in `AcceptBlock` before candidate propagation,
using the active-chain fork and rewind. The intermediate `DeepReorgPolicy`
activation override has been removed; manual unpark restores normal activation.
Stored parked flags and thresholds are retained; `getchaintips.parked` is additive.
No consensus rules, RDTS or manifest behavior change in this architecture follow-up.

Restart and `-reindex-chainstate` preserve parking. Full `-reindex` reconstructs
local status and may activate a previously parked branch, because unpruned
import initially has only genesis active and therefore no deep rewind. Turning
parking on after bodies were accepted does not retroactively classify branches.
The functional test covers both rebuild modes and out-of-order `-loadblock`.
Implementation and validation are tracked in TASK-015 and
`doc/deep-reorg-parking-review.md`.

Duplicate-key manifests formerly accepted are now invalid. Publishers must
produce unique decoded object keys at every depth. Update release URI paths and
redirects must obey the official namespace/host policy; archive verification
and manual installation are unchanged.

The initial RDTS correction gate retained deployed mainnet validation with an
unset activation height. TASK-017 supersedes that parameter decision below.
Regtest activation options affect no public network.

## Deferred active-chain manual parking (TASK-016)

The user deferred active-chain manual parking/rewind on 2026-10-06. Production
behavior is unchanged. Replace the unsupported positive RPC scenario with an
ancestor/tip rejection test checking unchanged chain state. Adapt B/D ordering
tests to inactive branches while preserving all four state transitions and
validity/parking assertions. Retain existing C++ and deep-reorg regressions.
The old `--scenario=manual` test selector is replaced by
`--scenario=active-park-rejected`; normal runner registration is updated.

## Mainnet RDTS correction at 961637 (TASK-017)

The user explicitly selected mainnet correction activation at Purity height
961637 on 2026-10-06. Both the creation boundary and correction activation are
now 961637. Historical validation before activation, temporary BIP9 behavior,
other-network parameters and runtime RPC contracts are unchanged. Revalidation
from activation uses the corrected rule; changing the parameter does not itself
rebuild an existing chainstate. No production data rebuild or deployment was
performed. The reported candidate scan through 967297 is not a complete
historical consensus-validation result. See `doc/purity-consensus.md` for the
isolated archival validation procedure.

## CoinStatsIndex #30469 selective backport

- Baseline master b9a1bfddca has the Core v29.4 CoinStatsIndex implementation.
  Core v30.0 contains #30469 and newer Index interfaces introduced by #32694.
- Adopt upstream three arith_uint256 counters, DBVal field order/conversions,
  derived unspendable totals, current-block-hash continuity and DB-based counter
  restoration during MuHash rewind. Retain Purity's current undo/BIP30 and
  CustomRewind APIs. Do not import BaseIndex changes or the unrelated fuzz cleanup.
- Legacy/new index databases have incompatible record widths (128/192 bytes);
  directory separation preserves legacy bytes and downgrade availability.
  Warning text refers to pre-backport Purity, not Bitcoin Core version numbers.
- The enabled index alone needs local reconstruction. Disabled full/pruned nodes
  require no migration or reindex. Missing pruned history prevents a fresh index
  rebuild; no automatic recovery/download is introduced.
- RPC adds an explicit CAmount range rejection before GetLow64. Upstream only
  assumed ordinary per-block values fit; no public fields are redesigned.
- Test and implementation evidence is recorded in TASK-018 and the
  [backport report](../doc/coinstatsindex-backport.md).

## Wallet transaction-removal backport (Core #34358)

The merged upstream diff at `cd1af852fa5d919d8a6dc0a67cb10f0a5652fb77`
changes only transaction-spend removal and its functional regression. Purity
uses uint256 transaction identifiers and lacks upstream's m_txos bookkeeping;
retain both properties. Its send RPC accepts explicit inputs in options, and
its test framework lacks assert_not_equal; adapt the test to those interfaces.
Do not import the Core 30.x backport #34283 or alter replacement policy.

No wallet or chain database format changes, wallet migration, rescan, reindex
or reindex-chainstate are needed. Rebuild and restart the node to run the new
code. The patch prevents new corruption of input spend mappings during
removal; it does not repair every previously inconsistent wallet state.
Unload/load reconstructs spend mappings from remaining stored transactions,
but this is not a guarantee of repairing unrelated or persistent corruption.

During isolated testing, explicit abort after a successful RemoveTxs call
exposed an existing empty on_abort listener: WalletBatch::TxnAbort invokes it
and throws std::bad_function_call. This backport leaves that unrelated behavior
unchanged. The regression checks commit deferral and abort after partial
deletion failure, before listener registration; database commit/erase failure
injection and a clean abort after listener registration are not covered.

## Mainnet DNS seed restriction (TASK-025)

Keep `seed.bitcoinpurity.org.` and remove the other eight built-in mainnet DNS
seed entries. Other networks' DNS seeds, fixed seeds, DNS lookup logic and
explicit peer configuration remain unchanged. Rebuild and restart to use the
new list; no database migration, reindex or peers.dat deletion is required.
Previously learned addresses remain in AddrMan.

## Mainnet fixed seed replacement (TASK-026)

Replace the 1,306 compiled mainnet fixed seeds and the larger upstream source
list with the 11 endpoints requested by the user. Keep both lists consistent
and retain all other networks' seed arrays. The BIP155 fixed-seed format requires
numeric addresses: node0 resolves to 49.190.167.39 (ports 8333/8334) and node1
to 51.79.241.169 (8333), verified on 2026-10-12. Record these static mappings in
the source list, without adding runtime hostname resolution.

Rebuild and restart for the compiled replacement to take effect. No database
migration or reindex is required; existing peers.dat addresses remain, so this
change does not restrict all connections to the new fixed seeds.

## Mainnet fixed seed prune filter (2026-10-29)

Keep a mainnet fixed seed only when a live VERSION message includes
`NODE_NETWORK`. Remove `207.244.247.51:8333`, `51.79.241.169:8333` and
`76.13.13.187:8333`: each answered with `NODE_NETWORK_LIMITED` and without
`NODE_NETWORK`. An endpoint that does not complete a handshake is not proof
of pruning, but it cannot serve blocks either, so it is removed as well (listed
below). Replace node0's
2026-10-12 address `49.190.167.39` on ports 8333 and 8334 with its current
address `159.195.92.32` on port 8333 only; node0 no longer listens on 8334.
Add `185.184.223.247:8333` and node0's `159.195.92.32:8333`; both answered
the same day with `NODE_NETWORK`. On 2026-10-30 add
`[2a0a:4cc0:120:506:68c5:f1ff:fea6:1e03]:8333` and
`[2403:71c0:2000:1d46::a]:8333`. Also remove `[240e:390:6ee0:f370::b40]:8333`,
`[2a02:4780:79:909::1]:8333`, `36.25.72.251:8333`, `45.77.139.7:8333`,
`46.7.6.219:8333` and `57.129.53.78:5890`: none returned a VERSION message.
On 2026-11-14 add `195.154.208.43:8333` and
`[2001:bc8:1200:14:dac4:97ff:fe68:a7e]:8333`.
Regenerate only `chainparams_seed_main`.
Other networks' seed arrays stay byte-for-byte unchanged. Rebuild and restart
for the shorter list to be used; existing peers.dat entries are not deleted.

## UTXO statistics race and refactoring (TASK-020 / TASK-021)

Baseline: master 789f3781a79174bbb4a9fa75efa21c1e0a58f30b, clean detached
worktree. #30469 is present in cbe4e29c3a. Neither race backport was applied.
Reviewed exact merged patches in chronological order:
#34451 merge 4169e72d9ed6320251feea821eb7c047793a50bc (two constituent patches),
#34908 merge b6d1b65062ab123248e4f209fe3f63118f03bad6 (one follow-up patch).

Production scope: kernel/coinstats.cpp and rpc/blockchain.cpp only. Retain
Knots 29.4's ApplyStats(stats, prevkey, outputs), RPC request parameter parsing,
existing index interfaces and #30469 accounting/range checks. Upstream uses
newer ApplyStats and RPC argument APIs; those unrelated changes are excluded.
The header, FinalizeHash, UTXO ordering, consensus and snapshot formats stay
unchanged. No #34521, new dependencies, index format change or migration.

Add deterministic cursor-acquisition tests before fixing production code, then
concurrent RPC/full/pruned/index tests and existing hash/AssumeUTXO/reorg suites.
Each logical stage is independently built and validated before its commit.
See doc/utxostats-backport.md for executed results and lifetime-review limits.


## Purity Signet implementation

Baseline cc85cfad90dea5447ff313f3158147ebb7bf1b47. The existing Signet chain
becomes Purity consensus; original/custom Signet runtime modes are removed.
Pre-H official history remains mandatory. Mainnet is unchanged. The owner
authorized chain-parameter JSON with simulated initial values for development.
No H, public key or simulated hash is an official public-chain decision.

Use isolated signet/ state. Import/revalidate only historical raw blocks;
do not copy external Signet indexes, chainstate, wallets or peer caches. Fixed
pins, anchor and height-aware signatures must apply to restart, full reindex
and chainstate-only replay. Public release waits for real H-1/anchor evidence,
first-block raw/hash, official keys/seeds and all AT gates.

Current acceptance: macOS and Linux arm64 CTest each 150/150 and nine focused functional runs passed;
82 UBSan cases passed. The actual ASERT source produced 79 identical results
on macOS arm64/Clang and Docker Linux x86_64/GCC, preserving the original
224-bit assertion. Official Core 28.0 confirmed the complete simulated 0..10
prefix, UTXO hash, shared-magic sync and directory/port isolation. Simulation
first-block pin freeze/restart passed. Raw RPC/REST/P2P/ZMQ reads now validate
Signet with index height. Public examples passed a daemon/CLI smoke test.
Full future official history and production validation remain pending.
See purity-signet-acceptance.md for the current matrix.

The four-daemon miner rehearsal passed signer outage/resumption and restored
backup signing. A separate wall-clock run passed one 600-second interval.
Xcode lacks the libFuzzer runtime; later Linux libFuzzer validation is recorded
in purity-signet-review.md. See
purity-signet-operations.md for the freeze and recovery procedure.

Linux arm64 full-node functional validation passed all five selected cases
with container-local data, including signer outage and restored backup signing.

Historical amendment and audit (superseded for H): H=318621, default P2P/RPC
38333/38332, standard signet/ directory. Original per-version test-directory
mapping and wallet directory-scan additions were removed. The complete-field
JSON regression exposed and fixed omitted activation_hash acceptance.
See purity-signet-review.md for Mainnet isolation proof, actual boundary-block
records, Linux fuzz results and remaining full-history/production gates.

Documentation language: the retained Signet v1.0 baseline and source-review
record were translated into English. All documents maintained for this change
use English; requirement IDs, consensus parameters and validation evidence were
preserved. No implementation or data migration accompanies this editorial change.

## Automatic Signet signer failover (TASK-PS-011)

The standalone Python miner previously required exactly two endpoints and
aborted an attempt on either RPC failure. Keep miner schema version 1 and
two-entry compatibility; three distinct signer_clis enable ordered pair failover.
Each pair starts from the original PSBT and requires complete finalization.
Failed or invalid endpoints are skipped only for the current attempt. Signer
CLI waits have an optional positive integer timeout, default 30 seconds.
Immutable fields, signed proposal validation, PoW, scheduling, stale-tip checks
and payload-free status logging remain enforced. Coordinator failures are not
treated as signer outages.

Operators must install the updated miner, add the third protected wallet RPC
endpoint/tunnel and restart that miner once. Subsequent single-endpoint outages
need no restart. Do not change public keys, chain parameters, node databases or
wallet custody. No node rebuild, reindex or consensus migration is required.
Existing two-entry files keep fixed-pair behavior. Local regression evidence
and remaining checks are recorded in TASK-PS-011; no deployment is part of this
change.

## Embedded SV2 (TASK-048 and TASK-031 through TASK-033, TASK-049 and TASK-051)

Add an opt-in pooled backend, preserving DATUM Solo and IPC field numbers.
No consensus/database migration, reindex or rescan. Rebuild with pinned Rust and
restart; BUILD_SV2=OFF retains a Rust-free build. Configure a Purity-compatible
pool supporting Full-Template Job Declaration. Real pool interoperability and
deployment remain separate from local acceptance. See [architecture](architecture/embedded-sv2.md)
and [contract](api/sv2.md). Requirements and selected in-process mining interface
adaptations, C ABI provider, Rust gateway, configuration, RPC and Qt are
implemented. Independent regtest mining, witness transfer, pool share acceptance,
rolled-version blocks, peer propagation, reorgs and outage recovery pass locally
on macOS and Linux. Release CLI/Qt ON/OFF builds pass on those platforms.

Windows GNU cross-builds produce daemon/CLI binaries. Emulated Wine passes
enabled startup, retry-only failure status, RPC and joined shutdown; this does
not replace native MSVC/Qt acceptance. Dedicated CI covers native Windows static
CRT and macOS/Linux ON/OFF CLI/Qt, local mining, DATUM and fuzz regressions.
Release jobs install pinned Rust. Native Windows CI and real pool/production
acceptance remain open. TASK-050 subsequently restored optional IPC and
verified Linux/macOS builds and runtime paths; existing ordinals remain unchanged.

## Optional IPC restoration (TASK-050)

Restore a default-OFF build option and fix project-owned integration, retaining
unmodified libmultiprocess v5.0 and Cap'n Proto 1.2.0 dependencies. No database or
consensus migration. Concrete failures and acceptance are recorded in TASK-050.
Cap'n Proto was later raised to 1.5.0 with the upstream macOS `accept()` backport
listed in `depends/packages/capnp.mk`; the libmultiprocess pin and the IPC wire
contract are unchanged.

Cap'n Proto is now 1.6.1 without local patches (Core #37217, TASK-20261221-2344-01):
the macOS `accept()`, `atomicAddRef` and futex-read backports are part of that
release. Generated bindings must be rebuilt with the 1.6.1 compiler; there is no
schema, wire, database or configuration migration.

IPC restoration builds bitcoin-node and bitcoin-gui on Linux/macOS. Local C++
template getters return owned snapshots; consumers of the old const/reference
C++ signatures need recompilation. Existing wire methods retain their ordinals;
the missing fork methods and full options are additive. Core v32.1's incompatible
schema is not substituted. No consensus, database, RPC JSON or SV2 protocol
migration is required. See TASK-050 for failures and acceptance results.


## TASK-049 hosted acceptance follow-through

The SV2 branch is pushed. GitHub's account-level Actions restriction currently
rejects manual dispatch and prevents push-triggered runs; native Windows/Qt and
hosted release acceptance remain unverified. Local release checks include actual
application deployment/extraction. Packaging fixes are confined to this project
and do not modify dependency sources or introduce a data/protocol migration.

Project-owned macdeploy now resolves relative dependency paths from original
libraries/plugins and rewrites only bundle copies. Native macOS full-feature
source tests and extracted signed-app startup/PoW pass; Linux extracted-package
startup/PoW also passes. Release CI now verifies actual archives, adds macOS app
ZIPs and selects those as the canonical macOS update artifact, preserving CLI
tar downloads. Manifest schema is unchanged. Hosted CI, native MSVC/Qt, and
Windows release-archive runtime checks remain blocked by the Actions restriction.

Pre-release review follow-up: [TASK-037](tasks/TASK-037.md) tracks F1–F4 correctness fixes.
PR #44 remains draft. Existing local fixture results do not establish independent
CKPool interoperability or native Windows acceptance.

The 2026-11-02 decision supersedes preservation of the inherited IPC wire layout:
Core v32.1 is the single target contract (TASK-038). Existing IPC clients must
regenerate bindings and update calls; no parallel legacy socket is planned.
Purity consensus and in-process SV2 behavior remain project-owned. CKPool's
v31-era binding must be updated externally; its current layout is not the target.

## Core v32.1 IPC replacement (TASK-038, 2026-11-02)

This intentionally supersedes the historical TASK-050 ordinal-preservation
results above. Init.makeMining moves from @2 to @3, and old @2 explicitly fails.
Mining.createNewBlock @4 gains context/cooldown; @5 becomes checkBlock rather
than createNewBlock2. Core submitBlock, interrupt and both transaction lookups
are exposed. BlockTemplate exports structured coinbase and Core wait methods;
submitSolution @10 returns rejection details, while old @7 explicitly fails.
There is no alternate legacy socket and no additional Purity wire methods.

Bindings must be regenerated. In-process raw coinbase, coin-age metadata and
legacy template convenience calls remain project-owned and do not define wire
compatibility. RPC getblocktemplate keeps its external result and fee indexing
is adapted because Core IPC fee/sigop lists exclude coinbase. Block consensus,
ASERT, RDTS, witness commitments and transaction selection remain Purity rules.

The old libmultiprocess v5 worker failed to transport a deprecated-method
exception safely. Use the unmodified snapshot shipped in the fixed Core v32.1
archive instead. Only this project's integration and dependency recipes change;
no dependency source is patched. The schema contract check binds all five
schemas to the reference version independently of C++ binding annotations.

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

Attachment baseline predates 9461eee44d. Selectively adapt to be1821d9e7;
never overwrite existing review fixes or dependency source.

## Generic SV2 interoperability follow-up (TASK-039--046)

Corrections were committed independently, preserving Core v32.1 IPC, F1-F4,
Purity consensus and empty-tag defaults. Local Linux/macOS regression, disabled
builds and packages pass. A limited independently rebuilt external-pool regtest
also observed pool ACK, local block acceptance and second-node propagation.
See TASK-046 for initial failures, fixture timestamp correction and remaining
gates. External operator-owned materials are not vendored or committed.
Native Windows/hosted CI and broader independent acceptance remain open.

## TASK-047: Periodic SV2 work refresh

Replace per-mempool-change rebuilding with a monotonic configurable 30–60 second
refresh deadline (default 30). Keep immediate tip transitions, target changes,
acknowledgement gating and existing consensus/IPC contracts. Existing settings
need no migration. CLI/config/Qt changes require restart. Only project-owned code
and generic tests are involved; no external pool source is incorporated.
