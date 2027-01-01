# Implementation Task Index

## Numbering

Name a new task `TASK-YYYYMMDD-HHMM-NN`, for example `TASK-20261115-0930-01`:

- `YYYYMMDD-HHMM` is the UTC time of the first commit of the branch that adds
  the task, to the minute. For a branch that has commits,
  `TZ=UTC git log --reverse --format=%cd --date=format-local:%Y%m%d-%H%M master..HEAD | head -n 1`
  prints it; before the first commit, use the current UTC time.
- `NN` numbers the tasks of that branch, starting at `01`.

Branches developed in parallel then don't pick the same number, so merging
`master` into a long-lived branch doesn't require renumbering its tasks. Keep
the number when the branch is merged, and don't reuse it. A branch that splits
off another one and adds tasks of its own uses the time of its own first
commit (replace `master` with that branch in the command above).

Tasks numbered before this rule, `TASK-NNN` and `TASK-PS-NNN`, keep their
numbers.

## Tasks

- [TASK-20261223-0928-01: Post-quantum signatures, version 4 candidate (shared authorization)](TASK-20261223-0928-01.md)
- [TASK-20261223-0928-02: Post-quantum witness storage candidate](TASK-20261223-0928-02.md)
- [TASK-20261223-0928-03: Shared authorization regtest prototype](TASK-20261223-0928-03.md)
- [TASK-20261223-0928-04: Witness storage regtest prototype](TASK-20261223-0928-04.md)

- [TASK-20261222-0557-01: Post-quantum consensus specification and documents](TASK-20261222-0557-01.md)
- [TASK-20261222-0557-02: Vendor mldsa-native and wrap ML-DSA-65](TASK-20261222-0557-02.md)
- [TASK-20261222-0557-03: Pure-Python ML-DSA-65 for functional tests](TASK-20261222-0557-03.md)
- [TASK-20261222-0557-04: Activation height parameter and regtest option](TASK-20261222-0557-04.md)
- [TASK-20261222-0557-05: Interpreter rules, signature checker and signature cache](TASK-20261222-0557-05.md)
- [TASK-20261222-0557-06: Block validation, mempool activation boundary and reorganization](TASK-20261222-0557-06.md)
- [TASK-20261222-0557-07: Standardness of post-quantum witnesses](TASK-20261222-0557-07.md)
- [TASK-20261222-0557-08: Benchmarks and fuzz target](TASK-20261222-0557-08.md)
- [TASK-20261222-0557-09: Post-quantum signatures, version 3 design](TASK-20261222-0557-09.md)
- [TASK-20261222-0557-10: Implement version 3 of the post-quantum signature rules](TASK-20261222-0557-10.md)

- [TASK-20261231-0357-01: tidy CI job without include-what-you-use](TASK-20261231-0357-01.md)

- [TASK-20261230-1907-01: SRI Stratum V2 protocol libraries v1.14.0](TASK-20261230-1907-01.md)

- [TASK-20261226-0110-01: Purity Signet chain check of limited peers](TASK-20261226-0110-01.md)

- [TASK-20261225-0932-01: Block requests to limited peers after a headers message](TASK-20261225-0932-01.md)

- [TASK-20261222-0010-01: HTTP request completion deadline (Core #36204)](TASK-20261222-0010-01.md)

- [TASK-20261221-2344-01: Upgrade Cap'n Proto to 1.6.1](TASK-20261221-2344-01.md)

- [TASK-20261221-2329-01: IPC message contents in debug.log (Core #37036)](TASK-20261221-2329-01.md)

- [TASK-20261221-2330-01: Transaction deserialization limits (Core #36906)](TASK-20261221-2330-01.md)

- [TASK-20261217-1150-01: Test cross-compiled CI binaries on target systems](TASK-20261217-1150-01.md)

- [TASK-001: Baseline provenance, minimal C source, and conditional build](TASK-001.md)
- [TASK-002: Purity bridge, configuration, lifecycle, and refresh](TASK-002.md)
- [TASK-003: Stratum authorization and bounded public-port security](TASK-003.md)
- [TASK-004: Protocol, build, lifecycle, and external-miner verification](TASK-004.md)
- [TASK-005: Qt Settings parity and DATUM tab](TASK-005.md)
- [TASK-006: Runtime DATUM share-difficulty hot reload](TASK-006.md)
- [TASK-007: DATUM UPnP mapping and authentication default](TASK-007.md)
- [TASK-008: Qt DATUM mining status window](TASK-008.md)
- [TASK-009: DATUM payout and Coinbase hot configuration](TASK-009.md)
- [TASK-010: Qt left navigation and mining dashboard](TASK-010.md)
- [TASK-011: Mining dashboard data collection and calculations](TASK-011.md)
- [TASK-012: Mining dashboard Best Share](TASK-012.md)

- [TASK-013: Purity ASERT discovery service](TASK-013.md)

- [TASK-014: Validation and signed-manifest corrections](TASK-014.md)

- [TASK-015: Acceptance-time deep-reorg parking](TASK-015.md)

- [TASK-016: Defer active-chain manual parking and align tests](TASK-016.md)

- [TASK-017: Activate mainnet RDTS grandfather correction at 961637](TASK-017.md)

- [TASK-018: CoinStatsIndex cumulative overflow backport](TASK-018.md)

- [TASK-019: Standalone Core #34358 wallet removal fix](TASK-019.md)

- [TASK-020: Core #34451 UTXO statistics race fix](TASK-020.md)

- [TASK-021: Core #34908 UTXO statistics refactor](TASK-021.md)

- [TASK-022: Seven-day default maximum tip age](TASK-022.md)
  (includes minimum-chain-work test isolation from the changed default).

- [TASK-023: Activation-block mismatch DEBUG logging](TASK-023.md)

- [TASK-024: Unsigned mainnet package manifest generator](TASK-024.md)

- [TASK-025: Restrict mainnet DNS seeds to the Purity seed](TASK-025.md)

- [TASK-026: Replace mainnet fixed seeds with selected Purity nodes](TASK-026.md)

- [TASK-027: Node configuration default updates](TASK-027.md)

- [TASK-028: Set default automatic parking depth to 3](TASK-028.md)

- [TASK-029: Core #36665, #36667 and #36669 security backports](TASK-029.md)

- [TASK-030: Guix release manifest artifacts](TASK-030.md)

- [TASK-034: Headers presync ASERT difficulty check](TASK-034.md)
  (includes the default `./guix-build-<version>/output` artifact directory and
  identical upload-staging copies).

- [TASK-20261104-0605-01: DATUM public exposure and payout script hardening](TASK-20261104-0605-01.md)

- [TASK-035: Catch-up-aware deep-reorg parking](TASK-035.md)

- [TASK-036: Verified-only Purity peer preference](TASK-036.md)

- [TASK-20261130-0404-01: Conservative catch-up end](TASK-20261130-0404-01.md)

- [TASK-20261130-0404-02: SV2 miner sources without authentication](TASK-20261130-0404-02.md)

- [TASK-20261130-0404-03: SV2 miner connection limits](TASK-20261130-0404-03.md)

- [TASK-20261130-0404-04: DATUM authorization while the tracking table is full](TASK-20261130-0404-04.md)

- [TASK-20261130-0404-05: GitHub Actions workflow conventions](TASK-20261130-0404-05.md)

- [TASK-20261116-0125-01: Default RPC binding without IPv6](TASK-20261116-0125-01.md)

- [TASK-20261217-0043-01: Manual wallet transaction rebroadcast](TASK-20261217-0043-01.md)

## Purity Signet

- [TASK-PS-000: Baseline and requirement amendments](TASK-PS-000.md)
- [TASK-PS-001: Signet parameter configuration and isolation](TASK-PS-001.md)
- [TASK-PS-002: Height-aware signatures and Coinbase commitment](TASK-PS-002.md)
- [TASK-PS-003: Signet ASERT numeric compatibility](TASK-PS-003.md)
- [TASK-PS-004: Shared-magic P2P history and fork isolation](TASK-PS-004.md)
- [TASK-PS-005: Independent signing miner and RPCs](TASK-PS-005.md)
- [TASK-PS-006: Real parameters and first-block pin freeze](TASK-PS-006.md)
- [TASK-PS-007: Release and full acceptance](TASK-PS-007.md)
- [TASK-PS-008: Freeze H immediately before mining](TASK-PS-008.md)
- [TASK-PS-009: Miner runtime status logging](TASK-PS-009.md)
- [TASK-PS-010: English deployment guide](TASK-PS-010.md)
- [TASK-PS-011: Automatic miner signer failover](TASK-PS-011.md)

- [Purity Signet acceptance matrix](../purity-signet-acceptance.md)
- [Purity Signet operator procedure](../purity-signet-operations.md)
- [Purity Signet deployment guide](../purity-signet-deployment.md)

- [Signet complete source audit and Linux fuzz](../purity-signet-review.md)

- [Late-H implementation and final validation](../purity-signet-late-h-review.md)

## Embedded Stratum V2

- [TASK-048: Requirements, provenance and contracts](TASK-048.md)
- [TASK-031: Mining template and validation bridge](TASK-031.md) — implemented; unit and sanitizer checks pass.
- [TASK-032: Rust protocol gateway and lifecycle](TASK-032.md) — implemented; local pool/JDS acceptance passes.
- [TASK-033: Independent pool and V1 end-to-end acceptance](TASK-033.md) — Linux/macOS local chain passes.
- [TASK-051: Configuration, RPC and Qt integration](TASK-051.md) — implemented; Linux/macOS CLI/Qt verified.
- [TASK-049: Platform builds, fuzzing and release verification](TASK-049.md) — local builds/packages pass; hosted/native Windows CI blocked by account Actions restriction.
- [TASK-050: Restore optional IPC builds](TASK-050.md) — Linux/macOS daemon and GUI IPC runtime verified.

- [TASK-037: SV2 pre-release correctness and independent interoperability](TASK-037.md)

- [TASK-038: Align the IPC wire contract with Bitcoin Core v32.1](TASK-038.md)

- [TASK-039: Requirements and contracts](TASK-039.md)
- [TASK-040: Isolate Cargo artifacts](TASK-040.md)
- [TASK-041: Stage-aware diagnostics](TASK-041.md)
- [TASK-042: Reset reconnect backoff after confirmed work](TASK-042.md)
- [TASK-043: Encode negotiated extranonce as data](TASK-043.md)
- [TASK-044: Generic pool and miner tags](TASK-044.md)
- [TASK-045: Reply to unavailable subscriptions before closing](TASK-045.md)
- [TASK-046: Regression and interoperability evidence](TASK-046.md)

- [TASK-047: Configurable periodic SV2 job refresh](TASK-047.md)
