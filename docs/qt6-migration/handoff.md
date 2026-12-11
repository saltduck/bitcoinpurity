# Qt 6 migration handoff

Snapshot taken 2026-12-12 in Melbourne. Implementation and CI follow-up are in progress. Release approval remains open.

## Resume point

- Repository [saltduck/bitcoinpurity](https://github.com/saltduck/bitcoinpurity), branch `feature/qt6-migration`, [PR #143](https://github.com/saltduck/bitcoinpurity/pull/143).
- Baseline `9669f2786d8fb7a7fbc889c549c3165ce9bf44bd`. Latest implementation commit [1e6d8f5e2a7fb49028b104da142f97b4b19e9dcf](https://github.com/saltduck/bitcoinpurity/commit/1e6d8f5e2a7fb49028b104da142f97b4b19e9dcf) includes all six follow-up commits. The handoff commit follows it and changes documentation only.
- Fetch the remote branch in a clean checkout. Use the following commands to identify the documentation commit and current PR head, which may advance independently.

```sh
git fetch origin refs/heads/feature/qt6-migration
git log -1 --format='%H %s' FETCH_HEAD -- docs/qt6-migration/handoff.md
git ls-remote origin refs/heads/feature/qt6-migration refs/pull/143/head
git status --short --branch
```

## Goal and release gates

Migrate Qt 5.15.19 directly to 6.8.4. [Plan section 17](plan.md#17-acceptance-criteria) is the full checklist. Keep release libraries and native tools pinned, support system Qt 6, retire obsolete Qt 5 infrastructure and keep headless builds Qt-free. Require Depends, Guix, MSVC static and dynamic, MinGW, native GUI runs, retained workflows, required Buildkite jobs, unit, functional, GUI and sanitizer suites. Preserve platform floors, wallet round trips, QSettings, HTTPS, TLS, proxy privacy, manifest verification, QR and camera support, DATUM and SV2. Preserve consensus, P2P and RPC behavior. Require security and symbol checks, packaging, licensing review, build documentation and matching unsigned hashes from independent Guix builds.

## Evidence carried forward

See [progress](progress.md) for phases and [validation](validation.md) for exact revisions and limitations. The records were partly reconstructed after a workspace change. Results on different commits cannot establish release readiness for the current head.

- Pinned Linux CTest passed 155/155 with both mining backends. Encrypted SQLite descriptor and legacy BDB wallet round trips passed. Linux GUI, settings, QR, injected frames and notification checks have individual records.
- Linux glibc 2.31 GUI smoke passed on x86_64 and AArch64. ARM32, RISC-V and both PowerPC64 variants passed historical cross-build and scan checks. Both Darwin builds passed, with native Cocoa smoke on Apple Silicon.
- Windows 11 x64 GUI smoke, MSVC dynamic and static tests, relocated Qt plugin loading, Schannel and PE checks have historical evidence. Each MSVC run skipped compilerbug_tests. Windows 10 and native Intel Mac runtime remain NOT RUN.
- Modified Qt recipient rebuild and static runtime marker passed on Windows. Earlier 21-notice checks and Linux 28-notice packaging evidence have different scopes. Host and Guix Qt source archives matched after normalization. Independent full release reproducibility remains open.

## Build 344 failures

[Build 344](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/344) failed on `e727a955d026`. All seven linked job logs were readable via API. Fixes below are in [build 345](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/345), running at the snapshot. No CI passes are inferred from local tests.

| Job and log | Diagnostic | Change and local evidence |
| --- | --- | --- |
| [Win64 cross][win] | `libcurl.a(libcurl_la-rand.o): undefined reference to BCryptGenRandom` | `978c1cc7c3` links bcrypt after static curl. MinGW link fixture passed. |
| [macOS cross][cross] | `qevent.h:156:13` inherited `m_reserved` shadowing under `-Werror,-Wshadow-field` | `46aedcdced` restored system framework treatment. Clang Darwin fixtures passed. |
| [Lint][lint] | `There were 1 failed tests in the lint-files.py lint test` | `da0a7864ce` fixed MSYS2 helper mode and script locales. File, locale and ShellCheck probes passed. |
| [ASan and integer][asan] | `qarraydata.h:132:69` changed signed `-8` to unsigned `18446744073709551608` | `e5f3f1b33a` scoped the sign-change suppression to the Qt header. A separate conversion still failed as expected. |
| [macOS native ARM64][mac] | `moc_sendcoinsdialog.cpp:294:47` cannot initialize `Qt::CheckState` from `int` | `7703e83cb9` uses toggled(bool). Pinned Linux moc and GUI CTest passed. |
| [Linux ARM64][arm] | `tool_purity_signet_miner.py --descriptors` reported unexpected stderr about 9 GB of block storage | `7703e83cb9` accepts only the exact Signet advisory when expecting empty stderr. Local reproduction and retest passed with unpruned history. |
| [Fuzzer][fuzz] | `step-8` and cleanup `step-10` reported `context deadline exceeded` after about 240 minutes | `ebd01cd174` queues wallet replay first and logs starts, durations and exits. Synthetic scheduling and failure propagation passed. Actual timeout resolution unverified. |

[win]: https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/344#01a264d3-07be-412e-9e85-6c418114ce71
[cross]: https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/344#01a264d3-07bf-4d06-a6eb-9e34cd2d032d
[lint]: https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/344#01a264d3-07c9-4f2c-a5c9-2b11e0668208
[asan]: https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/344#01a264d3-07c5-49df-bf48-4d78a299e422
[mac]: https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/344#01a264d3-07ca-4f2c-b286-4a550e3dad82
[arm]: https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/344#01a264d3-07c0-459f-b9b5-61a00f5749de
[fuzz]: https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/344#01a264d3-07c3-419f-840a-79610eb91296

## Working tree and next actions

1. The old local checkout at `ebd01cd174` had pre-existing transaction-count locking edits in `src/chain.h`, `src/qt/netwatch.cpp`, `src/rpc/blockchain.cpp`, `src/test/blockchain_tests.cpp`, `src/test/validation_chainstatemanager_tests.cpp`, `src/validation.cpp` and `test/functional/rpc_blockchain.py`. Their binary diff SHA-256 was `2fbd94669da7ac3ca096c3e16ec99504e7204f86fc056bf1cd269cc3950b6248`. All seven files already match the remote implementation commit byte for byte. Leave the original edits intact and do not reapply them. Untracked `attachments/` holds local inputs only. No credentials, bundles or raw logs belong in Git.
2. Verify the new cloud session has the network secret `BUILDKITE_API_TOKEN` restricted to `api.buildkite.com`. The current token includes `retry_builds`. Ask the owner to replace it with only `read_builds` and `read_build_logs`. Use GET only, never print secrets. Query `/v2/organizations/marvin-hong/pipelines/bitcoin-purity-ci-advanced/builds/345` and append `/jobs/{job_id}/log` with JSON Accept and gzip support. Check the actual PR SHA and any superseding build. A skipped workflow gives no test evidence.
3. Compare all seven jobs. In 344, 216 of 217 targets returned. Only `wallet_create_transaction` lacked a return record. The old runner printed buffered stderr after exit. Expiry messages do not establish causality. If the timeout repeats, capture worker timing, concurrency, qa-assets revision and corpus size, then replay the same corpus with identical sanitizers in isolation. Keep all targets and expiry protection.
4. Close the remaining validation matrix on one candidate. Arrange missing runtime hardware, physical camera and installer tests separately. The maintainer skipped Sandbox and has no Intel Mac or Windows 10 machine. Avoid installations on a host with real wallet data. Guix access was via the maintainer's Mac. Confirm free space and preserve link response files, notices and hashes before any cleanup. Compare unsigned artifacts from independent builders.
5. Use Chinese for the conversation. Keep the specification intact. This handoff authorizes the requested branch pushes only. Do not merge, sign, publish, change live agents or use production wallets. Record unexecuted checks as NOT RUN.
