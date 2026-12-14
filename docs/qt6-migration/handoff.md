# Qt 6 migration handoff

## Linux ARM64 release candidate · 2026-12-14 Melbourne

The local `e20bc5e72350` candidate passed the ARM64 glibc 2.28 release build, extracted CLI and daemon startup, Qt 6.8.4 GUI regtest, ELF hardening and ABI checks. Runtime tests used QEMU with a Cortex-A72 guest and disabled external networking. The new `verify-linux-arm64` job runs the pinned ELF checkers on the ARM64 archive using the compatible LIEF wheel and is required for publishing. The archive hash and check results are recorded in [validation.md](validation.md#linux-arm64-release-workflow-follow-up).

PR #143 is open on `463acd77ef9c`. Buildkite #346 remains the latest hosted run and is failed. The release workflow change is local. Native Linux ARM64 hardware, the hosted release workflow and independent Guix builds remain open.

## Linux x86_64 release candidate · 2026-12-14 Melbourne

The local manylinux glibc 2.28 candidate `e20bc5e72350` passed extracted-package hardening, symbol, GUI and wallet checks. It derives from PR #143 head `463acd77ef9c` with local changes to the Linux release workflow, the ELF library allowlist scoped to the GUI, and the xcb-util-cursor notice. The binary archive, matching application source archive, Qt source companion and GUI link map are recorded in [validation.md](validation.md#linux-x86_64-release-workflow-follow-up). The working-tree changes are local. Buildkite #346 remains the latest hosted run.

## Additional local acceptance · 2026-12-14 Melbourne

On PR #143 head `463acd77ef9c`, verified the application source archive, reproduced the Qt source companion from that archive and compared all 28 notice-directory files. The full legacy-wallet functional case passed locally with the same Berkeley DB 4.8.30 version and random seed as build 346. See [validation.md](validation.md#source-packaging-on-the-current-pr-head) for the hashes and test configuration.

The local Debian Bookworm no-wallet build also passed with Clang 16, static Qt 6.8.4 and a shared kernel library. CTest passed all 141 entries and the selected functional cases passed all ten invocations. Buildkite #346 is still the latest hosted run. See [validation.md](validation.md#debian-bookworm-no-wallet-depends-build) for the kernel smoke, tool versions and hardening results.

## Build 346 completed · 2026-12-14 Melbourne

[Build 346](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346) finished with 22 passing jobs and five failures on PR #143 head `463acd77ef9c`. The MinGW and macOS cross-builds, native macOS GUI, ARM64 Depends, lint and the full fuzz replay supply passing CI evidence for six of the seven failed build 344 jobs. The Linux x86_64 pinned job and both dedicated MSVC Qt jobs passed as well.

All five failures and their current disposition are recorded in [validation.md](validation.md#buildkite-346-final-results). The no-wallet image-prune and ASan QR fixes are local. Tidy remains blocked in the runner's credential setup. The MSan failure is in P2P block fetching. The previous-releases job failed in legacy wallet salvage with Depends BDB 4.8.30. The local wallet-test change reports the actual error. Both wallet variants passed with system BDB 5.3, and three standalone salvage checks passed with pinned BDB 4.8.30. Preserve the P2P and wallet behavior boundary in the migration plan when evaluating either failure.

The local GUI sanitizer suite also passed after disabling automatic update and broadcast requests in the test entry point. A slower test run had exposed a system libproxy leak during the update timer. The rerun exercised QR, loopback HTTPS and SOCKS5 with leak detection enabled.

## CI follow-up · 2026-12-12 Melbourne

The remote feature branch and PR #143 both point to `463acd77ef9ce7f38fba751549ec48fa1a777575`. The PR is open, ready for review and based on `master` at `57ff1915aef3`, which is already in the feature branch. The two commits after `1e6d8f5e2a7f` changed only the migration records. Work continues in an independent `feature/qt6-migration` worktree.

- [Build 345](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/345) was canceled as build 346 was created. Its no-wallet job failed before workflow execution on the agent's global Git config lock.
- [Build 346](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346) imported the 27 workflow jobs for the current PR head. The tidy job hit the same Git config lock. The no-wallet job progressed to container preparation and stopped when its Docker daemon was already pruning images. A local change to `ci/test/02_run_container.sh` lets the run continue after the optional image prune fails. The hosted no-wallet build and tests still need to run with this change.
- The [macOS ARM64 GUI job](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d94c-466c-8fac-479b924212c3) passed on build 346. The log records 157 passing CTest entries including the GUI suite, and 305 passing functional cases with 67 skipped.
- The [macOS x86_64 cross-build](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d93d-411c-8e33-b2f98eee31b0) also passed with pinned Qt 6.8.4. This job covers building and deploying the GUI. Native Intel runtime testing remains open.
- The [Windows x64 SV2 job](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d959-4631-b77a-125e3be5b95f) passed with static Qt 6.8.4. Both feature configurations built, and the enabled configuration passed GUI IPC, SV2 and DATUM functional tests.
- The [Windows x64 dynamic Qt job](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d962-4cff-a6f8-a0489225995b) passed. It passed the renderer setup that blocked build 343 and ran the Qt GUI CTest with dynamic Qt 6.8.4.
- The local Ubuntu 24.04 GUI sanitizer run uncovered an unsigned wrap in the vendored quirc histogram loop and an older Qt SOCKS5 refusal mapping. The local fixes passed the GUI suite with Qt 6.4.2 and Clang 21.1.8. See [validation.md](validation.md#ubuntu-2404-gui-sanitizer-regression).
- The build 344 `wallet_create_transaction` corpus passed a single-target replay in 27 minutes 46 seconds using the same compiler and sanitizers. The 217-target hosted fuzz job still needs a completed result. See [validation.md](validation.md#build-344-wallet-fuzz-replay).
- The Git config lock occurs before repository workflow commands. Have the Buildkite administrator check the shared agent account for a concurrent writer or stale lock. Test a writable Git config per job for the runner's credential setup and checkout, with the existing credential settings and a container-local config for Docker steps. Validate in a staged run before retrying the affected jobs. See [validation.md](validation.md#buildkite-345-and-346).

The five other jobs that failed on build 344 still need completed results on an updated candidate. Release acceptance also needs the same-revision platform, security, packaging and licensing evidence in [plan section 17](plan.md#17-acceptance-criteria).

## Original handoff snapshot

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
