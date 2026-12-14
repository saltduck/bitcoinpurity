# Qt 6 migration validation — recovery record

## Linux ARM64 release workflow follow-up

The ARM64 release run uses local candidate `e20bc5e723501bfa451f0e7bdf508e74e6770185` and the release workflow image `quay.io/pypa/manylinux_2_28_aarch64@sha256:ad6bdfde3385d3777b359fa9a6e54a952336271dd0a96f428b62e09c9aaf853b`. The selected cloud machine is x86_64. Executed the ARM64 image filesystem under QEMU user mode 10.0.13 with PRoot `v5.1.107.105`. The guest reported `aarch64`, glibc 2.28 and GCC 14.2.1. The newer PRoot translated `statx` and `faccessat2` correctly. The distribution PRoot 5.1 had missed paths for the image's GCC and RPM modules.

Installed the workflow's RPM prerequisites, including the three XCB runtime packages and `perl-core`, and the pinned ARM64 wheels for CMake 3.31.6 and Ninja 1.11.1.4. The earlier Buildkite #346 ARM64 CI job's artifact list contains one job-result JSON file. The release binaries come from the local candidate build.

The ARM64 Depends build completed and cached the Qt 6.8.4 package `qt-6.8.4-634d64916aa.tar.gz` with SHA-256 `ad089e63ef26ff81d9268a25e65c2633d06e93ae48f807c5b5d4b776b891bc20`. The installed AArch64 `moc`, `rcc`, `uic` and `lrelease` each reported 6.8.4.

The initial release verification step cannot import the pinned LIEF 0.13.2 ARM64 wheel. Its `basic_ostringstream` constructor requires a libstdc++ symbol introduced at `GLIBCXX_3.4.26`. The pinned ARM64 image ships libstdc++.so.6.0.25. The same import failed with the CPython 3.9, 3.10 and 3.11 wheels. The workflow's ARM64 job still starts the extracted daemon, CLI and GUI. The `verify-linux-arm64` job downloads that same archive, confirms AArch64 ELF headers and runs both existing ELF checker scripts with the LIEF 0.13.2 x86_64 wheel in the pinned x86_64 manylinux image. Publishing requires this verification job to pass.

The new workflow verification shell passed Bash syntax and ShellCheck. The exact shell passed on an archive containing an AArch64 ELF fixture built with the ARM64 guest compiler. It rejected an x86_64 ELF fixture in an archive with the expected ARM64 filename. The network-disabled ARM64 guest also passed a loopback socket probe with the Cortex-A72 CPU selected.

| Release check | Result | Evidence |
| --- | --- | --- |
| Release build and package | PASS | GCC 14.2.1 built the `Release` configuration with static Qt 6.8.4, DATUM, SV2, SQLite, Berkeley DB, ZeroMQ and MiniUPnPc. All 569 Ninja steps completed. The extracted release contains three AArch64 executables and all 29 notice-directory files match the source. |
| Extracted daemon and CLI | PASS | Both version commands reported 1.3.1. The extracted daemon started in a temporary offline regtest directory. The extracted CLI retrieved the chain at height 0 and requested a clean shutdown. |
| Extracted GUI | PASS | `feature_ipc_gui.py` exited 0 using static Qt 6.8.4 and the `offscreen` plugin. It exercised `echoipc`, mined a block and verified the next block template. Startup and shutdown completed in the network-disabled Cortex-A72 guest. |
| ELF hardening and ABI | PASS | The new workflow shell ran `security-check.py` and `symbol-check.py` on all three extracted AArch64 executables. Highest required glibc symbols are `GLIBC_2.25` for `bitcoin-cli` and `GLIBC_2.28` for `bitcoind` and `bitcoin-qt`. Each uses `/lib/ld-linux-aarch64.so.1` and the Linux 3.7.0 ELF ABI note. No executable imports `GLIBC_PRIVATE` or has an ELF runtime search path. |

The archive `bitcoin-purity-1.3.1-aarch64-linux-gnu.tar.gz` has SHA-256 `5fdd5c94d5efa035020db7fe425fc837558f16ff5cc700827fab57358e8679a0`. The build and runtime use the source of `e20bc5e72350`. The revised ELF verification workflow was exercised locally on that archive. Native Linux ARM64 hardware and the hosted release workflow remain unverified. The remote branch and PR #143 still point to `463acd77ef9c`. Buildkite #346 remains the latest run and is failed.

## Linux x86_64 release workflow follow-up

Used the x86_64 manylinux image digest from `.github/workflows/release.yml`, `sha256:7b5703aadd717d6713068e4b088f2112377b303ca887904d560361a1d1e753ad`. Docker's VFS driver exhausted local storage while expanding the original 25 layers. Imported a flattened root filesystem from that same pinned image and restored its environment and entrypoint. The running container reported glibc 2.28 and GCC 14.2.1. CMake 3.31.6, Ninja 1.11.1.4 and LIEF 0.13.2 match the workflow pins.

- The original prerequisite list failed in OpenSSL 3.5.10 configuration because `IPC::Cmd` was missing. Installing that single module exposed the next missing core module, `Time::Piece`. Both Linux release jobs now install `perl-core`. The actual x86_64 container loaded both modules and built the Depends OpenSSL package. OpenSSL's pinned `NOTES-PERL.md` recommends `perl-core` for RPM-based distributions.
- The original CMake invocation next failed to find usable PkgConfig. On the pinned image, pkgconf 1.4.2 handles `--static --version` as a module-version query and exits 1. The two Linux release jobs now point CMake to a wrapper that handles the version probe and passes the other arguments through. Checked the wrapper's version response and compared its `--static --libs xcb-cursor` output against the unwrapped command. CMake found PkgConfig, static MiniUPnPc and Qt 6.8.4. Both Linux job definitions and their changed shell blocks parsed. The wrapper passed ShellCheck and the repository shell locale check.
- The first GUI link failed on `__truncxfhf2` from Qt Core. CMake had selected the system GCC 8 C compiler and the GCC 14 C++ compiler. The link map showed that it searched the GCC 8 runtime directory ahead of the GCC 14 archive, which provides that symbol. A minimal half-float program failed with the GCC 8 directory in its link search path and linked and ran with the selected GCC 14 runtime. Both Linux workflows now pass the C and C++ compiler paths from the manylinux environment. The fresh x86_64 configuration selected GCC 14.2.1 for both languages.
- The Bookworm binary contains symbols from xcb-util-cursor, a static Qt platform dependency added by the migration. Added its permission notice from the pinned 0.1.6 `COPYING` file and the Keith Packard copyright line retained in `cursor/load_cursor.c`. The resulting notice matches that source header's copyright and permission text. The existing package copy rules include it through their `*.txt` glob.
- The first linked archive built successfully and passed the ELF hardening scan. Its GUI failed the dependency check on `librt.so.1` and its runtime loader reported missing `libxkbcommon-x11.so.0`, `libxcb-icccm.so.4` and `libxcb-keysyms.so.1`. The link map attributes the realtime library to Qt's POSIX shared-memory implementation, which references `shm_open@@GLIBC_2.2.5`. A test with the glibc 2.28 static `librt.a` introduced `GLIBC_PRIVATE` imports, including `__shm_directory` and `errno`. The dependency check now accepts the system `librt.so.1` for `bitcoin-qt` only. The version, export and runtime-path checks still run. A positive check of the GUI and a negative check of the same ELF presented as `bitcoind` verified the scope of the dependency rule. The two Linux release jobs now install the three distro runtime packages needed by the extracted GUI in the verification image.

The final local candidate `e20bc5e723501bfa451f0e7bdf508e74e6770185` is based on PR head `463acd77ef9c` and contains this round's notice, workflow and checker fixes. The flattened image and runtime test retained glibc 2.28. AlmaLinux updated the glibc package revision from `el8_10.53` to `el8_10.55` while installing the static archive for the experiment. The packaged link uses the shared `librt.so.1`. Validation used the local manylinux build and the release workflow's archive assembly and verification steps.

- **PASS** for `security-check.py` and `symbol-check.py` on all three extracted executables, `bitcoind`, `bitcoin-cli` and `bitcoin-qt`. The GUI has no `GLIBC_PRIVATE` imports. The runtime loader resolved all dependencies in the verification image.
- **PASS** for the offline smoke test using the extracted packaged GUI. `feature_ipc_gui.py` exercised the GUI RPC path, generated a block and verified the mining template. The debug log reports static Qt 6.8.4 with the `offscreen` platform plugin. Both packaged daemon and CLI version commands passed. The packaged daemon created SQLite and Berkeley DB wallets in a temporary regtest directory and reported both formats correctly.
- **PASS** for the linked cursor notice and package contents. The final GUI map records the four selected xcb-util-cursor archive members `cursor`, `load_cursor`, `parse_cursor_file` and `shape_to_id`. It also records Qt's bundled HarfBuzz, libpng, PCRE2 and zlib archives and the OpenSSL archives, whose notices accompany the package. All 29 files in the extracted notice directory match the candidate source. The binary archive SHA-256 is `cc4d5edf0541cc1859ad3965dd9d6c15395769fe9a8ec9a578176369107db590`.
- **PASS** for the matching application source and Qt companion. Application source archive SHA-256 is `e51bcdf5139f38143a9888a333cd1c74db5526319a4a6ed21ad3a27d569e083c`. Reproduced the pinned Qt companion from the extracted application source. Both companion files have SHA-256 `071c27215dacff394f45875f5e30d9d9c5a5e4b558ea7a8522f98e7a818ef9f4`. The notice files in both extracted archives match byte for byte.

See the [Linux ARM64 follow-up](#linux-arm64-release-workflow-follow-up) for the later local release results. Independent Guix builds and release-runtime checks on other operating systems remain open.

## Source packaging on the current PR head

On 2026-12-14 Melbourne time, generated the application source distribution from a clean checkout of `463acd77ef9ce7f38fba751549ec48fa1a777575` with `contrib/guix/libexec/make_release_tarball.sh` and `REFERENCE_DATETIME=@1797030025`. The archive includes that Git revision in `GenerateBuildInfo.cmake`. Compared all 17 files in `depends/patches/qt`, the shared Qt 5 INI compatibility patch in the vcpkg overlay and all 28 files under `share/qt/notices`, including its README, byte for byte with the contents of the extracted application source archive. All matched. Application source archive SHA-256 is `4908e9422456d8a838363b0e55fadd98b984aea11b3dfe0f26d63de3d30cde4d`.

Ran `contrib/guix/libexec/qt-source-archive.mk` from the clean checkout using the Depends source cache and `SOURCE_DATE_EPOCH=1797030025`. Repeated from the extracted application source using only the six extracted companion inputs. The recipe verified every pinned Qt 6.8.4 input in both runs. The producer and recipient archives matched byte for byte with SHA-256 `3a8ea0b275f3512f56141e5802dd381d47f8dadc02a898a61c40c2083e87bfda`. This covers the source distribution and companion for the committed PR head on one host. The independent Guix binary comparison and final binary package notice verification remain open.

## Full local legacy wallet fixture with Berkeley DB 4.8.30

Built `bitcoind`, `bitcoin-cli` and `bitcoin-wallet` with the SHA-256-verified Berkeley DB 4.8.30 package used in build 346. Reused the local Ubuntu 24.04 GCC 13 Debug configuration with SQLite, `-g0 -O2 -funsigned-char` and `BOOST_MULTI_INDEX_ENABLE_SAFE_MODE`. The isolated container ran the patched `tool_wallet.py --legacy-wallet` against those binaries with the failing job's seed `4055533322767208549` and timeout factor 40. The full case passed with exit 0, including the daemon-created wallet salvage, both BDB endian variants, dump and restore, large records and comparison with the test framework's BDB parser. The local build excludes GUI and mining backends. Build 346 used the Ubuntu 22.04 GCC 11 Depends Debug build and the broader previous-releases test runner. Its original failure remains open pending the hosted rerun with diagnostic output.

## Debian Bookworm no-wallet Depends build

Built and installed from `463acd77ef9c` plus the local test and CI fixes in an isolated Debian 12 Bookworm container. Used the CI Depends settings `NO_WALLET=1 CC=clang-16 CXX='clang++-16 -stdlib=libc++'`, the usual CI LevelDB test patch, `RelWithDebInfo` and `WERROR=ON`. The configuration enforced Qt 6.8.4 and enabled the GUI, DATUM, SV2, reduced exports, the experimental chainstate executable and the shared kernel library. Wallet support was off. The pinned `lrelease`, `moc`, `rcc` and `uic` each reported 6.8.4.

- CTest passed **141/141** entries in 27.98 seconds using the CI qa-assets revision. `test_bitcoin-qt` ran against static Qt 6.8.4 with Debian Clang 16.0.6 and passed. The GUI results include SOCKS5, the four loopback HTTPS certificate cases and the artifact-verification cases.
- Seven selected functional scripts produced ten passing invocations in an isolated container. The cases covered configuration, SOCKS5 proxy behavior, initial header synchronization, both transport variants for P2P handshake, blockchain RPC and network RPC, and miscellaneous RPC. The functional run took 20 seconds.
- `bitcoin-chainstate` loaded genesis in a temporary datadir, reported active height 0 and exited 0. `readelf` found its shared `libbitcoinkernel.so` dependency and `nm` confirmed the library exports `kernel::Context`. The installed daemon and CLI had no Qt dynamic dependencies. The install did not contain a wallet tool.
- The project's `check-security` executable list passed with LIEF 0.13.2. The six targets were `bitcoind`, `bitcoin-qt`, `bitcoin-cli`, `bitcoin-tx`, `bitcoin-util` and `test_bitcoin`. An additional scan of the experimental `bitcoin-chainstate` executable reported `FORTIFY`. Its compile command includes `_FORTIFY_SOURCE=3`. The executable has no fortified libc imports and the shared kernel library has `__memcpy_chk`, `__memset_chk` and `__vsnprintf_chk`. The project maintenance target's executable list excludes this demo.

This local run covers the no-wallet configuration, its unit and GUI suites and the selected functional cases. The hosted pipeline with its full functional, benchmark and fuzz build targets, and the Guix release ABI checks remain open.

## Buildkite 346 final results

Verified on 2026-12-14 Melbourne time that [Build 346](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346) remains the latest Buildkite run for `feature/qt6-migration`. It belongs to PR #143 and head `463acd77ef9ce7f38fba751549ec48fa1a777575`. The 27 matrix jobs completed with 22 passes and five failures. The local follow-up changes are newer than this hosted run.

| Job | Result | Evidence |
| --- | --- | --- |
| [Win64 MinGW cross](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d93c-4d3d-a0d7-0ef053228db0) | PASS | Depends Qt 6.8.4 found, `bitcoin-qt.exe` linked and deploy completed. |
| [Linux ARM64](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d93e-477d-a233-4647fb632afa) and [Linux x86_64](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d939-4a22-941e-92d99e1657cd) pinned Depends | PASS | Both recorded 157 passing CTest entries and a passing functional summary. ARM64's `tool_purity_signet_miner.py --descriptors` passed. |
| [Fuzz](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d942-4d25-ba27-c822e9ae1461) | PASS | Same qa-assets revision `eb41c85cca75ac77eebf558bcd4ee0a63c68d4b6` as build 344. All 217 target completion records show exit 0. `wallet_create_transaction` finished in 4,609.9 s. |
| [Lint](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d94b-4cec-916e-e9c985cac4cf) and [MSVC static Qt](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d965-43d4-91fd-6b51202bf65d) | PASS | Lint reported all checks passed. The dedicated static Qt 6.8.4 job passed its GUI CTest. |
| [No wallet / libbitcoinkernel](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d934-41a9-8081-d82bfa52c148) | FAIL before compile | Concurrent Docker image prune returned exit 1. Container-script fix passes the local regression probe. |
| [Tidy](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d93b-42b3-be35-d9f2522ab2e4) | FAIL before workflow | Agent global Git config lock, exit 255. Runner bootstrap still needs the per-job config isolation. |
| [ASan / LSan / UBSan / integer](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d945-4a97-b95d-7fad6e5d83e8) | FAIL in GUI CTest | The old `qarraydata.h` diagnostic was superseded by `quirc/identify.c:300:15`, which decremented zero on loop exit. The local loop and SOCKS5 test fixes passed the system-Qt GUI sanitizer run. |
| [MSan](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d947-4b55-b04d-e7b53d4732c8) | FAIL in functional test | The v1 `p2p_node_network_limited.py` case timed out waiting for the tip. The debug log shows the header-based direct fetch path issuing a request below the limited peer's serving threshold and the peer disconnecting. The failing test and P2P implementation match `master` at `57ff1915aef3`. A local run with the same PRNG seed passed under ASan, which used a different instrumented build and timing. |
| [Previous releases Debug](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d948-47a9-ba10-d2d5a56eccd9) | FAIL in functional test | `tool_wallet.py --legacy-wallet` stopped at `bitcoin-wallet salvage` with exit 1, using Depends Berkeley DB 4.8.30. The old assertion shadowed the expected stderr and lost the tool's diagnostic. |

The v1 P2P case passed in [build 344's MSan job](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/344#01a264d3-07c6-4f04-af6a-65796357ece3). The legacy wallet tool case passed with Berkeley DB 4.8.30 in [build 344's previous-releases job](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/344#01a264d3-07c7-44b0-acbf-2a39ece8abd0) and in both pinned Linux jobs in build 346. These passes give comparison evidence for the two functional failures.

Locally rebuilt the daemon and CLI in the Ubuntu 24.04 Clang 21.1.8 ASan/UBSan/integer build and ran `p2p_node_network_limited.py --v1transport --randomseed=6084121590168338578` in an isolated container. The test passed in 32 seconds. In the hosted MSan failure, node 2 received headers and downloaded recent blocks, then the direct-fetch path requested older blocks, which the limited peer refused before disconnecting. The timeout followed that disconnect. The local result covers the existing regression test under ASan and leaves the hosted MSan failure open.

The local wallet test now reports the child process's exit status and actual stderr on failure. Its successful dump and restore checks expect the BDB wallet-ID warnings and format override warning where applicable, alongside the existing private-key dump warning. Tested the helper against successful output, an unexpected warning and a failing process with stderr. Ruff 0.5.5 passed on the changed test.

The full `tool_wallet.py --descriptors` case passed on the local Ubuntu 24.04 ASan/UBSan/integer build with system Berkeley DB 5.3. It exercised both SQLite and BDB dump and restore formats. The first run with the default timeout reached the large-record case before `sendall` exceeded the 60-second RPC read timeout. The retry used `--timeout-factor=4`, a fresh data directory and the same PRNG seed, and completed in approximately six minutes.

The full `tool_wallet.py --legacy-wallet` case also passed on that local build with `--timeout-factor=4` and PRNG seed `4055533322767208549`. It covered legacy salvage, BDB endian variants, dump and restore, large records, and comparison with the test framework's BDB parser. Build 346's previous-releases job used Depends Berkeley DB 4.8.30.

Built `bitcoin-wallet` separately against that pinned Berkeley DB 4.8.30 archive, verified its Depends SHA-256 and applied the Depends Clang/C++11 patch. The targeted Debug build used GCC 13 on Ubuntu 24.04 with `-g0 -O2 -funsigned-char` and `BOOST_MULTI_INDEX_ENABLE_SAFE_MODE`. Three temporary regtest legacy wallets passed `create`, `salvage` and `info`. All three retained BDB format and had a salvage backup. This exercises the failing tool subcommand with the pinned database. The hosted previous-releases fixture and its failure diagnostic still need a CI run.

In the local sanitizer CTest, all GUI assertions passed, then LeakSanitizer reported 543 bytes in 11 allocations inside the system libproxy backend. The backtraces lead to the automatic software-update timer, which can fire while a later GUI test runs a nested event loop. The test entry point now disables automatic update and broadcast requests through the existing arguments. This change applies to the GUI test binary. Rebuilt and reran the GUI suite with CI sanitizer settings and fresh Qt settings. The normal run and a CPU-limited run both reported 59 passes and two skips, with no leak report. The CPU-limited run lasted 86 seconds, exceeding both startup timer intervals. The QR image round trip, the HTTPS certificate cases and the SOCKS5 case passed.

The initial local CTest completed in 1,333.65 seconds with 155 of 156 entries passing. Its JUnit report lists only `test_bitcoin-qt` as failed, which passed in the two follow-up runs above. The official-package, software-update and broadcast core unit tests passed in the full run. This local Ubuntu 24.04 build used Clang 21.1.8, system Qt 6.4.2, BDB 5.3 and the CI sanitizer flags. To shorten the scratch rebuild, only the `test_bitcoin` harness objects used `-O0 -gline-tables-only`. Application and GUI targets kept the original compiler settings. `DIR_UNIT_TEST_DATA` pointed to the same qa-assets revision used by build 346. Hosted sanitizer acceptance is pending on a revision carrying the local fixes.

Checked the artifact lists for build 346's MinGW, Darwin cross, MSVC static and Linux x86_64 pinned jobs. The listed files are job-result JSON. Release binaries, linker inputs and unsigned package hashes still require a release build.

## Buildkite 345 and 346

On 2026-12-12 Melbourne time, `git ls-remote` and GitHub agreed on feature branch and PR head `463acd77ef9ce7f38fba751549ec48fa1a777575`. `git merge-base --is-ancestor origin/master HEAD` passed for `master` at `57ff1915aef3`. The original seven modified paths matched the feature branch byte for byte. Their original binary diff SHA-256 is still `2fbd94669da7ac3ca096c3e16ec99504e7204f86fc056bf1cd269cc3950b6248`.

| Check | Result | Evidence |
| --- | --- | --- |
| [Build 345](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/345), `1e6d8f5e2a7f` | CANCELED | No matrix payload has a completed pass. The [no-wallet job](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/345#01a26755-0883-45cc-b124-13f9a6450172) failed with exit 255 while enabling `credential.useHttpPath`. |
| [Build 346 importer](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-2a52-42a4-8e95-36f2cd7f4884), `463acd77ef9c` | PASS | The live PR-update importer pinned buildkite-gha v0.133.0 and uploaded 27 jobs using the PR event and `.github/workflows/ci.yml`. The alternate importer was excluded by its condition. |
| [Build 346 native macOS ARM64 GUI](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d94c-466c-8fac-479b924212c3) | PASS | AppleClang 21.0.0.21000401, `RelWithDebInfo`, pinned Qt 6.8.4 and SQLite. CTest passed 157/157 entries in 31.13 s, with `test_bitcoin-qt` passing in 10.11 s. The functional summary lists 305 passes, 67 skips and zero failures. This is the native CI configuration. |
| [Build 346 macOS x86_64 cross](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d93d-411c-8e33-b2f98eee31b0) | PASS for build and deploy | Clang 18.1.3, `RelWithDebInfo`, `HOST=x86_64-apple-darwin` and Depends Qt 6.8.4. The log shows links for `bitcoin-qt` and `test_bitcoin-qt`. The cross job disables test execution. |
| [Build 346 native Windows x64 SV2](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d959-4631-b77a-125e3be5b95f) | PASS | MSVC 19.44.35230.0, Release, static vcpkg Qt 6.8.4. The enabled configuration passed Cargo and miner unit tests, the GUI suite (61 passes, one skip including setup and cleanup), and GUI IPC, SV2 and DATUM functional tests. The disabled configuration found Qt 6.8.4 and linked `bitcoind.exe` and `bitcoin-qt.exe`. |
| [Build 346 native Windows x64 dynamic GUI](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d962-4cff-a6f8-a0489225995b) | PASS | MSVC 19.44.35230.0, Release, dynamic vcpkg Qt 6.8.4. The SVG renderer step finished and `test_bitcoin-qt` passed in 8.17 s. The vcpkg GUI test configuration explicitly checks that Schannel is active. |
| [Build 346 tidy](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d93b-42b3-be35-d9f2522ab2e4) | FAIL before workflow execution | Git could not acquire the lock for `/var/lib/buildkite-agent/.gitconfig`. The credential setup exited 255 before compilation. Builds 345 and 346 reported this path on agent instances `vmi3794797-2` and `vmi3794797-1`, respectively. |
| [Build 346 no-wallet/libbitcoinkernel](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/346#01a26756-d934-41a9-8081-d82bfa52c148) | FAIL before compilation | The Debian Bookworm CI image built. The existing network was handled, then `docker image prune --force --filter label=bitcoin-ci-test` returned `a prune operation is already running`. The job exited 1 before starting the project container. |
| Local CI shell change | PASS for regression probe | Ran the actual `ci/test/02_run_container.sh` with a stub Docker CLI and an isolated environment. On the original script, the concurrent prune exited 1 before starting the container. On the changed script, successful prune and concurrent prune both reached `03_test_script.sh` and cleaned up the container. A simulated Docker start failure propagated exit 17 and ran no test commands. `bash -n`, the repository shell locale check and the repository ShellCheck suite with 0.8.0 passed. Hosted validation is pending. |
| Agent Git config isolation | PASS for local control | With `GIT_CONFIG_GLOBAL` set to a temporary config that had a pre-existing lock, `git config --global credential.useHttpPath true` reproduced exit 255. The same command succeeded concurrently with distinct per-job config paths. The live agent was left untouched. |

The build 346 snapshot at 10:45 Melbourne time counted four passed jobs, two failures, eight running and thirteen scheduled. The aggregate failure corresponds to the two job failures above. All Buildkite requests were read-only. The release candidate still requires the native runtime floors, physical-camera and installer checks, and independent Guix artifact hashes, platform ABI checks and distribution review listed in the plan.

### Current PR source and Depends configuration checks

PASS on `463acd77ef9c` relative to current `master` at `57ff1915aef3`. A path-scoped Git diff found no migration changes in the consensus, proof-of-work, P2P, RPC, validation, node or wallet source paths reviewed, or in the official package signature verification and GUI network policy implementation. The non-Qt application source changes concern the updater's platform selection and MinGW static libcurl linkage. This is a source check. The functional and release-runtime gates remain open.

Queried each of the nine default Guix HOSTs with `make --no-print-directory -s -C depends HOST=<target> print-host_os print-packages print-native_packages print-qt_version print-native_qt_version print-qt_config_opts`. Both Qt packages resolve to 6.8.4 for every HOST. Every target enables HTTP, network proxy and SOCKS5. The generated TLS options preserve the baseline strategy:

| Guix targets | TLS options in the Qt recipe |
| --- | --- |
| x86_64-linux-gnu, aarch64-linux-gnu | Linked OpenSSL |
| arm-linux-gnueabihf, riscv64-linux-gnu, powerpc64-linux-gnu, powerpc64le-linux-gnu | OpenSSL, Schannel and SecureTransport disabled |
| x86_64-w64-mingw32 | Schannel |
| x86_64-apple-darwin, arm64-apple-darwin | SecureTransport |

This check evaluates recipes without compiling binaries or running TLS. The additional [upstream patch inventory](progress.md#additional-upstream-depends-adaptations-verified-on-the-current-pr-head) compares eight patch bodies after normalizing hunk offsets, trailing whitespace and updated issue links. The two Windows spinbox changes were confirmed in Qt Base source at `ed77a3ca9ef1bf5e33b6f32ea41110734fb14e88`.

### Ubuntu 24.04 GUI sanitizer regression

Built `test_bitcoin-qt` from a clean export of `463acd77ef9c` using Ubuntu 24.04, system Qt 6.4.2, Clang 21.1.8, `RelWithDebInfo` and the ASan CI sanitizer flags `address,float-divide-by-zero,integer,undefined`. DATUM, SQLite, BDB 5.3, ZeroMQ and USDT instrumentation were enabled. SV2 was disabled. The export includes the temporary LevelDB patch applied by `ci/test/03_test_script.sh`. Used the minimal Qt platform plugin and ran `ctest --test-dir /build -R '^test_bitcoin-qt$' --no-tests=error -V` with the CI ASan, LSan and UBSan settings.

- The current Qt suppression allowed the test to reach the QR image round trip. UBSan reported `0 - 1` in quirc's `while (length--)` after the final pixel. The bounded loop now runs exactly once per pixel and skips the decrement at zero. An earlier suppression-file control, using the same rebuilt binary and build 344's file from `e727a955d026`, still exited 8 at `qarraydata.h:132:69`.
- The next run exposed that Qt 6.4.2 reports `UnknownNetworkError` for the closed SOCKS5 fixture. Qt's HTTP channel omits the explicit proxy refusal mapping in versions [6.5.2](https://github.com/qt/qtbase/blob/v6.5.2/src/network/access/qhttpnetworkconnectionchannel.cpp) and earlier and adds it in [6.5.3](https://github.com/qt/qtbase/blob/v6.5.3/src/network/access/qhttpnetworkconnectionchannel.cpp). The test accepts either observed error before 6.5.3 and on macOS. The direct listener, failure and empty response assertions all run.
- With both local fixes, the GUI CTest passed in 6.23 s. Qt Test reported 59 passes including setup and cleanup, two skips (SV2 settings and the opt-in live manifest) and zero failures. The QR round trip, SOCKS5 privacy test and TLS backend check passed without sanitizer reports. The full sanitizer unit and functional matrix remains pending.

### Ubuntu 24.04 no-wallet GUI and kernel smoke

PASS on the same local source with Clang 21.1.8, system Qt 6.4.2 and Release mode. Configured with `BUILD_GUI=ON`, `WITH_QT_VERSION=6`, `ENABLE_WALLET=OFF`, `BUILD_SV2=OFF`, `BUILD_KERNEL_LIB=ON`, `BUILD_UTIL_CHAINSTATE=ON`, `BUILD_SHARED_LIBS=ON` and `REDUCE_EXPORTS=ON`. Built `test_bitcoin-qt` and `bitcoin-chainstate`. The GUI CTest passed in 0.50 s. `ldd` resolved the shared `libbitcoinkernel.so` and showed no Qt or missing libraries for `bitcoin-chainstate`.

Ran `bitcoin-chainstate "$datadir" </dev/null` in a network-disabled container. The first temporary fixture lacked the required `blocks` directory. With a fresh directory containing an empty `blocks` subdirectory, the executable loaded genesis, reported active height 0 and exited 0. The hosted job's Debian Bookworm, Clang 16 and pinned Depends configuration remains pending.

### Build 344 wallet fuzz replay

The [build 344 fuzz log](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/344#01a264d3-07c3-419f-840a-79610eb91296) records a 217-target replay with eight workers on Ubuntu 24.04, Clang 21.1.8 and `RelWithDebInfo`. It used qa-assets at `eb41c85cca75ac77eebf558bcd4ee0a63c68d4b6`. The log contains 216 return records, with `wallet_create_transaction` outstanding at the deadline. The historical output has no worker start records.

Extracted that target's 2,483 corpus files (7,918,644 bytes) from the recorded revision. From the corpus directory, the SHA-256 of the sorted `sha256sum` listing is `39abef98538edf9da0ef56feddf6905166574257d8c1541a2e1a55efcf508bde`.

Isolated replay PASS on a source export of `463acd77ef9c` with the CI LevelDB preprocessing change. Used Ubuntu 24.04 x86_64, Clang 21.1.8, `RelWithDebInfo` and `-DSANITIZERS=fuzzer,address,undefined,float-divide-by-zero,integer` with the same automatic-variable initialization flags as build 344. Ran `python3 test/fuzz/test_runner.py -j1 -l DEBUG --empty_min_time=60 /corpus wallet_create_transaction` in a network-disabled container against the exact corpus. The runner reported 1,665.9 s, exit 0. LibFuzzer reported 3,613 runs and a peak reported RSS of 746 MiB. Its slowest unit took 18 s. The isolated run did not reproduce the deadline. The 217-target, eight-worker hosted run remains the check for completion under CI load.

## Cloud handoff · 2026-12-12 Melbourne

| Check | Result | Scope |
| --- | --- | --- |
| Git branch and pull request head | PASS | Both refs returned `1e6d8f5e2a7fb49028b104da142f97b4b19e9dcf` before the documentation push. The seven original paths had zero differences against that commit. |
| Buildkite API | PASS for reads | GET build 344 and all seven failed job logs succeeded. The token includes `retry_builds`, so least privilege is outstanding. No write requests made to Buildkite. |
| Build 344 on `e727a955d026` | FAIL | [Per-job evidence and fixes](handoff.md#build-344-failures). Fuzzer ran 13:01:40–17:01:59 UTC on Dec 11. 216 return records for 217 selected targets. |
| Build 345 on `1e6d8f5e2a7f` | RUNNING at snapshot | No final result recorded. Local probes below cover individual fixes only. |
| Final release qualification on the handoff revision | NOT RUN | Repeat required platform, security, compatibility, licensing and independent Guix comparisons on a single candidate. |

Partial reconstruction from the chat. Earlier matrix entries and evidence must be reconciled with the previous validation log before release sign-off.

| Scope | Result | Evidence |
| --- | --- | --- |
| Candidate source recovery | PASS | Uploaded bundle SHA-256 d06ba1ddb2fea7326e270620b49fe19441a79a0337893e7b622a2a5a746979e1. git bundle verify passed. Standalone commit 8f6d423bccb2d5c45d5c95a32cda87fd98486a0d. Reconstructed migration-only tree via a temporary index and git write-tree: 45a026fe5aa7e25e84d655818640b8c5699f113a. |
| Existing changes preserved | PASS | git diff --binary on the seven original paths has SHA-256 2fbd94669da7ac3ca096c3e16ec99504e7204f86fc056bf1cd269cc3950b6248 before and after recovery. |
| Linux candidate 8f6d423bccb2 | PASS | Shared Qt 6.8.4, SQLite wallet, BDB/DATUM/SV2 off. Historical full CTest 155/155 (41.62 s). Opt-in live HTTPS check skipped inside the GUI suite. Six application executables passed ELF hardening. |
| Windows candidate and recipient | PASS | Maintainer reported complete exit=0 for the two-stage Guix build. Windows 11 Pro x64 build 26300 ran fe8b83b4faf7, reported Qt 6.8.4-recipient-test (static), plugin=windows and clean GUI exit with regtest height 0 and peer network disabled. Both ZIPs matched 21 notices each against their own source archives. |
| Darwin candidate 8f6d423bccb2 | PASS for packaging | Maintainer ran bash ~/Downloads/build-darwin-notices.sh. The remote result file reported complete exit=0 after sequential arm64-apple-darwin and x86_64-apple-darwin builds, manifest verification and notice checks. Intel log explicitly reports 21/21 for unsigned ZIP and tar.gz; the final successful stage confirms both checks for ARM64 as well. |
| Native Intel Mac and Windows 10 runtime | NOT RUN | No corresponding machine supplied. |

Recovery did not rerun platform tests. Independent reproducibility, distribution sign-off and full release acceptance remain open.

### Windows static Qt link inputs (historical Guix a0036c0131ef)

Recovered maintainer attachment qt6-win-a0036c0131ef-linklibs.txt (SHA-256 bb3d3a5cc96ef4dfa38d19a3b30475b5b9368aa1034dcb084164819f654f1f33). Parsed with Python shlex.split, deduplicated by filename and matched every libQt6Bundled archive to nonempty files under share/qt/notices. PASS for the following named archive coverage.

| Link input | Notice files |
| --- | --- |
| libQt6BundledLibpng.a | libpng.txt |
| libQt6BundledHarfbuzz.a | harfbuzz.txt |
| libQt6BundledPcre2.a | pcre2.txt, pcre2-sljit.txt |
| libQt6BundledZLIB.a | zlib.txt |

The response file also lists Qt Core, Gui, Widgets, Network, EntryPoint, the Windows and minimal platform plugins, modern Windows style and Schannel. It records linker inputs. It does not identify which archive members survived linking or enumerate third-party code compiled inside Qt modules. The later candidate ZIP passed notice fidelity checks in a separate run. Candidate 8f6d423bccb2 same-revision link-input comparison: NOT RUN. The maintainer confirmed the build directory containing linklibs.rsp was cleaned. No replacement build ran.

### Historical platform checks recovered from maintainer output

| Revision | Platform and configuration | Observed result |
| --- | --- | --- |
| ff4404c9cffb | Guix Linux x86_64 and AArch64, glibc 2.31 | PASS on each architecture: GUI RPC ready, regtest height 0, peer network disabled and GUI exit 0. AArch64 archive SHA-256 3c56387657cefad90e1da9bf89298da9836ad0905c9c009494a138845c4e5936. All seven release ELF headers identified AArch64. |
| ff4404c9cffb | Guix arm-linux-gnueabihf, riscv64-linux-gnu, powerpc64-linux-gnu and powerpc64le-linux-gnu | PASS for build and scan on all four targets (build=0 scan=0). Native runtime NOT RUN. |
| fbd50aaf2192 | Guix Darwin arm64 and x86_64 | PASS for both build and package check. ARM64 native Cocoa GUI PASS on macOS 27.2.1, regtest height 0, peer network disabled, exit 0. Intel native runtime NOT RUN. |
| a0036c0131ef | Guix Windows x64 release ZIP | SHA-256 830c147664c1366bf912aa9176452cdfa5eaead6005ca32b81cd2ae0e65dc5e0. PASS on six EXEs and the consensus DLL: DllCharacteristics 0x0160, HIGH_ENTROPY_VA, DYNAMIC_BASE and NX_COMPAT plus nonzero decoded DIR64 relocations for every image. |
| a0036c0131ef | MSVC x64 Release dynamic and static | Two CTest runs, 156 registered each, zero failures, compilerbug_tests skipped in each. Runtime durations 267.76 s and 247.69 s. Static CMakeCache confirms x64-windows-static and AppTests::tlsBackend passed. Dynamic relocation logs show Qt6Core.dll, platforms/qwindows.dll and tls/qschannelbackend.dll from the isolated directory; Schannel loaded and AppTests::tlsBackend passed. |
| 4ccd9f38293e | Guix MinGW LTO on Windows x64 | Build/check PASS after disk-space retry. Native Windows 11 Pro build 26300 GUI PASS, regtest height 0, peer network disabled, exit 0. |
| d00e3fd67c90 | Qt source companion | Host and Guix verification archives matched byte for byte at SHA-256 5aaaf44464d293164eb88c3e4b7d9f18b1da64b4f5843fc8af1665d2a80fa1d3. This checks the Qt source archive only. |

The entries above describe historical evidence; no platform test was executed to reconstruct this table.

### Official update verification and remaining release gates

Candidate 8f6d423bccb2 versus baseline 9669f2786d, source comparison PASS. Ran `git diff --exit-code 9669f2786d 8f6d423bccb2 -- src/kernel/official_packages.{cpp,h} src/qt/officialnetwork.{cpp,h} src/test/official_packages_tests.cpp` (Bash, exit 0). Also reviewed `git diff 9669f2786d 8f6d423bccb2 -- src/kernel/software_updates.cpp src/qt/softwareupdater.cpp`: changed hunks select the download platform and display the ABI on an unsupported target. The candidate still checks the manifest signature and supplies the signed expected size and SHA-256 to the verified download before committing the output file. This is source-equivalence evidence; live HTTPS execution was skipped in the restored candidate run.

| Gate | Scope still requiring evidence |
| --- | --- |
| Buildkite | Build 339 draft payloads NOT RUN. See [Buildkite 345 and 346](#buildkite-345-and-346) for current results. |
| Optional camera | Physical capture and decode require a supported camera and camera-enabled build. |
| Runtime floor | Native Intel Mac and Windows 10 checks remain NOT RUN. |
| Reproducibility | Independent unsigned artifact hashes for the same candidate and build inputs remain unverified. |
| Licensing | Same-revision Windows link inventory deferred following build-tree cleanup. Distribution review remains open. |

### Retained GitHub workflow configuration

Local structural check PASS for candidate 8f6d423bccb2. Parsed .github/workflows/{ci,release}.yml with Python 3 and PyYAML 6.0.3 BaseLoader. Verified that every job-level needs entry names an existing job, ran graphlib.TopologicalSorter.static_order() on each dependency graph, and checked every literal .github/scripts/ path exists. CI: 12 jobs and no job-level dependencies. Release: six jobs and four dependency edges. Both reference build-macos-qt.sh; release also references package-msvc-qt.cmake. Commands `bash -n .github/scripts/build-macos-qt.sh` and `git diff --exit-code 8f6d423bccb2 -- .github/workflows/ci.yml .github/workflows/release.yml` both exited 0. Hosted job execution and Buildkite results remain unverified.

PR #143 integrated head 59cb4e2de2d373895e435a1d3098baf1d71623d3. Read-only command: `gh pr view 143 --repo saltduck/bitcoinpurity --json headRefOid,statusCheckRollup`. All 27 wrapper checks and the aggregate reported SUCCESS. The PR was a draft. Every job in the CI workflow at this SHA requires !github.event.pull_request.draft. The supplied log shows runtime bootstrap and result upload, with no checkout, compile or test steps executed in that job. Build 339 does not validate the integrated head. Build URL: https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/339 . Build number 339; the REST API requested authentication for build metadata, so no build UUID was verified.

PR event check: GitHub recorded ready_for_review for #143 at 2026-12-10T10:36:06Z. Applied the repository's full-ci label after verifying its description and the workflow's labeled trigger. gh pr view confirmed a non-draft PR and the label. At the subsequent check the rollup and commit statuses still pointed only to draft build 339. No new build number or running test payload was observed.

Buildkite #340: NOT RUN. The supplied planner log checked out feature/qt6-migration at 59cb4e2de2d373895e435a1d3098baf1d71623d3; the build annotation classified the event as push and skipped CI because only master accepts push. The jobs in #339 were separately excluded by the draft condition. Native GitHub dispatch of ci.yml on feature/qt6-migration returned HTTP 422 (Actions disabled for this user). No new GitHub Actions run was created. Use a non-draft PR event or a Buildkite workflow_dispatch explicitly selecting ci.yml, then verify checkout, build and test logs.

Buildkite #341, PR head 59cb4e2de2d3. Filtered the GitHub commit check-runs API to details_url containing /341#. Snapshot: 17 failure, 5 in_progress, 5 queued. Earliest completed failures were macOS native Qt (91 s) and Linux no-wallet/libbitcoinkernel (209 s). Both reported exit 1 without GitHub annotations. Linux and native Windows failures also include SV2 jobs. Buildkite REST required authentication; the failing command and failure stage are not established from these summaries.

Build #341, head 59cb4e2de2d3. Linux no-wallet job: FAIL in buildkite-gha action runtime preparation. Copying mise into /var/lib/buildkite-agent/tmp returned ENOSPC; project build/test NOT RUN on that job. macOS ARM64 job: FAIL compiling Qt 6.8.4 Bootstrap with Xcode 27.2 and AppleClang 21.0.0. qyieldcpu.h:35 selected __yield without a declaration, failing qmalloc.cpp, qfloat16.cpp and qlogging.cpp. The native helper omitted the Qt upstream a76004f16fdc patch already applied by both Depends recipes.

Local remediation check: fetched src/corelib/thread/qyieldcpu.h from qt/qtbase commit ed77a3ca9ef1bf5e33b6f32ea41110734fb14e88 using gh api. Ran git apply -p2 with depends/patches/qt/fix-macos26-qyield.patch in a temporary qtbase repository. The resulting line 34 checks __builtin_arm_yield before __yield. bash -n .github/scripts/build-macos-qt.sh and git diff --check passed. Native Apple compiler verification of the fix: NOT RUN. This evidence covers only these two jobs.

Build #341 Linux agent v10614, maintainer measurement: df -h /var/lib/buildkite-agent/tmp reported /dev/vda1 mounted at /, 96G total, 96G used, 73M available (100%). df -i on the same path reported 11,450,020 free inodes (8% used). This corroborates ENOSPC during mise runtime preparation. No post-cleanup measurement or successful retry reported.

After the reported disk cleanup, GitHub check-runs for 59cb4e2de2d3 still showed only the completed failed build 341 no-wallet check (job 01a2623a-1bb8-4645-845d-91b43ccc3261). No retry result or post-cleanup disk measurement was observed.

Buildkite SV2 logs: macOS Qt Base compilation failed at qyieldcpu.h:35. Windows CMake ignored an extra ".8.4" argument and compared the required version 6 with the detected 6.8.4. The Windows SV2 configure commands now quote the complete Qt version definition. Native Windows SV2 enabled/disabled validation with the fix: NOT RUN. Native macOS SV2 validation with the Qt patch: NOT RUN.

### PowerShell reproduction of the SV2 version check

PASS for argument parsing on Linux x86_64 with PowerShell 7.4.19 and CMake 3.31.6. Ran the following in pwsh:

```powershell
python3 -c "import sys; print(sys.argv[1:])" -DREQUIRED_QT_VERSION=6.8.4
python3 -c "import sys; print(sys.argv[1:])" "-DREQUIRED_QT_VERSION=6.8.4"
cmake "-DREQUIRED_QT_VERSION=6.8.4" -P $env:PROBE
```

The first invocation produced two arguments, `-DREQUIRED_QT_VERSION=6` and `.8.4`. The second produced one argument, `-DREQUIRED_QT_VERSION=6.8.4`. The probe contained `message(STATUS "required=[${REQUIRED_QT_VERSION}]")` and printed `required=[6.8.4]`. Also ran both Windows SV2 configure command lines extracted from ci.yml through pwsh with an argv printer substituted for cmake. Both preserved the complete version and each semicolon-delimited vcpkg feature list as single arguments. Native MSVC validation of the workflow change remains NOT RUN.

### Linux headless build without Qt discovery

Verified the committed migration sources at `d8cb97d201427b6339860b519216da55858ac7bb` in a fresh Linux x86_64 directory. Exporting the commit excluded unrelated working-tree edits. Used Clang 19.1.7, CMake 3.31.6, Ninja and Debug mode. Reproduction from the repository root:

```bash
source /workspace/purity-tools/env.sh
d=$(mktemp -d)
mkdir "$d/src" "$d/data" "$d/tests"
git archive d8cb97d201 | tar -x -C "$d/src"
cmake -S "$d/src" -B "$d/build" -G Ninja \
  -DBUILD_GUI=OFF -DENABLE_WALLET=OFF -DBUILD_DATUM=OFF -DBUILD_SV2=OFF -DBUILD_TESTS=OFF \
  -DCMAKE_DISABLE_FIND_PACKAGE_Qt=ON -DCMAKE_DISABLE_FIND_PACKAGE_Qt5=ON -DCMAKE_DISABLE_FIND_PACKAGE_Qt6=ON \
  -DCMAKE_BUILD_TYPE=Debug '-DCMAKE_CXX_FLAGS_DEBUG=-O0 -g0'
cmake --build "$d/build" --target bitcoin-cli bitcoind -j4
for name in bitcoind bitcoin-cli; do
  readelf -d "$d/build/bin/$name"
  ldd "$d/build/bin/$name"
  "$d/build/bin/$name" -datadir="$d/data" -regtest -version
done
python3 "$d/build/test/functional/test_runner.py" --tmpdirprefix="$d/tests" -j2 p2p_ping.py rpc_getchaintips.py
```

PASS for configure, both binaries and both functional tests. CMake reported all three Qt discovery switches unused. Direct ELF dependencies and resolved transitive libraries contained no Qt and no unresolved libraries. Both executables reported v1.3.0. An initial `bitcoind -version` without a data-directory override hit the read-only default path; the runtime checks above used a fresh temporary data directory.

On the same headless build, `python3 "$d/build/test/functional/test_runner.py" --tmpdirprefix="$d/tests" -j3 feature_proxy.py rpc_blockchain.py rpc_net.py` passed all five invocations (21 s wall time): node proxy behavior, blockchain RPC over v1 and v2, and network RPC over v1 and v2. GUI HTTPS/proxy behavior requires its own test.

Upstream reference check at local commit `c2242a3bc3`: queried `gh api repos/bitcoin/bitcoin/pulls/{number}` for PRs 30997, 35709 and 37103 and the commits endpoint for 30997. Downloaded the raw files at the merge revisions recorded in progress.md using `gh api -H 'Accept: application/vnd.github.raw+json' "repos/bitcoin/bitcoin/contents/$path?ref=$sha"`. The Qt 6.8.4 metadata passed `cmp` against depends/packages/qt_details.mk. The missing-header patch passed `diff -Z` against depends/patches/qt/fix_missed_headers.patch. A regular diff showed trailing whitespace differences only.

### Depends cache invalidation

PASS on a clean temporary copy of the c2242a3bc3 Depends tree. For each row below, ran `make --no-print-directory -s HOST=aarch64-linux-gnu print-qt_build_id print-native_qt_build_id` from that copy. Changed one input at a time and restored the file before the next probe. No package build was requested.

| Temporary change | Target Qt ID | Native Qt tools ID |
| --- | --- | --- |
| Baseline | 7af228b1b95 | 37692151087 |
| qt_details.mk version 6.8.4 → 6.8.4-cache-probe | 7a01b19d5f3 | 897c4ced680 |
| qt_details.mk first Qt Base digest digit 5 → 0 | 8aad196567c | d06e74977e2 |
| Prefix the “Clang 21 complained” comment in fix_missed_headers.patch with “Test: ” | 424daa40e36 | db73c07e40d |
| Target qt.mk option -no-evdev → -evdev | de6030e2a86 | 37692151087 |
| Native native_qt.mk option -no-openssl → -openssl-linked | 4efd9eb61e7 | 6ec5ef6da54 |
| All inputs restored | 7af228b1b95 | 37692151087 |

Shared input changes invalidated both caches. The target-only option invalidated only target Qt. A native tool option invalidated both its own package and its dependent target.

### Linux system Qt probes (c2242a3bc3)

Used native x86_64 Debian 13 Qt 6.8.2 shared libraries and staged the matching development packages in a temporary prefix. Both probes below passed.

- TLS backend discovery. Compiled a small QCoreApplication linked to Qt6::Network using `cmake -S "$d/tls-probe" -B "$d/tls-probe/build" -G Ninja && cmake --build "$d/tls-probe/build" && "$d/tls-probe/build/tls_probe"`. QSslSocket::supportsSsl() returned true, availableBackends() returned cert-only and openssl, and activeBackend() returned openssl.
- Release version enforcement. With the same Qt prefix, ran `cmake -S "$d/src" -B "$d/exact-pin" -G Ninja -DBUILD_GUI=ON -DWITH_QT_VERSION=6 -DREQUIRED_QT_VERSION=6.8.4 -DBUILD_DATUM=OFF -DBUILD_SV2=OFF`. Configuration stopped with the expected “Qt 6.8.4 is required, found Qt 6.8.2.” The unpinned system-Qt configuration succeeded.

### Linux QSettings compatibility probe

PASS for a limited system-Qt round trip using Qt 5.15.15 → 6.8.2 → 5.15.15. Built a temporary Qt Widgets probe twice from the same source using Clang 19 C++17 and the respective Qt Core, Gui and Widgets headers and libraries. Used the minimal platform plugin and a fresh INI file at `状态/ui.ini`. Commands were `test5 init 状态/ui.ini`, `test6 read-rewrite 状态/ui.ini`, then `test5 read-rewrite 状态/ui.ini`. The writer used QWidget::saveGeometry and QHeaderView::saveState with the application's MainWindowGeometry and TransactionViewHeaderState keys. Both readers restored and rewrote the values, preserving window size 120×100, logical column 2 at visual index 0, column 1 width 83, and hidden column 3. This covers the widget serialization for those keys. The exact 5.15.19/6.8.4 application and wallet round trip remains unverified.

### System Qt 6 GUI build and network regression tests

Linux x86_64, Debian Qt 6.8.2 shared, Clang 19.1.7, CMake 3.31.6, Ninja. Built from a clean export of c2242a3bc3. SQLite wallet, QR encoding/decoding, Qt Multimedia camera support and GUI tests enabled; BDB, DATUM and SV2 disabled. Staged the matching Debian development packages, including qt6-base-dev, qt6-tools-dev, qt6-l10n-tools, qt6-multimedia-dev, libqrencode-dev and librsvg2-bin. Put the development prefix on CMAKE_PREFIX_PATH and its executables and plugins on PATH and QT_PLUGIN_PATH. Used the minimal platform plugin and isolated XDG directories. Commands after environment setup:

```bash
cmake -S "$d/src" -B "$d/build" -G Ninja -DBUILD_GUI=ON -DWITH_QT_VERSION=6 \
  -DBUILD_TESTS=ON -DBUILD_SV2=OFF -DBUILD_DATUM=OFF -DWITH_BDB=OFF \
  -DCMAKE_BUILD_TYPE=Debug '-DCMAKE_CXX_FLAGS_DEBUG=-O0 -g0' '-DCMAKE_C_FLAGS_DEBUG=-O0 -g0'
cmake --build "$d/build" -j4 --target test_bitcoin-qt bitcoin-qt
ctest --test-dir "$d/build" -R '^test_bitcoin-qt$' --no-tests=error --output-on-failure
XDG_CONFIG_HOME="$d/live-config" XDG_DATA_HOME="$d/live-data" \
  PURITY_TEST_LIVE_PACKAGE_MANIFEST=1 "$d/build/bin/test_bitcoin-qt"
```

| Test scope | Result and evidence |
| --- | --- |
| GUI binary and GUI test executable | PASS. Both linked. The GUI CTest passed in 2.34 s. |
| TLS peer verification | PASS. URITests::httpsCertificates accepted the trusted loopback certificate and rejected expired, wrong-host and untrusted fixtures. AppTests::tlsBackend passed. |
| GUI proxy privacy | PASS. officialNetworkPolicy, socks5Proxy and wizardProxySettings passed, covering credential randomization, SOCKS5 authentication, proxy-side destination lookup, no direct connection after proxy refusal, and configured network restrictions. |
| Redirects and artifact integrity | PASS. packageRedirectPolicy, boundedDownloads and the valid, truncated, wrong digest and cancelled verifiedArtifact rows passed. resumeLocalPackage passed. |
| Live official manifest | PASS. The default CTest skipped this opt-in row. A separate run explicitly enabled it and IntroTests::officialPackageHttps passed. The seven Qt Test classes in that invocation reported 50 passes including setup/cleanup, zero failures and zero skips. |
| QR | PASS for qrImageRoundTrip. ENABLE_QRSCAN_CAMERA was defined. Physical camera capture remains NOT RUN. |

Standalone GUI runtime: PASS with `QT_QPA_PLATFORM=offscreen`. Started `bitcoin-qt -regtest -datadir=<fresh-dir> -rpcport=<loopback-port> -listen=0 -networkactive=0 -server -splash=0` with synthetic regtest/settings.json selecting P2P sync. Using bitcoin-cli with the same data directory and port, getblockchaininfo returned regtest height 0, getnetworkinfo returned networkactive=false, and stop resulted in GUI exit 0. An earlier standalone invocation with the minimal platform aborted at GUIUtil::LoadFont because that test plugin lacks application font support. The offscreen invocation used a new directory.

Full system-Qt configuration: `cmake --build "$d/build" -j4` and `ctest --test-dir "$d/build" -j4 --output-on-failure --no-tests=error` both exited 0. CTest recorded 155/155 passed, 0 failed in 173.46 s, including official_packages_tests and the wallet suites.

ELF hardening: used the repository CI pin LIEF 0.13.2 under Python 3.11.18. Ran `"$d/lief-env/bin/python" "$d/src/contrib/devtools/security-check.py" "$d/build/bin"/{bitcoind,bitcoin-qt,bitcoin-cli,bitcoin-tx,bitcoin-util,bitcoin-wallet,test_bitcoin}`. Six Debug executables passed. bitcoin-tx failed the FORTIFY check in this -O0 build. For a separate Release configuration, ran `cmake -S "$d/src" -B "$d/tx-release" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TX=ON -DBUILD_GUI=OFF -DBUILD_TESTS=OFF -DBUILD_DATUM=OFF -DBUILD_SV2=OFF -DENABLE_WALLET=OFF`, built bitcoin-tx, and ran the same security-check.py on its executable. Release bitcoin-tx passed. No hardening option or check was changed.

### Non-ASCII preference value on downgrade

FAIL for the Linux distribution Qt libraries. Ran separate Qt 5.15.15 and Qt 6.8.2 processes using QSettings NativeFormat/UserScope, the same isolated XDG_CONFIG_HOME, and the Bitcoin Purity key `strDataDir`. Qt 5 wrote `测试/钱包-é`; Qt 6 read that value correctly and saved it. A fresh Qt 5 process read mojibake from the rewritten UTF-8 bytes. The test compares the actual QString, not the rendered file or filename. The application reads this key with toString() in src/qt/intro.cpp and writes a QString there and in src/qt/optionsmodel.cpp. A wrong saved path can cause a previous release to prompt for a data directory. No wallet file was used in this probe.

The pinned upstream sources corroborate the encoding difference. In src/corelib/io/qsettings.cpp, Qt 5.15.19 initializes iniCodec to null, and Qt 6.8.4's iniEscapedString uses QStringEncoder::Utf8 for ordinary text. Qt 6.8.4 documents the older reader's UTF-8 codec requirement. The observed failure concerns string values in INI-backed settings; the window/header QByteArray round trip above passed. Release acceptance for non-ASCII settings remains open.

Full default functional suite, same c2242a3bc3 Linux Debug build (SQLite wallet enabled, BDB/DATUM/SV2 off). Ran `python3 "$d/build/test/functional/test_runner.py" -j4 --tmpdirprefix="$d/functional" --resultsfile="$d/functional-results.csv"`. Exit 0 in 791 s. Excluding the CSV aggregate row, 307 of 372 invocations passed, 65 skipped, none failed. The skips comprise 52 BDB, five USDT, four previous-release, one DATUM, one Python ZMQ and two routable-address fixture checks. These results predate the bundled INI writer change.

### Exact-version INI downgrade and bundled Qt fix

Downloaded qtbase-everywhere-opensource-src-{5.15.19,6.8.4}.tar.xz from download.qt.io/archive/qt. Verified the project recipe SHA-256 values `51e91c73abacab81e64efd01bf95794e79c0e605ad80947a024769f0dd620a32` and `532dfbf3fa3cbc68fa37441ea9e81c5009da044eaecda78ffaeafd8bd125532f`. Built the two native Linux QtCore libraries with GCC. For Qt 5 configured a separate release build without GUI and generated the src Makefile with qmake, then ran `make -C src -j2 sub-corelib`. For Qt 6 used Ninja, `-DCMAKE_BUILD_TYPE=Release '-DCMAKE_CXX_FLAGS_RELEASE=-O0 -DNDEBUG' '-DCMAKE_C_FLAGS_RELEASE=-O0 -DNDEBUG' -DQT_BUILD_TESTS=OFF -DQT_BUILD_EXAMPLES=OFF -DFEATURE_gui=OFF -DFEATURE_widgets=OFF -DFEATURE_dbus=OFF -DFEATURE_icu=OFF -DFEATURE_glib=OFF` and built target Core. An initial Clang configuration failed compiling Bootstrap against the staged libc headers; the successful GCC build used a fresh directory and the system headers.

Built the same QCoreApplication probe against each library. Every operation was a fresh process. The Qt 5 seed used QSettings::IniFormat to save `strDataDir=测试/钱包-éF0-🐈.dat`, a QStringList with quoted/comma text and non-ASCII characters, and a QByteArray containing 00 01 cd ff. Each reader compared the values. Each rewrite changed only the integer nConfTarget and called sync().

| Library and operation | Result |
| --- | --- |
| Pristine Qt 5.15.19 seed → pristine Qt 6.8.4 rewrite → Qt 5.15.19 read | FAIL reproduced. The upgraded reader saw the original path; after an unrelated write, the downgraded reader returned mojibake. |
| Qt 5.15.19 seed → patched Qt 6.8.4 rewrite with BITCOIN_QT5_COMPATIBLE_INI=1 → Qt 5.15.19 rewrite → patched Qt 6.8.4 read | PASS. Both readers recovered the exact path, list and binary values, including the supplementary Unicode character and hex digit following é. All syncs returned NoError. |
| Patched Qt 6.8.4 seed without the opt-in → Qt 5.15.19 read | Expected mismatch. This confirms the library's default UTF-8 writer remains active for consumers without the flag. |

Ran `git apply --check` and GNU `patch -p1` on a clean pinned Qt Base source path, and compared the patched qsettings.cpp byte for byte with the one compiled. The Depends recipe lists the patch as a recipe input. The vcpkg Qt Base fetch includes the same patch, and `bash -n .github/scripts/build-macos-qt.sh` passed. The new pinned regression slot compiled against the system Qt headers. Rebuilt bitcoin-qt and test_bitcoin-qt with the updated application source against Debian Qt 6.8.2 and reran the GUI CTest with the live manifest enabled (PASS, 2.65 s). The pinned-only CTest slot was not executed in that system build. Running it in the fully linked pinned GUI and rebuilding the affected platform packages remain NOT RUN. Unpatched system Qt still has the demonstrated INI downgrade limitation.

### Payment URI frame compatibility

PASS at the serialization boundary between baseline 9669f2786d and migration f89833a574. Extracted the actual QDataStream writer statements, Frame enum and PaymentServer::readFrame implementation from each revision using git show. Built separate temporary Linux probes against QtCore 5.15.19 and 6.8.4 respectively with g++ -std=c++17 -fPIC, the corresponding include/library paths and rpath. Both used the application's Qt_4_0 stream version. Ran `wire5 write from5.bin`, `wire6 write from6.bin`, `wire5 read from6.bin`, `wire6 read from5.bin`, and `cmp from5.bin from6.bin`. The synthetic URI `bitcoin:?label=咖啡-é-🐈` produced identical 48-byte frames (SHA-256 81f5ab90bbea8a5ab1feb93251179216b9884ae529ef8f4ad3ac74dfd24f19cd). Each receiver decoded the exact string, consumed the whole frame and returned Incomplete without consuming bytes for all 48 shorter prefixes. The probes used QBuffer; desktop URI registration and interprocess socket delivery were outside this check.

### Recent receive request serialization

PASS for the payload stored via setAddressReceiveRequest. Built two temporary Linux C++20 probes against clean git archive exports of 9669f2786d and 76ac174d51, with the matching QtCore 5.15.19 and 6.8.4 include paths, libraries and rpaths. Each compiled the real qt/recentrequeststablemodel.h, qt/sendcoinsrecipient.h, streams.h and support/cleanse.cpp. Used the same DataStream insertion and extraction operators as RecentRequestsTableModel::addNewRequest. Ran `req5 write from5.bin`, `req6 write from6.bin`, `req6 read from5.bin`, `req5 read from6.bin` and `cmp from5.bin from6.bin`. Both readers verified both version fields, ID 42, Unix time 1700000000, synthetic address, amount 123456789 satoshis, label “咖啡-é”, message “收款 🐈”, merchant “商户” and a three-byte opaque request containing an embedded NUL. Both consumed the entire 79-byte record. The files matched at SHA-256 ccbcb2ed08a96a5fa28fed70568767a4fa6949574b26d1f387d9c40a72613fd2. This test used temporary files without opening a wallet database.

SQLite receive request persistence: PASS. In the isolated system-build source export, extended the existing TestLoadWallet fixture temporarily to use DatabaseFormat::SQLITE and the two 79-byte records verified above. Built with `cmake --build "$d/build" --target test_bitcoin -j4` and ran `test_bitcoin -t wallet_tests/QtReceiveRequestSQLiteRoundTrip --report_level=detailed` (9/9 assertions). The first open stored the Qt 5 record with SetAddressReceiveRequest. The second open checked the sole record from GetAddressReceiveRequests and replaced it at the same address and ID with the Qt 6 payload. The third open checked it again. Exported both recovered records; each had SHA-256 ccbcb2ed08a96a5fa28fed70568767a4fa6949574b26d1f387d9c40a72613fd2. Ran `LD_LIBRARY_PATH="$d/qt6-core-gcc/lib" req6 read reopened5.bin` and `LD_LIBRARY_PATH="$d/qt5-core-build/lib" req5 read reopened6.bin`; the readers reported 6.8.4 and 5.15.19 respectively and validated all fields. Restored the temporary source, rebuilt test_bitcoin and ran wallet_tests/LoadReceiveRequests (19/19 assertions). This exercises one migration-revision wallet engine and both Qt payload readers, without a GUI or BDB wallet.

### Encrypted SQLite wallet across application revisions

PASS on Linux x86_64 for baseline daemon → migrated GUI → baseline daemon. Built bitcoind from a clean export of 9669f2786d with `cmake -S "$t/src" -B "$t/build" -G Ninja -DBUILD_GUI=OFF -DBUILD_TESTS=OFF -DBUILD_DATUM=OFF -DBUILD_SV2=OFF -DENABLE_WALLET=ON -DWITH_SQLITE=ON -DWITH_BDB=OFF -DCMAKE_BUILD_TYPE=Debug '-DCMAKE_CXX_FLAGS_DEBUG=-O0 -g0'`, followed by `cmake --build "$t/build" --target bitcoind bitcoin-cli -j4`. The migrated GUI contained the f89833a574 application changes and used Debian Qt 6.8.2 with the offscreen platform. All three launches used the same isolated Unicode data directory, -regtest, -listen=0, -networkactive=0, -server and -fallbackfee=0.0002. The driver checked networkactive=false after each start and exit 0 after each RPC stop. An initial harness setup prepopulated the data directory and triggered the baseline confirmation guard. Restarted with a fresh empty directory; no guard was disabled.

1. Baseline: createwallet with descriptors=true, a synthetic passphrase and a non-ASCII wallet name. Checked format=sqlite, unlocked, generated a labeled address, mined 105 regtest blocks and created a funded PSBT for 1.25 coins. Unloaded the wallet.
2. Migration: loaded the wallet, checked height 105, locked state and original Unicode label. Changed the passphrase, unlocked, signed the baseline PSBT with walletprocesspsbt, finalized and broadcast it locally, then mined one block. Checked one confirmation, changed the address label, captured balances, used backupwallet to make a Unicode-named backup, and unloaded.
3. Downgrade: checked height 106. Tested both loadwallet on the original and restorewallet from the backup under a different Unicode name. Both reported locked SQLite descriptor wallets, rejected the old passphrase with RPC error -14 and accepted the new one. Both retained the new label, exact balances and confirmed transaction. Both generated a fresh address and signed a newly funded PSBT. No reindex, rescan command or database migration was requested.

The baseline process here was headless. This verifies the wallet engine downgrade and operations through the migrated GUI's RPC server. Qt 5 GUI rendering, BDB compatibility and a round trip between fully pinned release GUIs remain separate checks.

### Berkeley DB 4.8 encrypted legacy wallet

Used the same baseline and migrated source exports as the encrypted SQLite check. Fetched db-4.8.30.NC.tar.gz from the Oracle URL pinned in depends/packages/bdb.mk. Before extraction, sha256sum -c verified 12edc0df75bf9abd7f82f821795bcee50f42cb2e5f76a6a281b85732798364ef. Applied depends/patches/bdb/clang_cxx_11.patch with patch -p1. From build_unix, ran:

```sh
../dist/configure --prefix="$d/bdb48" --enable-cxx --disable-shared --disable-replication CFLAGS="-O2 -fPIC -Wno-error=implicit-int -Wno-error=implicit-function-declaration" CXXFLAGS="-O2 -fPIC"
make -j6 libdb_cxx-4.8.a libdb-4.8.a
make install_include install_lib
```

For each existing Debug build (baseline bitcoind and migrated bitcoin-qt), enabled the static library with the following commands, where b is the export's parent directory and target is the corresponding binary:

```sh
cmake -S "$b/src" -B "$b/build" -DWITH_BDB=ON -DBerkeleyDB_INCLUDE_DIR="$d/bdb48/include" -DBerkeleyDB_LIBRARY_RELEASE="$d/bdb48/lib/libdb_cxx-4.8.a"
cmake --build "$b/build" --target "$target" -j6
```

Both configurations found Berkeley DB 4.8.30 and reported legacy wallets ON. In two baseline-only setup attempts, mining to the newly created encrypted legacy wallet followed by walletcreatefundedpsbt returned RPC -4 (insufficient funds), including with an explicitly owned legacy address. The migration GUI had not opened these wallets. The underlying baseline behavior is unresolved.

PASS for the cross-version sequence with an explicit baseline unloadwallet/loadwallet immediately after encrypted wallet creation. Ran `QT_QPA_PLATFORM=offscreen python3 "$w/cross.py"` with fresh isolated XDG directories. Used the SQLite RPC sequence above with descriptors=false, -addresstype=legacy and -changetype=legacy. Baseline checked format=bdb and address ownership before mining. The migrated system Qt 6.8.2 GUI signed and confirmed the baseline PSBT, changed the passphrase and label and backed up the wallet. After downgrade, both the original and restored backup reported format=bdb, descriptors=false and locked state, preserved balances, labels and confirmed history, rejected the previous passphrase and signed new funded PSBTs after unlocking. All three processes shut down with exit 0. Pinned GUI-to-GUI coverage remains outstanding.

### First funding of a newly encrypted legacy wallet

Reproduced independently on baseline bitcoind (9669f2786d) and the migrated Linux GUI (system Qt 6.8.2) using the BDB-enabled binaries above. Ran `python3 "$w/check.py"` and `QT_QPA_PLATFORM=offscreen python3 "$n/check.py"` on separate empty regtest chains with P2P disabled. Each run used three new wallets in sequence. RPC sequence per wallet: createwallet with descriptors=false, optionally unloadwallet/loadwallet immediately, walletpassphrase if encrypted, getnewaddress with address_type=legacy, assert getaddressinfo.ismine, generatetoaddress 105, getwalletinfo. Both processes exited 0 and returned the same observations:

| Legacy wallet | birthtime before mining | Last processed height | txcount | Mature balance |
| --- | --- | ---: | ---: | ---: |
| Created encrypted | absent | 105 | 0 | 0 |
| Created encrypted and reopened before mining | present after reopening | 210 | 105 | 250 |
| Created unencrypted | present from creation | 315 | 105 | 125 |

Each wallet mined at a different starting height on its run's chain. The latter two balances reflect different subsidy intervals. Source inspection explains the first row: CreateWallet creates a blank wallet before encrypting and generating its legacy keys. The wallet caches the first key time during CWallet::Create, before key generation. AddWallet connects the key-time notifier after generation. The cached wallet birth time remains UNKNOWN_TIME; blockConnected updates the last processed height and returns at the birthday check before scanning transactions. Reopening reads the persisted first-key time. The test reopened before mining and does not establish recovery of previously missed transactions. `git diff 9669f2786d HEAD -- src/wallet` was empty. First funding without reopening: FAIL on both revisions.

### Recovery of the missed legacy wallet transactions

PASS on baseline bitcoind and the migrated Qt 6.8.2 GUI with Berkeley DB 4.8.30. Ran `python3 "$w/check.py" bitcoind` and `QT_QPA_PLATFORM=offscreen python3 "$w/check.py" bitcoin-qt` with separate fresh regtest data directories and peer networking disabled. Each run created an encrypted legacy wallet and mined 105 blocks to its legacy address. getwalletinfo showed height 105, zero transactions and zero mature balance before and after unloadwallet/loadwallet. An initial baseline rescanblockchain attempt while locked returned RPC -13. In the passing runs, walletpassphrase with the synthetic passphrase and a 60-second timeout followed by rescanblockchain 0 105 returned start_height=0 and stop_height=105. Checked gettransaction for each block's coinbase txid against the wallet and confirmed all 105 had positive confirmations. Both wallets still reported 105 transactions and 250 mature regtest coins after a second unload/load. Both processes exited 0. This used complete local block data.

### Fixed-version Linux GUI runtime builds for wallet compatibility

The existing 5.15.19 and 6.8.4 exact-version probes linked QtCore only. Started fresh, separate QtBase GUI builds using the verified source trees. The 6.8.4 source includes the migration's opt-in QSettings compatibility patch. Both configure stages completed. These shared builds target the offscreen GUI wallet tests. The QtTools source archives for 5.15.19 and 6.8.4 passed the corresponding Depends SHA-256 checks (2694af886130d63b8a42bcd138f4035fd8108273ebd16781f87300da352f1aa6 and c6030ea66d7be1ca7e3b40578beb35b0f4ff4014277d8e051d3219759f6ab399).

```sh
# From a new build directory b5
"$d/qtbase-everywhere-src-5.15.19/configure" -opensource -confirm-license -prefix "$b5/install" -release -nomake examples -nomake tests -no-opengl -no-icu -no-glib -no-dbus -no-xcb -no-pch -openssl-runtime
make -j4 sub-src

cmake -S "$d/qtbase-everywhere-src-6.8.4" -B "$b6" -G Ninja -DCMAKE_C_COMPILER=/usr/bin/gcc -DCMAKE_CXX_COMPILER=/usr/bin/g++ -DCMAKE_INSTALL_PREFIX="$b6/install" -DCMAKE_BUILD_TYPE=Release '-DCMAKE_CXX_FLAGS_RELEASE=-O1 -DNDEBUG' -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF -DFEATURE_gui=ON -DFEATURE_widgets=ON -DFEATURE_xcb=OFF -DFEATURE_opengl=OFF -DFEATURE_dbus=OFF -DFEATURE_vulkan=OFF
cmake --build "$b6" --target Widgets Network QOffscreenIntegrationPlugin -j2
```

Both QtBase builds completed. Installed Qt 5 with `make -C "$b5" -j4 install`. Built the 5.15.19 QtTools lrelease, lupdate and lconvert subdirectories directly after the makefile generator tried to configure optional QtTools tests without TestLib. These tests were not run. The 6.8.4 QtTools configure initially stopped at optional LLVM discovery and then XKB discovery. Disabled the optional WrapLibClang lookup for Linguist and used the same XKB development prefix as the QtBase build. Built `cmake --build "$b6/qttools" --target lrelease -j1`; both lrelease binaries reported their expected version. Also built the Qt 6 QTlsBackendOpenSSLPlugin target.

The pinned application builds used these commands with the staged dependency prefixes. For Qt 5 the initial build-tree package lookup failed. The installed Qt 5 prefix resolved it. For Qt 6 generation initially waited on uic, then succeeded once that tool linked.

```sh
cmake -S "$t/src" -B "$t/build" -U 'Qt5*_DIR' -DBUILD_GUI=ON -DWITH_QT_VERSION=5 -DQt5_DIR="$b5/install/lib/cmake/Qt5" -DWITH_DBUS=OFF
cmake --build "$t/build" --target bitcoin-qt -j3
cmake -S "$d/src" -B "$b6/app" -G Ninja -DQt6_DIR="$b6/lib/cmake/Qt6" -DQt6LinguistTools_DIR="$b6/qttools/lib/cmake/Qt6LinguistTools" -DREQUIRED_QT_VERSION=6.8.4 -DBUILD_GUI=ON -DWITH_QT_VERSION=6 -DWITH_DBUS=OFF -DWITH_QRSCAN_CAMERA=OFF -DBUILD_TESTS=OFF -DBUILD_SV2=OFF -DBUILD_DATUM=OFF -DWITH_BDB=ON -DBerkeleyDB_INCLUDE_DIR="$d/bdb48/include" -DBerkeleyDB_LIBRARY_RELEASE="$d/bdb48/lib/libdb_cxx-4.8.a" -DCMAKE_BUILD_TYPE=Debug '-DCMAKE_CXX_FLAGS_DEBUG=-O0 -g0'
cmake --build "$b6/app" --target bitcoin-qt -j5
```

**PASS for both encrypted wallet formats on Linux x86_64.** Ran `bash "$d/run-pinned-format.sh" sqlite` and `bash "$d/run-pinned-format.sh" bdb` in separate temporary regtest directories with peer networking disabled. Each ran the three-stage encrypted wallet RPC sequence described above, this time using bitcoin-qt for all three launches. Before any wallet operations, the driver checked /proc/PID/maps for the expected QtCore, Gui, Widgets and Network shared objects with full version suffixes and the matching offscreen platform plugin. The Qt 5 application was built from 9669f2786d; the Qt 6 application used the migration export with the f89833a574 GUI changes. Executable SHA-256 values were ddba029b948d2673ee96dd94cbca770a10b0939a3802d68a74e62a1e768ebc52 and dac0be5c6fda0a19482280230c7816036fc0ff1fc257bf6e6740818473b33139 respectively.

Both 5.15.19 wallets generated funded PSBTs. The encrypted BDB setup reopened the wallet before funding. The 6.8.4 GUI signed, broadcast and confirmed each transaction, changed the label and passphrase, and backed up each wallet. After downgrade the 5.15.19 GUI opened each original wallet and restored each backup under another Unicode name. Original and restored wallets retained balances, confirmed history and labels, rejected the old passphrase, accepted the new one, and signed fresh PSBTs. All six application launches stopped via RPC and exited 0 without requiring a reindex, resynchronization or wallet database migration. This exercises real GUI processes through RPC, with no manual interaction, using local shared builds. Published-release-to-release verification remains NOT RUN here.

**PASS for widget state across the exact versions.** Compiled settings-probe/probe.cpp against the new Qt Widgets headers and libraries. Ran `probe5 init`, `probe6 read-rewrite`, then `probe5 read-rewrite` on the same 状态/ui.ini file, with each version's offscreen plugin and the migration INI compatibility switch enabled for Qt 6. The widget remained 120 × 100; header section 2 remained first, section 1 remained 83 pixels wide, and section 3 remained hidden. All three invocations exited 0.

### Explicit input, change and binary PSBT across pinned GUIs

PASS for encrypted SQLite and Berkeley DB wallets. Ran `bash "$d/run-controlled-format.sh" sqlite` and `bash "$d/run-controlled-format.sh" bdb` using the same isolated application configurations as the pinned GUI round trip. The Qt 5.15.19 wallet had at least two available UTXOs. Selected exactly one outpoint from listunspent and called walletcreatefundedpsbt with that input, one 1.25-coin recipient, add_inputs=false, changeAddress from getrawchangeaddress, and changePosition=1. Wrote the decoded binary PSBT to 交易-é.psbt and reopened it at the Qt 6.8.4 stage. Checked the sole input outpoint, both output addresses and ordering, and exact input amount = outputs + fee with decimal arithmetic before export, after import, after signing/finalization and after downgrade. Qt 6 broadcast on isolated regtest and mined one confirmation. In the downgraded Qt 5 original and restored backup, listunspent reported output 1 as spendable at the specified change address. All six GUI processes exited 0. This tests explicit wallet coin selection and file payload interoperability through RPC; the interactive coin-control dialog and PSBT file chooser remain NOT RUN in this check.

### Legacy GUI proxy settings across the pinned versions

PASS on Linux for both startup orders. Ran `bash "$d/run-proxy.sh" qt5first` (5.15.19 → 6.8.4 → 5.15.19) and `bash "$d/run-proxy.sh" qt6first` (6.8.4 → 5.15.19 → 6.8.4), each with its own temporary directory. Seeded the [General] section of Bitcoin/Bitcoin-Qt-regtest.ini with fUseProxy=true, addrProxy=127.0.0.1:19441, fUseSeparateProxyTor=true and addrSeparateProxyTor=127.0.0.1:19442. All launches used -regtest -listen=0 -networkactive=0, with no proxy command-line override. Checked each GUI's actual Qt libraries and platform plugin in /proc/PID/maps. Each getnetworkinfo reported the first endpoint for IPv4 and IPv6, the second for onion, and proxy_randomize_credentials=true for all three. After each clean exit the network-specific settings.json retained both endpoints as proxy and onion; the four imported legacy INI keys were absent. This verifies preference migration, effective configuration and persistence. The sequence did not send traffic or interact with the options dialog.

### Display unit stored as a custom QVariant

PASS for BTC, mBTC, uBTC and SAT on the pinned Linux builds. Compiled separate temporary C++20 probes against each application's qt/bitcoinunits.h and linked its bitcoinqt archive using its Ninja GUI link dependencies. The probe used the application's Qt 5 stream-operator registration or Qt 6 metatype registration and wrote DisplayBitcoinUnit with QSettings::IniFormat and QVariant::fromValue. For each enum value 0 through 3 ran both version orders (5/6/5 and 6/5/6). Invocations were `unitN - first.ini value`, `unitM first.ini second.ini value`, and `unitN second.ini third.ini value` with a fresh output file each time, the matching Qt library path and the migration INI compatibility switch. Checked isValid(), the exact BitcoinUnit metatype ID within the reader, canConvert, the recovered enum and QSettings status. All 24 invocations exited 0. Each reader recovered the intended unit from the other writer. The two writers produced different INI byte sequences for each value; this result establishes typed read/write compatibility. The initial probe link omitted the application main object's translation symbol and did not run. Retaining a temporary copy of that object with its entry point renamed resolved the harness linkage.

### Recent receive requests across pinned GUI wallet models

PASS for SQLite and BDB. Built two temporary test executables by compiling each revision's recentrequeststablemodel.cpp with an observation/test hook at the end of its constructor, using its compile_commands.json entry, and linking that object with the original GUI link dependencies. The hook invoked the existing addNewRequest(SendCoinsRecipient) and model data accessors. The storage, deserialization and table-model implementations were unchanged. Ran `bash "$p/run.sh" sqlite` and `bash "$p/run.sh" bdb` against fresh synthetic wallets in separate regtest directories with peer networking disabled.

For each format the 5.15.19 GUI created a wallet and generated its receiving address. On a subsequent load the model was empty and stored the first request. On upgrade the 6.8.4 model loaded that request and added another. On downgrade the 5.15.19 model loaded both. Checked row counts, IDs 1 and 2, address, valid dates, Unicode labels and messages, exact amounts 1234567 and 2469134 satoshis from the amount role, and nonempty formatted amounts. Verified the loaded Qt libraries and offscreen plugin on each launch; all eight processes exited 0. This covers the model used by the receive dialog. Mouse interaction and visual layout were not exercised.

### Pinned Qt 6.8.4 Linux GUI regression suite

PASS on the migration application export with f89833a574 GUI changes, Clang 19 Debug, SQLite and BDB enabled, and DBus, camera, DATUM and SV2 disabled. Built Qt Test and the minimal platform plugin in the existing patched QtBase build, then configured and built the GUI tests:

```sh
cmake --build "$b" --target Test QMinimalIntegrationPlugin -j4
cmake -S "$d/src" -B "$b/app" -DBUILD_TESTS=ON -DBUILD_GUI_TESTS=ON -DQt6Test_DIR="$b/lib/cmake/Qt6Test"
cmake --build "$b/app" --target test_bitcoin-qt -j4
PURITY_TEST_LIVE_PACKAGE_MANIFEST=1 ctest --test-dir "$b/app" -R '^test_bitcoin-qt$' --no-tests=error -V
```

Used fresh temporary XDG configuration, data, runtime and cache directories, QT_QPA_PLATFORM=minimal, QT_PLUGIN_PATH pointing to the pinned plugins, and LD_LIBRARY_PATH beginning with the pinned library directory. Verified with ldd that Core, Gui, Widgets, Network and Test resolved to that build. The single CTest entry passed in 2.28 seconds. Qt Test reported 51 passes across seven suites (including setup and cleanup), zero failures and zero skips. The log includes PASS for OptionTests::legacyIniEncoding, AppTests::tlsBackend, URITests::socks5Proxy and wizardProxySettings, and IntroTests::officialPackageHttps with the live signed-manifest check enabled. The CTest filter selected only the GUI executable.

### Full CTest run with pinned Qt and both wallet engines

PASS for all 154 registered CTest entries in the Linux x86_64 Debug configuration above. Built all default targets with `cmake --build "$b/app" -j4`. Using fresh XDG directories and the same pinned library and plugin paths as the GUI check, ran `PURITY_TEST_LIVE_PACKAGE_MANIFEST=1 ctest --test-dir "$b/app" -j4 --no-tests=error --output-on-failure --output-junit "$w/results.xml"`. Elapsed test time was 96.67 s. Parsed the JUnit XML: 154 entries with status run, zero failures, zero disabled and zero skipped. Entries included test_bitcoin-qt, walletload_tests, wallet_tests, psbt_wallet_tests and coinselector_tests. CMakeCache.txt confirmed REQUIRED_QT_VERSION=6.8.4, BUILD_TESTS=ON, BUILD_GUI_TESTS=ON, WITH_BDB=ON and WITH_SQLITE=ON. DATUM, SV2 and camera were disabled in this configuration. The Python functional suite is separate from CTest.

### Previously skipped Berkeley DB functional cases

PASS for all 52 named invocations that the earlier SQLite-only run skipped with the reason "BDB has not been compiled." The pinned Linux Debug build's test/config.ini reported USE_BDB=true and USE_SQLITE=true. Extracted the 52 unique names and variants from the earlier runner log and used an anchored regex alternation of the escaped full names as FILTER. Ran:

```sh
python3 "$b/app/test/functional/test_runner.py" -j4 --filter="$FILTER" --tmpdirprefix="$w" --resultsfile="$w/results.csv"
cmake -S "$d/src" -B "$b/app" -DBUILD_WALLET_TOOL=ON
cmake --build "$b/app" --target bitcoin-wallet -j4
python3 "$b/app/test/functional/test_runner.py" -j3 --filter='^tool_wallet\.py --legacy-wallet' --tmpdirprefix="$w" --resultsfile="$w/tool.csv"
export PREVIOUS_RELEASES_DIR="$w/releases"
python3 test/get_previous_releases.py -b -t "$PREVIOUS_RELEASES_DIR" v0.15.2 v0.16.3 v0.17.2 v0.18.1 v0.19.1 v0.20.1 v0.21.0 v22.0 v23.0 v24.0.1 v25.0
python3 "$b/app/test/functional/test_runner.py" -j3 --filter='^wallet_(upgradewallet|inactive_hdchains|backwards_compatibility)\.py --legacy-wallet$' --tmpdirprefix="$w" --resultsfile="$w/old.csv"
```

Initial run: 46 passed, six skipped (87 seconds). All three wallet-tool variants passed after building bitcoin-wallet, including the read-only and swapped-endian BDB checks. The release helper verified all eleven Linux x86_64 archive checksums. The backwards compatibility, inactive HD chains and wallet upgrade tests passed against their upstream Bitcoin Core fixtures. Merged the three runner CSVs by full test invocation, excluding ALL rows, and compared their names to the selection: 52 passed, zero skipped, zero failures. This was a targeted functional run. Published Bitcoin Purity GUI release-to-release testing remains separate.

### Published Purity v1.3.1 Linux GUI versus the migration build

GitHub's latest published release on 2026-12-11 was v1.3.1; the tag's depends/packages/qt.mk pins Qt 5.15.19. Downloaded the unmodified Linux x86_64 release and SHA256SUMS with `gh release download v1.3.1 -R saltduck/bitcoinpurity -p bitcoinpurity-1.3.1-x86_64-linux-gnu.tar.gz -p SHA256SUMS`. Checked the manifest and archive against the release API asset digests, then checked the archive against its manifest entry. Archive SHA-256: 43b1de5c49bdfda0dfe431c209fc9f7306f5ec1e3c4a6602ffb9f9d0286f2a3e. Manifest SHA-256: 1fdb0b2e2413f874ca7650203967fb749fd9851543feaadde19a316ab781ec29.

SQLite PASS: ran the three-stage encrypted wallet sequence with the unpacked v1.3.1 bitcoin-qt for creation and downgrade, and the local pinned Qt 6.8.4 GUI for migration. The release's minimal platform requires the enable_fonts option to load application fonts; used QT_QPA_PLATFORM=minimal:enable_fonts:fontconfig. Verified the running release executable path and its "Qt 5.15.19 (static), plugin=minimal" log. All three GUI processes exited 0. The migrated wallet signed and confirmed the PSBT, changed the passphrase and Unicode label, and created a backup. The released GUI subsequently loaded the original and restored the backup; both retained the balance and confirmed history, enforced the changed passphrase, and signed a fresh PSBT.

BDB round trip NOT RUN for this release artifact. The initial createwallet with descriptors=false returned RPC -4, "Compiled without bdb support (required for legacy wallets)". This is distinct from the BDB-enabled developer build already tested. A published Qt 6 Purity release artifact is still needed to verify a published-to-published migration.

### ELF checks on the local Qt 6.8.4 Release build

Built a fresh Linux x86_64 Clang 19 Release configuration from the same migration export as the pinned GUI tests. Used their Qt/BDB paths and Qt version pin, WITH_SQLITE=ON, WITH_BDB=ON, BUILD_GUI=ON, BUILD_TX=ON, BUILD_UTIL=ON, BUILD_WALLET_TOOL=ON and BUILD_TESTS=OFF. DBus, camera, DATUM and SV2 were off. Used `cmake --build "$w" --target bitcoind bitcoin-qt bitcoin-cli bitcoin-tx bitcoin-util bitcoin-wallet -j5`. Configured Python3_EXECUTABLE to the isolated Python with CI-pinned LIEF 0.13.2.

* PASS: `cmake --build "$w" --target check-security` exited 0 for all six executables with the repository checks unchanged. Includes PIE, NX, RELRO, canary, separate code, the x86 control-flow probe and the repository FORTIFY rule.
* FAIL for this local configuration: `cmake --build "$w" --target check-symbols` reported unsupported imports (including GLIBC_2.34 and GLIBC_2.38), disallowed exports and an assertion on the build-tree RUNPATH of bitcoind. Ran symbol-check.py separately on each of the six executables; each exited 1. The GUI also depends on shared Qt libraries outside the release allowlist. These host-linked binaries do not satisfy release ABI policy. Final Guix artifact checks remain open.
* Published v1.3.1 comparison: the same symbol-check.py passed all six checksummed release executables. security-check.py reported CONTROL_FLOW failure on all six stripped executables. Its named main lookup cannot establish the check on these files. Independently used `readelf -h`, `objdump -d` and `readelf -Wr` to follow the x86_64 ELF entry point, identify the address loaded into RDI before the call through the __libc_start_main relocation, and inspect the four bytes at that address. All six began with f3 0f 1e fa (endbr64). This corroborates that single instruction; the official script result on the stripped package remains a failure.

### Native GUI build guide configuration examples

Reviewed the active Linux, BSD and macOS build guides against CMakeLists.txt. WITH_QT_VERSION still defaults to 5, so a fresh native GUI configure needs both -DBUILD_GUI=ON and -DWITH_QT_VERSION=6. The macOS SQLite and UPnP examples omitted the selector. The Linux package instructions now present both flags together. Checked the Rust 1.96.0 prerequisite against src/sv2/CMakeLists.txt and src/sv2/rust-toolchain.toml and the rustup installation command against the CI workflow.

On Linux, a fresh Ninja configure with the two GUI flags found the staged system Qt 6.8.2, then stopped at the missing Cargo dependency. Disabling SV2 next exposed a missing jansson.h for DATUM. Ran `cmake -S "$d/src" -B "$w" -DBUILD_GUI=ON -DWITH_QT_VERSION=6 -DBUILD_SV2=OFF -DBUILD_DATUM=OFF` in the staged Linux dependency environment: configure and generation passed and reported GUI ON (Qt 6). This verifies the system-Qt selector. Native macOS and a default-feature Linux build were not run in this check.

### DATUM mining with the pinned Qt GUI

Linux x86_64, Clang 19 Debug, Qt 6.8.4, SQLite and BDB enabled. Downloaded and extracted the Debian trixie development and runtime packages for libcurl (8.14.1), Jansson (2.14) and libsodium (1.0.18) into a temporary dependency prefix p. Added p to CMAKE_PREFIX_PATH and its lib/x86_64-linux-gnu to LD_LIBRARY_PATH. Ran:

```sh
cmake -S "$d/src" -B "$b/app" -DBUILD_DATUM=ON -DBUILD_SV2=OFF -DCURL_LIBRARY_RELEASE="$p/lib/x86_64-linux-gnu/libcurl.so" -DCURL_INCLUDE_DIR="$p/include/x86_64-linux-gnu"
cmake --build "$b/app" --target test_bitcoin-qt bitcoind -j4
bash "$b/run-pinned-gui-ctest.sh"
python3 "$b/app/test/functional/test_runner.py" -j1 feature_datum.py --tmpdirprefix="$w" --resultsfile="$w/datum.csv"
```

The prior pinned GUI CTest harness selected test_bitcoin-qt, verified the Qt libraries and enabled the live signed manifest check. PASS in 2.18 s. Eight mining-page test methods passed, covering fractional share work, hashrate calculations, windows and resets, visibility/history, axis units, network hashrate and estimated chance, best-share formatting and share/block labels. The SV2 settings and credential-masking method explicitly SKIPPED because SV2 was disabled. The separate DATUM regtest functional test passed in 50 s. These results apply to DATUM-enabled, SV2-disabled binaries.

### Linux Qt 6.8.4 with both embedded mining backends

Used the preceding Clang 19 Debug GUI build, SQLite, Berkeley DB and DATUM dependency prefix. Installed rustc, cargo and rust-std 1.96.0 for x86_64-unknown-linux-gnu under a temporary prefix after checking all three archives against depends/packages/native_rust.mk. Verified the pinned Stratum archive and all 115 registry crates against depends/packages/sv2_crates.mk, then staged the directory source under w. Added the pinned toolchain bin directory to PATH. Ran:

```sh
cmake -S "$d/src" -B "$b/app" -DBUILD_SV2=ON -DBUILD_DATUM=ON -DSV2_VENDOR_DIR="$w" -DSV2_CARGO="$w/toolchain/bin/cargo" -DSV2_RUSTC="$w/toolchain/bin/rustc"
cmake --build "$b/app" --target test_bitcoin-qt bitcoind -j4
bash "$b/run-pinned-gui-ctest.sh"
cp -R "$d/src/src/sv2" "$w/pool-src"
(cd "$w/pool-src" && CARGO_HOME="$b/app/src/sv2/cargo-home" CARGO_TARGET_DIR="$w/pool-build" cargo build --offline --release --features test-pool --bin purity-sv2-test-pool)
cmake "-DEXPECTED=$d/src/src/sv2/Cargo.lock" "-DACTUAL=$w/pool-src/Cargo.lock" -P "$d/src/src/sv2/check-vendored-lock.cmake"
export SV2_TEST_POOL="$w/pool-build/release/purity-sv2-test-pool"
python3 "$b/app/test/functional/test_runner.py" -j1 feature_sv2.py --tmpdirprefix="$w" --resultsfile="$w/offline-results.csv"
```

The standard sv2_test_pool target attempted an online Git fetch into a read-only Cargo home. It failed before compiling the fixture. The isolated offline fixture above passed the repository lock comparison and supplied the functional test. The Qt CTest passed in 2.27 s with all nine mining-page methods passing, including sv2SettingsValidateAndMaskCredentials. The default SV2 loopback functional test passed in 101 s.

The two Unix CI extranonce variants and DATUM also passed with both backends compiled. Each SV2 variant used an independent regtest directory and port seed. DATUM completed in 50 s.

```sh
for size in 12 32; do
  python3 "$d/src/test/functional/feature_sv2.py" --configfile="$b/app/test/config.ini" --cachedir="$w/cache-$size" --tmpdir="$w/sv2-$size" --portseed="$((730+size))" --extranonce-size="$size" --coinbase-tags
done
python3 "$b/app/test/functional/test_runner.py" -j1 feature_datum.py --tmpdirprefix="$w" --resultsfile="$w/both-datum.csv"
```

Full CTest, same Linux x86_64 Qt 6.8.4 Debug configuration with both DATUM and SV2 enabled, SQLite and BDB enabled, camera disabled. Used the pinned Qt libraries and minimal platform plugin, a fresh set of XDG directories and the staged DATUM runtime libraries. Ran:

```sh
cmake --build "$b/app" -j4
PURITY_TEST_LIVE_PACKAGE_MANIFEST=1 ctest --test-dir "$b/app" -j4 --no-tests=error --output-on-failure --output-junit "$w/results.xml"
```

Both commands exited 0. The JUnit report recorded 155 tests with status run, zero failures, zero skipped and zero disabled. Wall time was 84.17 s. The registered tests included datum_c_tests and test_bitcoin-qt. The three SV2 Python functional cases are recorded separately above.

### Functional cases skipped for unavailable previous releases

On the pinned Linux Qt 6.8.4 Debug build with SQLite, BDB, DATUM and SV2 enabled, reused the verified upstream release directory from the BDB run. Selected the four invocations recorded as skipped for missing previous releases in the earlier default suite.

```sh
export PREVIOUS_RELEASES_DIR="$(cat "$b/current-bdb-functional")/releases"
python3 "$b/app/test/functional/test_runner.py" -j3 --previous-releases --filter='^(wallet_backwards_compatibility.py --descriptors|mempool_compatibility.py|feature_unsupported_utxo_db.py|wallet_migration.py)$' --tmpdirprefix="$w" --resultsfile="$w/results.csv"
python3 test/get_previous_releases.py -b -t "$PREVIOUS_RELEASES_DIR" v0.14.3 v28.0
python3 "$b/app/test/functional/test_runner.py" -j2 --previous-releases --filter='^(feature_unsupported_utxo_db.py|wallet_migration.py)$' --tmpdirprefix="$w" --resultsfile="$w/retry.csv"
```

The first run passed descriptor wallet backwards compatibility (8 s) and mempool compatibility (2 s). The UTXO and wallet migration tests stopped at fixture setup because v0.14.3 and v28.0 were missing. The release helper fetched and verified both upstream archives. The retry passed the unsupported UTXO database case (3 s) and wallet migration (31 s). All four selected invocations now have passing results. These functional fixtures are upstream Bitcoin Core releases.

### ZeroMQ functional notifications

Linux x86_64 Debug, pinned Qt 6.8.4 configuration with SQLite, BDB, DATUM and SV2 enabled. Used Debian trixie libzmq 4.3.5 and PyZMQ 26.4.0 for the distribution Python 3.13.5. Extracted packages into a temporary sysroot, relocated pkg-config prefix entries to their extracted locations and added their directories to PKG_CONFIG_PATH and LD_LIBRARY_PATH. The first pkg-config probe required libxml2-dev through libnorm-dev. After staging it, CMake reported ZeroMQ ON and test/config.ini set ENABLE_ZMQ=true.

```sh
APT_CONFIG=/workspace/purity-tools/apt.conf apt-get download libzmq3-dev libzmq5 python3-zmq libpgm-dev libnorm-dev libbsd-dev libmd-dev libkrb5-dev krb5-multidev libxml2-dev
cmake -S "$d/src" -B "$b/app" -DWITH_ZMQ=ON
cmake --build "$b/app" --target bitcoind -j4
PYTHONPATH="$z/lib/python3/dist-packages" /usr/bin/python3 "$b/app/test/functional/test_runner.py" -j1 interface_zmq.py --tmpdirprefix="$w" --resultsfile="$w/results.csv"
```

PASS in 131 s, one selected test, zero skips. This run covered the previous Python ZMQ skip. For the seven remaining invocations from the historical skip list, five USDT tests require BPF access and the framework checks effective UID 0. Here id -u returned 1000 and CapEff and CapBnd were zero. The two bind/discovery tests require 1.1.1.1 and, for discovery, 2.2.2.2. Neither address appeared in ip -br addr show. A private network namespace probe (unshare -Urn true) failed opening /proc/self/uid_map on a read-only filesystem. These seven remain NOT RUN on this build.

### Qt source companion from the application source distribution

Tested committed tree b731ab9a8f90 in a clean temporary Linux checkout, using commit timestamp 1796973358. Generated the application source distribution and the companion using the two scripts that the Guix release calls. Source cache inputs came from the Qt 6.8.4 submodule archives and the three qt/qt5 v6.8.4-lts-lgpl top-level CMake inputs pinned in qt_details.mk. In the following commands name is bitcoinpurity-b731ab9a8f90 and w is the temporary test directory.

```sh
REFERENCE_DATETIME="@1796973358" sh contrib/guix/libexec/make_release_tarball.sh "$w/$name.tar.gz" "$name"
make -C depends -f ../contrib/guix/libexec/qt-source-archive.mk archive ARCHIVE="$w/qt-sources.tar" SOURCES_PATH="$w/inputs" SOURCE_DATE_EPOCH=1796973358
cd "$w/recipient"
tar xf "$w/$name.tar.gz"
mkdir inputs
tar xf "$w/qt-sources.tar" -C inputs
make -C "$name/depends" -f ../contrib/guix/libexec/qt-source-archive.mk archive ARCHIVE="$w/recipient-qt.tar" SOURCES_PATH="$PWD/inputs" SOURCE_DATE_EPOCH=1796973358
cmp "$w/qt-sources.tar" "$w/recipient-qt.tar"
```

PASS. Both runs verified all six pinned inputs. The recipient used the extracted source tree and downloads. Both companion archives had SHA-256 de928670eba3fff230ab302d1bfbd357df1c68561e4d5f1b91215be4b0b065e8. The application source archive had SHA-256 fb6939b64c00ff608936e5b82c8b11d2f5c3bee074067632a92277aea0d2f28d. Compared every tracked file in depends/patches/qt (17) and share/qt/notices (21) byte for byte against its extracted copy. A negative run of the same make command against a separate input set with a comment appended to CMakeLists.txt-6.8.4 failed the expected checksum and produced no output archive. This test covers source distribution on one host. Independent Guix binary reproduction remains outstanding.

### Applying Qt patches from the recipient source archives

PASS for the Depends preprocessing stage on Linux using the extracted b731ab9a8f90 application source and the six verified companion inputs. Used a temporary supplemental makefile to request the repository's actual preprocessing stamps without starting a compiler. From the extracted depends directory, with r pointing to the recipient directory and z to a fresh work directory:

```sh
printf '%s\n' 'qt-release-preprocess: $(qt_preprocessed)' 'native-qt-release-preprocess: $(native_qt_preprocessed)' > "$z/targets.mk"
make -f Makefile -f "$z/targets.mk" HOST=x86_64-linux-gnu WORK_PATH="$z/linux" SOURCES_PATH="$r/inputs" qt-release-preprocess
make -f Makefile -f "$z/targets.mk" HOST=x86_64-w64-mingw32 LTO=1 WORK_PATH="$z/mingw" SOURCES_PATH="$r/inputs" qt-release-preprocess native-qt-release-preprocess
make -f Makefile -f "$z/targets.mk" HOST=x86_64-pc-linux-gnu WORK_PATH="$z/native" SOURCES_PATH="$r/inputs" qt-release-preprocess
```

Four preprocessing stamps were created. The first Linux target exercises the cross recipe because the detected build triple is x86_64-pc-linux-gnu. The final target exercises the matching-host Qt Tools branch. All three target QtBase trees contain the BITCOIN_QT5_COMPATIBLE_INI compatibility switch in qsettings.cpp. The MinGW LTO tree contains the explicit QComObject template instantiation in qwindowsuiamainprovider.cpp. No patch reported fuzz or an offset and no reject files were found. Independent compilation and comparison of unsigned Guix artifacts remain open.

### Notices for components compiled into the local Qt modules

The pinned Linux shared Qt 6.8.4 Ninja link rules include forkfd_qt.c.o in QtCore, md4c.c.o in QtGui, and lookup_string_in_fixed_set.c.o and qtldurl.cpp.o in QtNetwork. Verified the transitive sources with `ninja -C "$b" -t deps src/corelib/CMakeFiles/Core.dir/io/forkfd_qt.c.o` and `ninja -C "$b" -t deps src/network/CMakeFiles/Network.dir/kernel/qtldurl.cpp.o`. These report forkfd.c and the generated public suffix list psl_data.cpp respectively. The Depends release recipe disables textmarkdownreader; actual components vary by build configuration.

The previous 21-file notice set omitted these four upstream texts. Copied forkfd/LICENSE, md4c/LICENSE.md, libpsl/src/LICENSE.chromium and libpsl/PSL-LICENSE.txt from src/3rdparty in the SHA-256-verified QtBase 6.8.4 download. All four passed cmp against the corresponding Qt source files. Updated the notice README to identify the components and the location of the list source. Staged the notices with the Linux release copy rule, archived and extracted the staging directory, then ran `diff -r share/qt/notices "$w/out/pkg/share/qt-notices"`. All 25 files matched. This verification concerns a local notice-only staging test. A fresh release artifact with the expanded set and a complete component inventory per release configuration remain pending.

### Qt JPEG plugin redistribution notices

The supplied native Windows x64 static configure log reports “Using Qt bundled Jpeg.” Qt Base 6.8.4 identifies bundled libjpeg-turbo 3.1.1 as the qjpeg plugin dependency. The Depends Qt recipe explicitly configures -no-libjpeg. The Windows log establishes configuration only; inclusion in a particular final executable requires its linker or package evidence.

Verified the qtbase-everywhere-opensource-src-6.8.4.tar.xz digest against depends/packages/qt_details.mk with sha256sum -c. Read src/3rdparty/libjpeg/qt_attribution.json from the archive and extracted both LicenseFiles and the CopyrightFile. Compared each notice to its corresponding original with cmp: LICENSE to libjpeg-turbo.txt, ijg-license.txt to libjpeg-ijg.txt and COPYRIGHT.txt to libjpeg-copyright.txt. All passed. Added the IJG binary distribution acknowledgment to the notice README. A local Python zipfile staging check selected share/qt/notices/*.txt and compared every member payload with its source. All 28 matched. Fresh Windows release ZIP verification remains NOT RUN.

### Translation catalog and resource determinism

Linux x86_64 at 1cb5deef12. Used the pinned shared Qt 6.8.4 lrelease and rcc binaries (both reported 6.8.4). Copied all src/qt/locale/*.ts and src/qt/bitcoin_locale.qrc to two distinct temporary roots, preserving the relative locale/ layout. Set SOURCE_DATE_EPOCH=1796973731 in both runs and set the .ts and generated .qm file mtimes to 1000000000 in one root and 1500000000 in the other. For each root out, ran:

```sh
for f in "$out"/locale/*.ts; do "$b/qttools/bin/lrelease" "$f" -qm "${f%.ts}.qm"; done
find "$out" -name '*.qm' -exec touch -d "@$stamp" {} +
"$b/libexec/rcc" --binary "$out/bitcoin_locale.qrc" -o "$out/translations.rcc"
"$b/libexec/rcc" --name bitcoin_locale "$out/bitcoin_locale.qrc" -o "$out/qrc.cpp"
```

PASS. All 129 QM files matched across roots and matched the application CMake outputs in app/src/qt/locale byte for byte. The binary resource and generated C++ also matched across roots (SHA-256 a321c325f8cfab33ff118eb8a941e8853a211d3a5e073fe9954a4d0c0f725c63 and 23c75c2131c5970c389dead2a814d96dc9c87a3f7b71bbba915e9335b76bf5ef respectively). A QtCore runtime probe registered the binary resource with QResource::registerResource, successfully loaded every alias under :/translations with QTranslator, and checked that the zh_CN BitcoinGUI string “Show general overview of wallet” resolved to “显示钱包概况”. These are local tool and resource results at a fixed epoch. Whole-archive reproducibility across builders remains pending.

### Qt 6 camera dialog with injected video frames

PASS on the existing Linux system Qt 6.8.2 camera-enabled GUI build, using the minimal platform and FFmpeg 7.1.5 backend with CPU frame conversion. No /dev/video device was present. Compiled a temporary probe with the app's src/qt/main.cpp compilation flags and Qt Multimedia/Test headers. Linked the application's bitcoinqt archive and GUI dependencies. Reused its entry object's translation callback by running `objcopy --redefine-sym main=original_gui_main src/qt/CMakeFiles/bitcoin-qt.dir/main.cpp.o "$w/entry.o"` in the build directory. The first link without that object lacked G_TRANSLATION_FUN. Ran `QT_QPA_PLATFORM=minimal "$w/probe"` successfully, then repeated it three times.

The probe located the QRScanDialog's QMediaCaptureSession and delivered QVideoFrame objects to its installed QVideoSink. A blank 320x240 frame updated the preview with no decoded data or accept signal. After a 200 ms wait for the 150 ms decode throttle, a frame generated by QRImageWidget decoded to bitcoin:regtest-qr-frame and emitted exactly one accepted signal. A different QR frame after acceptance preserved the original result. Another dialog rejected before delivery ignored the frame. Hardware capture, device selection and OS permission prompts remain NOT RUN; this is system Qt 6.8.2 evidence rather than a pinned 6.8.4 multimedia run.

### QR image and Unicode text clipboard round trip

Linux shared Qt 6.8.4, wallet and QR support enabled. Ran `cmake --build "$b/app" --target bitcoin-qt -j4`. Compiled a temporary Qt Widgets probe against the application's QRImageWidget, GUIUtil and DecodeQRCode, using the application's Ninja compile and link inputs. With the pinned library and platform plugin paths, ran `QT_QPA_PLATFORM=minimal "$w/probe"` and `QT_QPA_PLATFORM=offscreen "$w/probe"`. Both reported Qt 6.8.4 and exited 0.

PASS on both plugins: set Unicode clipboard text, called copyImage on an empty widget and verified the text survived. After setQR, copyImage published an image MIME payload matching exportImage pixel for pixel. DecodeQRCode recovered the original bitcoin:clipboard-test?label=regtest URI. Replacing the image with Unicode text restored the exact text and cleared the image MIME data. Scope is the same-process Qt clipboard. Native desktop clipboard exchange with another application remains unverified.

### Cross-process X11 clipboard

PASS on Linux with the Debian Qt 6.8.2 application build and xcb plugin. Used a fresh authenticated virtual X server with TCP disabled. Compiled a temporary GUI probe with the application's src/qt/main.cpp compile flags and bitcoin-qt Ninja link inputs; preserved the original translation callback by renaming main in a copy of the application entry object. The producer generated the test URI with QRImageWidget and invoked copyImage. Its Qt event loop stayed active while other processes exchanged the selection.

```sh
xvfb-run -a -s '-screen 0 800x600x24 -nolisten tcp' bash "$w/test.sh"
# Within that display, after the producer reported ready:
xclip -selection clipboard -t image/png -o >copied.png
./probe copied.png
printf '%s' '跨进程测试' | xclip -selection clipboard -t UTF8_STRING -i
```

The external xclip process retrieved a 1432-byte PNG. A separate probe process decoded that file via DecodeQRCode and checked the exact URI bitcoin:x11-test?label=regtest. The original Qt process then read the exact replacement Unicode text via QClipboard and exited 0. Xvfb was stopped after the exchange. This extends the pinned 6.8.4 in-process tests with cross-process evidence for the system Qt X11 configuration. Wayland, Windows and macOS clipboard exchange remain unverified.

### GitHub release checksum and attachment selection

Local workflow fixture, aaafa4cfec. Parsed .github/workflows/release.yml with PyYAML and executed the publish job's unmodified Generate SHA256SUMS and Generate releases manifest shell bodies with `bash -eu -o pipefail -c`, the declared working directories and a temporary release-artifacts directory. Set GITHUB_REF_NAME=v1.2.3 and GITHUB_REPOSITORY=example/fixture. Used distinct synthetic file contents for both Linux tarballs, the ARM64 macOS CLI tarball and app ZIP, the Windows ZIP and the three platform Qt source companions. Ran `sha256sum --strict -c SHA256SUMS`. For Create GitHub Release, executed only the file-selection prefix and printed the array instead of invoking gh.

PASS. SHA256SUMS contained all eight input filenames exactly once. The unsigned updater manifest contained four application downloads with the expected platform, size and SHA-256. The release attachment array contained all eight assets, SHA256SUMS and releases.json. In six separate negative cases (each companion absent, then empty), checksum generation failed with the correct filename before creating SHA256SUMS. This covers local selection and validation; artifact transport, signing and publication were not exercised.

### PR check status after agent cleanup, 2026-12-11

Read-only inspection with `gh pr view 143 --repo saltduck/bitcoinpurity --json headRefOid,isDraft,state,statusCheckRollup`. PR 143 was open, ready for review, head 59cb4e2de2d373895e435a1d3098baf1d71623d3. Of 28 reported statuses, 19 were SUCCESS, including “No wallet, libbitcoinkernel”, and nine FAILURE. Eight failing job contexts linked to Buildkite 341: Linux ARM64 pinned Qt Depends, win64 cross, ASan/LSan/UBSan/integer/USDT, lint, native ARM64 macOS Qt, macOS SV2, Windows SV2 and test-each-commit. The ninth failure was the build aggregate. Status counts describe GitHub's rollup; they do not identify the cause of each failure or prove individual commands ran. No build was triggered.

### Local lint checks on migration files

Used a clean temporary clone of e551444779 and compiled test/lint/test_runner/src/main.rs with the staged Rust 1.96.0 compiler (`rustc --edition=2021 test/lint/test_runner/src/main.rs -o "$w/test_runner"`). Ran the following repository checks before and after applying the fixes to the clone's index and working tree:

```sh
for t in includes_build_config tabs_whitespace trailing_whitespace std_filesystem rpc_assert boost_assert doc_release_note_snippets doc; do "$w/test_runner" --lint="$t" || exit 1; done
for t in qt-translation github-actions include-guards files includes locale-dependence shell-locale; do python3 "test/lint/lint-$t.py" || exit 1; done
```

Initial failures: lint-files flagged mode 0644 on the source tar writer with a Python shebang, lint-locale-dependence flagged std::to_string in the proxy test, and lint-shell-locale flagged the macOS Qt build helper's unset locale. All 15 selected checks passed after correction. Also ran bash -n on the macOS helper and rebuilt test_bitcoin-qt with the corrected URI tests. The pinned 6.8.4 GUI CTest passed in 2.21 s with the live manifest check enabled. The Buildkite Docker lint job and the full PR merge-commit lint suite remain unverified on this revision. The local findings do not establish the cause of build 341's lint failure.

### Pinned ShellCheck for CI scripts

Ran the repository's `python3 test/lint/lint-shell.py` with ShellCheck 0.8.0 from ci/lint/04_install.sh on de63d51958. It reported SC2155 in ci/test/00_setup_env_native_qt6_depends.sh: export masked the exit status of the uname command substitution. After separating assignment from export, the complete repository shell lint and `bash -n ci/test/00_setup_env_native_qt6_depends.sh` both exited 0. Sourced the corrected script under bash -eu with uname -m fixtures for x86_64 and aarch64; a child shell saw ci_native_qt6_depends_x86_64 and ci_native_qt6_depends_aarch64 respectively. A failing uname fixture returned 42 through the script under bash -e. The architecture fixtures check environment setup only. Native ARM64 compilation and the full hosted lint run remain pending.

### Pinned Python lint tools

Clean temporary clone at d92249c0ea on Linux. Used Python 3.10.14 from .python-version with the CI pins ruff 0.5.5, mypy 1.4.1, lief 0.13.2, pyzmq 25.1.0 and vulture 2.6. Ran the following with the virtual environment on PATH:

```sh
"$runner" --lint=py_lint
python test/lint/lint-python.py
python test/lint/lint-python-utf8-encoding.py
python test/lint/lint-python-dead-code.py
vulture --min-confidence=100 contrib/devtools/symbol-check.py contrib/guix/libexec/write-qt-source-tar.py
```

Ruff and the encoding check passed. Mypy checked 355 source files successfully. Vulture emitted no findings on the two Python files changed by the migration. The repository dead-code wrapper returns zero even when it reports findings. It reported three in circular-dependencies.py, gen-manpages.py and wallet_createwallet.py. Re-ran the wrapper at baseline 9669f2786d in the disposable clone and compared both logs with diff -u: identical. Full merge-commit Docker lint on the hosted job remains pending.

### CI spelling diagnostics compared with the baseline

Ran `python test/lint/lint-spelling.py` in a clean clone at fe1d8e47dc and again at 9669f2786d with Python 3.10.14 and codespell 2.2.6. Compared diagnostic counts by filename, reported word and suggestion, ignoring line-number shifts. The wrapper is advisory and exits zero even when it reports findings.

There were 222 candidate findings versus 220 baseline findings. Both additions are intentional: plan.md names the difficulty adjustment algorithm implemented in src/pow.cpp, and URITests::verifiedArtifact_data uses a deliberately truncated byte string to test download rejection. The pinned GUI CTest log records PASS for verifiedArtifact(truncated). No added finding was in a third-party notice or build script. No ignore-list, plan or fixture change was needed.

### Full local lint entry point

PASS at 7fc1631673 in a clean disposable Linux clone. Used the repository's compiled Rust lint runner, Python 3.10.14 with all seven Python packages pinned by ci/lint/04_install.sh, ShellCheck 0.8.0 and mlc 0.19.0. Ran `CIRRUS_PR='' COMMIT_RANGE=9669f2786d..HEAD LINT_RUNNER_PATH="$runner_dir" bash ci/lint/06_script.sh` with those executables on PATH. Exit 0 across all 14 default runner groups. The log confirmed the migration commit range, successful subtree checks and successful mypy analysis of 355 files. The spelling and Python dead-code wrappers emitted advisory output, as recorded above.

The test used the migration baseline and branch tip directly. The hosted PR workflow constructs a merge commit and uses its first-parent range inside Docker. No merge was created, no branch was pushed and no hosted job was run for this check. Buildkite build 341 remains historical evidence for a different head.

### Pinned Qt GUI under AddressSanitizer and UndefinedBehaviorSanitizer

Linux x86_64, clean git archive of 0f3b634ae7, Clang 19 Debug, prebuilt shared Qt 6.8.4, both SQLite and Berkeley DB 4.8, GUI tests and QR enabled. DATUM, SV2, camera and D-Bus disabled. With the previously staged dependencies and pinned Qt plugin/library paths, ran:

```sh
cmake -S "$w/src" -B "$w/build" -G Ninja -DQt6_DIR="$b/lib/cmake/Qt6" -DQt6LinguistTools_DIR="$b/qttools/lib/cmake/Qt6LinguistTools" -DREQUIRED_QT_VERSION=6.8.4 -DBUILD_GUI=ON -DWITH_QT_VERSION=6 -DBUILD_GUI_TESTS=ON -DWITH_DBUS=OFF -DWITH_QRSCAN_CAMERA=OFF -DBUILD_SV2=OFF -DBUILD_DATUM=OFF -DWITH_BDB=ON -DBerkeleyDB_INCLUDE_DIR="$d/bdb48/include" -DBerkeleyDB_LIBRARY_RELEASE="$d/bdb48/lib/libdb_cxx-4.8.a" -DCMAKE_BUILD_TYPE=Debug '-DCMAKE_CXX_FLAGS_DEBUG=-O0 -gline-tables-only' '-DCMAKE_C_FLAGS_DEBUG=-O0 -gline-tables-only' -DSANITIZERS=address,undefined
cmake --build "$w/build" --target test_bitcoin-qt -j6
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 QT_QPA_PLATFORM=minimal PURITY_TEST_LIVE_PACKAGE_MANIFEST=1 ctest --test-dir "$w/build" -R '^test_bitcoin-qt$' --no-tests=error -V
```

PASS in 5.44 s using the repository LSan suppression file. Repeated with LSAN_OPTIONS unset and fresh XDG directories: PASS in 5.91 s. Seven Qt Test suites reported 51 passes including setup/cleanup, zero failures and zero skips. The QR image and live signed-manifest checks passed. No ASan, LSan or UBSan diagnostics. Confirmed __asan_init and __ubsan_handle_type_mismatch_v1 in the GUI test executable with nm. Instrumentation covers the application build; Qt itself was prebuilt. The Clang 21 CI matrix with additional integer and float-divide checks, USDT and its functional tests remains outstanding.

### Full Linux CTest with Clang 19 ASan and UBSan

Using the Debug configuration, staged dependencies and runtime environment above, with fresh XDG directories and LSAN_OPTIONS unset, ran:

```sh
cmake --build "$w/build" -j5
ctest --test-dir "$w/build" -j4 --no-tests=error --output-on-failure --output-junit "$x/results.xml"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:fast_unwind_on_malloc=0 ctest --test-dir "$w/build" -R '^wallet_tests$' --no-tests=error --output-on-failure
```

Default build PASS. Full CTest FAIL in 297.36 s, 154 passed, one failed and zero skipped. The GUI suite passed. wallet_tests passed its Boost assertions, then LeakSanitizer reported 640 bytes in four allocations. The isolated rerun reproduced the same leak in 50.74 s. All four allocations went through Berkeley DB 4.8 __lock_open, DbEnv::open and BerkeleyDatabase::Verify. Two came from LoadReceiveRequests and two from CreateWallet. git diff 9669f2786d..0f3b634ae7 showed no changes to src/wallet/bdb.cpp or src/wallet/test/wallet_tests.cpp. A baseline runtime comparison remains pending.

### Wallet leak on the pre-migration baseline

Built the non-GUI test executable from a clean archive of 9669f2786d8fb7a7fbc889c549c3165ce9bf44bd using the same staged Clang 19 compiler and Berkeley DB 4.8.30 static library as the candidate. SQLite and BDB were enabled. The comparison used the wallet suite alone.

```sh
mkdir "$w/src"
git archive 9669f2786d | tar -x -C "$w/src"
cmake -S "$w/src" -B "$w/build" -G Ninja -DBUILD_GUI=OFF -DBUILD_SV2=OFF -DBUILD_DATUM=OFF -DWITH_BDB=ON -DBerkeleyDB_INCLUDE_DIR="$d/bdb48/include" -DBerkeleyDB_LIBRARY_RELEASE="$d/bdb48/lib/libdb_cxx-4.8.a" -DCMAKE_BUILD_TYPE=Debug '-DCMAKE_CXX_FLAGS_DEBUG=-O0 -gline-tables-only' '-DCMAKE_C_FLAGS_DEBUG=-O0 -gline-tables-only' -DSANITIZERS=address,undefined
cmake --build "$w/build" --target test_bitcoin -j6
unset LSAN_OPTIONS
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:fast_unwind_on_malloc=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ASAN_SYMBOLIZER_PATH=/workspace/purity-tools/root/usr/bin/llvm-symbolizer-19 ctest --test-dir "$w/build" -R '^wallet_tests$' --no-tests=error --output-on-failure
```

Baseline build PASS. Baseline wallet_tests FAIL in 37.53 s (CTest exit 8). Both baseline and candidate reported four direct leaks of 160 bytes through __lock_open and BerkeleyDatabase::Verify. The same four call sites in wallet_tests.cpp appeared in both runs: LoadReceiveRequests at lines 499 and 511, CreateWallet at lines 893 and 932. This leak predates the Qt migration. The candidate's complete sanitizer suite remains recorded as failed.

### Pinned Qt 6.8.4 high-DPI rendering on Linux

Used the shared Qt 6.8.4 Linux GUI build and its platform plugins. Compiled a temporary probe using the bitcoin-qt Ninja compile and link inputs. The probe rendered QRImageWidget at its sizeHint, showed the widget, processed events and captured QWidget::grab(). For each run it required the captured device pixel ratio to equal QT_SCALE_FACTOR, the physical dimensions to equal the scaled logical size, and DecodeQRCode on the captured pixels to recover the exact original URI.

```sh
for platform in offscreen minimal; do
  for scale in 1 1.25 1.5 2; do
    QT_QPA_PLATFORM="$platform" QT_SCALE_FACTOR="$scale" "$w/probe"
  done
done
for scale in 1.25 2; do
  XDG_CONFIG_HOME="$w/settings-$scale" XDG_DATA_HOME="$w/data-$scale" QT_QPA_PLATFORM=offscreen QT_SCALE_FACTOR="$scale" PURITY_TEST_LIVE_PACKAGE_MANIFEST=1 ctest --test-dir "$b/app" -R '^test_bitcoin-qt$' --no-tests=error -V
done
```

PASS for all eight probe runs. The logical size stayed 300 × 300. The capture widths and heights were 300, 375, 450 and 600 physical pixels at the four scales. Both GUI CTest runs passed (2.50 s and 2.38 s), with zero skipped Qt Test cases. Moving a window between physical displays with different scaling remains unverified.

### Window transitions between virtual displays with different DPI

Linux shared Qt 6.8.4 offscreen plugin. Built a temporary QRImageWidget probe using the bitcoin-qt compile/link inputs described above. Configured two screens in the plugin JSON:

```json
{"screens":[{"name":"left","x":0,"y":0,"width":1200,"height":900,"logicalDpi":96},{"name":"right","x":1200,"y":0,"width":1800,"height":1200,"logicalDpi":144}]}
```

Ran `"$w/probe" -platform "offscreen:configfile=$w/screens.json"` with the pinned library and plugin paths. Within one process the probe showed one 300 × 300 logical-pixel QR widget, used setScreen and move to place it 100 logical pixels from the target screen's origin, processed events, and grabbed its pixels at each position. PASS, exit 0. The observed screen names were left, right, left. Qt emitted two screenChanged signals. Captures were 300 × 300, 450 × 450 and 300 × 300 at ratios 1, 1.5 and 1. Each frame fit inside its target screen and all three captures decoded to the original URI. Native window-manager drag and physical mixed-DPI monitors remain untested.

### Freedesktop desktop notification over a private session bus

PASS on Linux with shared system Qt 6.8.2, QtDBus and the offscreen platform. Built a temporary two-process probe against the application's unmodified src/qt/notificator.cpp and header, using the existing D-Bus-enabled build's bitcoin-build-config.h. The receiver exported the standard Notify method at /org/freedesktop/Notifications and acquired the org.freedesktop.Notifications service name. The sender constructed Notificator without a tray icon and called its public notify method with an informational message, Unicode title and body, a known solid-color icon and a 4321 ms timeout.

```sh
cmake -S "$w" -B "$w/build" -G Ninja -DSRC="$PWD/src" -DCONFIG="$d/build/src"
cmake --build "$w/build" -j3
export w QT_QPA_PLATFORM=offscreen
dbus-run-session -- bash -ec '"$w/build/probe" receive > "$w/receiver.log" & p=$!; for i in {1..100}; do if grep -qx ready "$w/receiver.log"; then break; fi; sleep .02; done; "$w/build/probe"; wait "$p"'
```

The receiver verified the application name, replacement ID 0, empty icon name and action list, exact Unicode strings and timeout. It decoded icon_data and verified 128 × 128 RGBA pixels, 512-byte stride, alpha, 8 bits per sample and all 65,536 payload bytes. Both processes exited 0. This covers transport and serialization. Visible compositor presentation and native notifications on Windows and macOS remain unverified by this test. The pinned local Qt 6.8.4 GUI configuration has D-Bus disabled.

### Repeating Freedesktop notification delivery with pinned Qt 6.8.4

Built a fresh shared Qt Base from the staged 6.8.4 source with runtime loading of libdbus. Configured a clean application archive of 3be9322c93. Here `b` is the existing pinned Qt tools build and `old` contains the preceding notification probe.

```sh
cmake -S "$d/qtbase-everywhere-src-6.8.4" -B "$w/qt" -G Ninja -DCMAKE_C_COMPILER=/usr/bin/gcc -DCMAKE_CXX_COMPILER=/usr/bin/g++ -DCMAKE_BUILD_TYPE=Release '-DCMAKE_CXX_FLAGS_RELEASE=-O0 -DNDEBUG' -DQT_BUILD_TESTS=OFF -DQT_BUILD_EXAMPLES=OFF -DFEATURE_dbus=ON -DFEATURE_dbus_linked=OFF -DFEATURE_opengl=OFF -DFEATURE_xcb=OFF -DFEATURE_vulkan=OFF -DFEATURE_xkbcommon=OFF -DCMAKE_INSTALL_PREFIX="$w/install"
cmake --build "$w/qt" --target DBus Widgets QOffscreenIntegrationPlugin -j4
cmake --build "$w/qt" --target uic -j4
cmake -S "$w/app-src" -B "$w/app" -G Ninja -DBUILD_GUI=ON -DWITH_QT_VERSION=6 -DREQUIRED_QT_VERSION=6.8.4 -DQt6_DIR="$w/qt/lib/cmake/Qt6" -DQt6LinguistTools_DIR="$b/qttools/lib/cmake/Qt6LinguistTools" -DBUILD_TESTS=OFF -DBUILD_DATUM=OFF -DBUILD_SV2=OFF -DWITH_QRSCAN_CAMERA=OFF -DWITH_DBUS=ON
cmake -S "$old" -B "$w/probe-build" -G Ninja -DSRC="$w/app-src/src" -DCONFIG="$w/app/src" -DQt6_DIR="$w/qt/lib/cmake/Qt6"
cmake --build "$w/probe-build" -j3
export w QT_PLUGIN_PATH="$w/qt/plugins" QT_QPA_PLATFORM=offscreen LD_LIBRARY_PATH="$w/qt/lib:$LD_LIBRARY_PATH"
dbus-run-session -- bash -ec '"$w/probe-build/probe" receive > "$w/receiver.log" & p=$!; for i in {1..100}; do if grep -qx ready "$w/receiver.log"; then break; fi; sleep .02; done; "$w/probe-build/probe"; wait "$p"'
```

The first application configure attempt needed the uic target. After building it, generation succeeded with USE_DBUS defined. ldd resolved Core, Gui, Widgets and DBus from the isolated 6.8.4 build. PASS: the receiver printed `6.8.4 Notify 128x128 bytes=65536 verified=1`, matching all fields and RGBA bytes checked above. This exercises the application's notification component. The full GUI executable and a visible desktop popup were not tested in this configuration.

### Transaction notifications from the complete pinned Linux GUI

Built the full application from the clean 3be9322c93 archive in the preceding D-Bus-enabled configuration. The runtime used the offscreen platform, a fresh regtest data directory, private settings and a private session bus.

```sh
cmake --build "$w/qt" --target Network -j5
cmake -S "$w/app-src" -B "$w/app" -DCMAKE_BUILD_TYPE=Debug '-DCMAKE_CXX_FLAGS_DEBUG=-O0 -g0' '-DCMAKE_C_FLAGS_DEBUG=-O0 -g0'
cmake --build "$w/app" --target bitcoin-qt bitcoin-cli -j5
dbus-run-session -- bash -ec '/usr/bin/python3 receiver.py >receiver.log 2>&1 & p=$!; trap "kill $p 2>/dev/null || true" EXIT; for i in {1..100}; do test -f ready && break; sleep .05; done; test -f ready; python3 transfer.py'
```

The temporary receiver owned org.freedesktop.Notifications, recorded Notify and returned a uint32 ID. The driver started bitcoin-qt with -regtest -server -networkactive=0 -listen=0 -lang=en -fallbackfee=0.0002. It checked RPC network state and /proc/PID/maps for the exact Qt 6.8.4 Core, Gui, Widgets, Network and DBus library paths. It created sender and recipient wallets, mined 101 regtest blocks to the sender, sent 1.25 BTC to a recipient address labeled 跨平台通知, mined one confirmation, checked the recipient wallet transaction amount and stopped the GUI through RPC.

PASS in the clean rerun. The receiver captured both the sender's sent-transaction notification and the recipient's incoming-transaction notification. Verified Bitcoin-Qt-regtest, +1.25000000 BTC, recipient wallet name, Unicode label and 10000 ms timeout. GUI exit 0. The first harness run delivered the payload but used an invalid GVariant reply signature. The rerun used (u) in a fresh directory with no receiver errors. Visible desktop popup presentation remains untested.

### Presentation of a wallet transaction notification on X11

Repeated the pinned GUI regtest transfer above using Dunst 1.12.2 as the Freedesktop notification server on a private 1024 × 768 Xvfb display. The application used its offscreen QPA plugin. Dunst used X11. Configured Dunst to omit the sender's mining and outgoing popups so the recipient message could be inspected directly.

```sh
xvfb-run -a -s '-screen 0 1024x768x24 -nolisten tcp' dbus-run-session -- bash run.sh
# run.sh starts dunst -config "$t/dunstrc", waits for org.freedesktop.Notifications,
# then runs the transfer driver. After the incoming transaction:
xwininfo -root -tree
xwininfo -id "$popup_id"
import -window root screen.png
convert screen.png -trim +repage -colorspace Gray -threshold 70% -negate -bordercolor white -border 12 cleaned.png
tesseract cleaned.png stdout --psm 6
```

PASS. The X server reported a viewable 686 × 192 Dunst window at (21, 21). OCR on the captured display matched the incoming transaction title, +1.25000000 BTC and the recipient wallet. The first raw-image OCR attempt returned no text. Visual inspection of that capture confirmed the Unicode label 跨平台通知. A fresh rerun with contrast normalization passed the automated title, amount and wallet checks and the GUI exited 0. English OCR was not used to validate Chinese glyphs. This covers Linux X11 notification presentation on a virtual display. Physical desktop, Wayland, Windows and macOS notification presentation remain separate checks.

### Simplified Chinese notifications from the running GUI

Repeated the full pinned Linux GUI transaction notification test with a fresh data directory and `-lang=zh_CN` replacing `-lang=en`. Used the same private session bus, two SQLite wallets, confirmed 1.25 BTC regtest transfer, Qt library path assertions and clean RPC shutdown. Compared the emitted text to the BitcoinGUI and TransactionTableModel contexts in src/qt/locale/bitcoin_zh_CN.ts.

```sh
dbus-run-session -- bash -ec '/usr/bin/python3 receiver.py >receiver.log 2>&1 & p=$!; trap "kill $p 2>/dev/null || true" EXIT; for i in {1..100}; do test -f ready && break; sleep .05; done; test -f ready; python3 transfer.py'
```

PASS. The receiver saw Bitcoin Purity - 流入交易, 日期, 金额: +1.25000000 BTC, 钱包: recipient, 类型: 接收到, 标签: 跨平台通知 and a timeout of 10000 ms. It also received Bitcoin Purity - 送出交易 with 钱包: sender. The receiver logged no errors and bitcoin-qt exited 0. The date value retained the environment's English abbreviated month; the language override check covers application translations.

### Transaction date follows the system locale

Compared the dateStr and dateTimeStr functions from src/qt/guiutil.cpp at baseline 9669f2786d and candidate 0fd452814a. Both call QLocale::system().toString(date, QLocale::ShortFormat) and append hh:mm. The -lang setting selects translation catalogs separately in src/qt/bitcoin.cpp.

Compiled the functions from each revision in a temporary QtCore probe with its matching pinned headers and shared library. For a fixed local date/time of 2026-12-11 19:22, ran each probe as `LC_ALL="$locale" LD_LIBRARY_PATH="$b/lib:$LD_LIBRARY_PATH" "$w/test$v"`. Qt 5.15.19 and 6.8.4 returned identical strings for all four inputs:

| LC_ALL | Both versions |
| --- | --- |
| C | 11 Dec 2026 19:22 |
| en_US.UTF-8 | 12/11/26 19:22 |
| zh_CN.UTF-8 | 2026/12/11 19:22 |
| de_DE.UTF-8 | 11.12.26 19:22 |

PASS in the full pinned 6.8.4 GUI as well. Repeated the preceding private-bus regtest transfer with `export LC_ALL=zh_CN.UTF-8` and `-lang=zh_CN` in a fresh data directory. The actual incoming notification contained `日期: 2026/12/11 19:23`. The original localized payload assertions passed, the receiver logged no errors and the GUI exited 0.

### Linux x86_64 release workflow archive with 28 notices

Ran the Linux x86_64 **Prepare package** shell block verbatim from .github/workflows/release.yml at bd2a2fa795 in two separate temporary directories. Each used the same six real executables and generated version header from the local shared-Qt 6.8.4 Release build documented under ELF checks. Populated README.md, COPYING and share/qt/notices with git archive of the workflow revision. Pointed GIT_DIR at the checkout to supply its commit timestamp. For the second run set umask 027 and set the source notice mtimes to Unix epoch 1000000000 before invoking the block.

```sh
bash -eo pipefail "$root/prepare.sh"
tar -xf "$archive" -C extracted
diff -r share/qt/notices "extracted/$pkg/share/qt-notices"
diff -r build/bin "extracted/$pkg/bin"
cmp COPYING "extracted/$pkg/COPYING"
cmp README.md "extracted/$pkg/README.md"
cmp "$root/first/"*.tar.gz "$root/second/"*.tar.gz
```

PASS for archive assembly. Each extracted archive contained all 28 notices, six matching executables, COPYING and README.md. The two bitcoin-purity-1.3.0-x86_64-linux-gnu.tar.gz archives were byte-identical with SHA-256 3f47025691a12344104e7e5134fe625be22c8d9ee136a8661a17228aba158714. The version comes from the local binary build. This comparison reuses binary inputs on one host. Independent compilation, final Guix binary reproducibility and release ABI acceptance remain open.

### Launching the executables extracted from the local workflow archive

Rechecked SHA-256 3f47025691a12344104e7e5134fe625be22c8d9ee136a8661a17228aba158714 on the preceding x86_64 archive. Used its extracted bin directory for all three executable paths and the original local Release build's test/config.ini. Supplied the pinned shared Qt 6.8.4 runtime and plugins through LD_LIBRARY_PATH and QT_PLUGIN_PATH.

```sh
export BITCOIND="$bin/bitcoind" BITCOINCLI="$bin/bitcoin-cli"
mkdir "$tmp/version"
"$BITCOIND" -datadir="$tmp/version" -nosettings -version
"$BITCOINCLI" -datadir="$tmp/version" -version
python3 test/functional/feature_ipc_gui.py --configfile="$h/test/config.ini" --cachedir="$tmp/cache" --gui-binary="$bin/bitcoin-qt" --portseed=761
```

PASS. The daemon and CLI reported v1.3.0. The functional test started the extracted bitcoin-qt on a fresh regtest chain with the wallet disabled, checked the echoipc round trip, generated a block and verified the next template's height (2) and previous block hash. It stopped the node and exited 0. This covers the monolithic GUI. The local package still depends on the host-side shared runtime and retains the previously recorded release ABI failures.

### Final-revision Linux Guix preflight

Candidate df7c099eb7b6845d4d42fc0a715a6e83e9f18888: final-revision x86_64-linux-gnu Guix build and ABI checks NOT RUN. The cloud executor had no guix executable, /gnu/store or Guix daemon socket. Both /tmp and /workspace reported 8.7 GiB available on the same filesystem. contrib/guix/README.md calls for 16 GB for the store and another 8 GB per target. The only bitcoinpurity-*-x86_64-linux-gnu.tar.gz found under those workspace and temporary roots was the historical v1.3.1 release.

Prepared an incremental Git bundle for the existing Mac-to-Guix-host route using `git bundle create "$bundle" feature/qt6-migration ^9669f2786d`. SHA-256 1c8785b65d6835d7d012acf4923daf368ebeee00af8294c0e85a58d440addcfb. In a fresh bare repository populated with baseline 9669f2786d8fb7a7fbc889c549c3165ce9bf44bd, git bundle verify passed. Fetched the feature ref and compared its tree ID with the source revision: identical. This verifies source transfer only. The target build, extracted ELF checks and independent binary comparison remain open.

### Qt selection in generated Linux Depends toolchains

Used the toolchain-generating Make recipe from 5522f6648f and a CMake project with languages disabled to inspect only the generated cache defaults. Exported depends from Git into temporary directories. For each HOST selected NO_USDT=1, adding NO_QT=1 for the headless control. Derived prefix and id from make print-host_prefix and print-final_build_id. Ran:

```sh
make -s "${args[@]}" -o "$prefix/.stamp_$id" -o check-packages "$prefix/toolchain.cmake"
cmake -S "$w/probe" -B "$build" -G Ninja --toolchain "$prefix/toolchain.cmake" -DTEST_GUI="$gui"
```

PASS for x86_64-pc-linux-gnu and aarch64-linux-gnu: both fresh CMake caches had BUILD_GUI=ON, WITH_QT_VERSION=6, REQUIRED_QT_VERSION=6.8.4 and Qt6_DIR under the target Qt6_ROOT. PASS for a clean x86_64-pc-linux-gnu NO_QT=1 control: BUILD_GUI=OFF and neither Qt6_DIR nor REQUIRED_QT_VERSION was set. The first headless probe reused the GUI toolchain output because its stamp prerequisite had been skipped for this generation-only test. Repeated from a separate clean source directory. No Depends libraries or cross binaries were compiled in this probe.

### Stable timestamps and member order in the Windows release ZIP

The Windows release workflow selects vs2022-static, whose preset sets x64-windows-static, WITH_QT_VERSION=6 and REQUIRED_QT_VERSION=6.8.4. The old Prepare package step used Compress-Archive. On Linux PowerShell, ran `Compress-Archive -Path pkg -DestinationPath before1.zip`, changed only the input executable's mtime and repeated to before2.zip. The two SHA-256 digests differed.

Changed the workflow to pass the Git author timestamp to a Python ZIP writer. It streams staged files in sorted package-relative order with UTC timestamps and fixed mode bits. Exercised the complete changed Prepare package PowerShell block in two separate fixture roots, using six placeholder executable files, the actual 28 notices, README.md, COPYING, a version header and a placeholder source companion. Changed executable and notice mtimes between the roots.

```sh
pwsh -NoProfile -File "$w/prepare.ps1"
pwsh -NoProfile -Command 'Expand-Archive bitcoin-purity-1.3.0-win64.zip -DestinationPath extracted'
diff -r release extracted
cmp "$w/run1/"*.zip "$w/run2/"*.zip
```

PASS. All staged file bytes survived Expand-Archive and both fixture ZIPs matched (SHA-256 33622e04b53d7d9149fe17061443aa51d3bc92181d2f3ff86d92838848d24b6a at source epoch from e19b7c2f29). This checks archive assembly for identical inputs with one Python/zlib toolchain. Native Windows build and independent binary comparison for the changed workflow remain NOT RUN.

### Stable Darwin release archives for identical staged payloads

The two native macOS release jobs previously used tar -czf on staged files with copy-time mtimes and deployed the app ZIP without setting SOURCE_DATE_EPOCH. Updated both jobs to install Homebrew gnu-tar, use the commit author timestamp, GNU tar's sorted names and normalized owner, group and modes, and gzip -n. The app deployment uses umask 022 and the same epoch. The native ZIP writer now supplies sorted paths to Info-ZIP in bounded argument lists and uses UTC. The -y and -X flags retain symlinks and omit extra metadata.

On Linux used clang-19 -target arm64-apple-darwin and -target x86_64-apple-darwin to compile a fixture object for each architecture. For each target created two application bundles with 80 files added in opposite orders, all 28 notices and a Versions/Current symlink. Ran the actual deployment script with OBJDUMP=llvm-objdump-19, a fixed SOURCE_DATE_EPOCH and distinct TZ values:

```sh
python3 contrib/macdeploy/macdeployqtplus Input.app test -no-plugins -no-strip -zip -zip-app-name 'Bitcoin Purity'
unzip -qq test.zip -d unpacked
diff -r 'dist/Bitcoin Purity.app' 'unpacked/Bitcoin Purity.app'
```

PASS for both architectures. The two ZIPs for each target were byte-identical. Independently checked the executable bit and symlink target after extraction. Separate tar.gz fixtures with changed binary mtimes matched byte for byte under the revised tar pipeline. These were packaging fixtures containing Mach-O objects. Native codesigning, deployment with real frameworks and independent Darwin binaries for this revision remain NOT RUN.

### Full lint after Windows and Darwin archive changes

Ran `CIRRUS_PR='' COMMIT_RANGE=9669f2786d..HEAD LINT_RUNNER_PATH="$runner_dir" bash ci/lint/06_script.sh` in a new clean Linux clone of f874a2f40d, using the pinned Python lint environment, ShellCheck 0.8.0, mlc 0.19.0 and Rust runner from the previous full run. PASS, exit 0. The recorded commit range includes both archive changes. Compared the 225 advisory spelling/dead-code lines as a multiset after removing line numbers; they matched the prior full run at 7fc1631673.

Also ran pinned Ruff and mypy directly on .github/scripts/package-windows-zip.py; both passed. An additional direct Ruff check of contrib/macdeploy/macdeployqtplus reported E401 on the multi-import at line 19. The same check against that file from 9669f2786d reported the same finding at line 19. Hosted PR CI on this revision remains NOT RUN.

### Native-platform Qt source companions from fresh upstream fetches

On Linux at 598785efa2, ran the complete MSVC source packaging script twice against separate empty download directories. For macOS, ran the source-fetch and source-archive portion of the actual build helper twice with separate RUNNER_TEMP roots. All four runs fetched the tagged modules from the upstream Git repositories.

```sh
sed '/^build_module() (/,$d' .github/scripts/build-macos-qt.sh > "$w/mac-sources.sh"
for pass in 1 2; do
  cmake -DDOWNLOADS="$w/msvc$pass" -DOUTPUT="$w/win$pass.tar" -P .github/scripts/package-msvc-qt.cmake
  mkdir "$w/mac$pass"
  RUNNER_TEMP="$w/mac$pass" bash "$w/mac-sources.sh" "$w/unused" "$w/mac$pass.tar"
done
cmp "$w/win1.tar" "$w/win2.tar"
cmp "$w/mac1.tar" "$w/mac2.tar"
```

PASS. MSVC source tar SHA-256 f917395f2ec565021b275b556a1d2fd86d814e4a5bac8ae2ed06d544fe2394e0 (qt5 top-level build files, qtbase, qttools, qttranslations). macOS source tar SHA-256 4f906e5d9fd0051cb5b2d2edeecfde2d683983e7123519b82650c2261d8bde25 (qtbase, qttools, qttranslations, qtshadertools, qtmultimedia). Verified exact member lists, including the macOS writer's ./ prefix. Each inner git archive's get-tar-commit-id matched the corresponding pinned revision. Each module's top-level CMakeLists.txt and the QtBase patch target files matched git show of that revision. Ran git apply --check on the extracted targets for the shared QSettings patch, the MSVC CMake layout patch and the macOS qyield patch (-p2). All passed. These archives contain upstream sources; the project supplies the patches separately. This covers same-host source packaging. Native binaries and independent release builds remain separate acceptance items.

### macOS multimedia and shader tool attributions

Inspected the actual macOS source companion verified above and the pinned qtmultimedia and qtshadertools trees. Listed tracked entries with `git ls-tree -r HEAD src/3rdparty` in each module. Selected qt_attribution.json and license, licence, copying, copyright and notice filenames (including suffixed variants). Streamed the corresponding nested tar members and compared their Git blob hashes against the trees. PASS: all 18 selected qtmultimedia files and six qtshadertools files matched.

Traced the build targets in the pinned CMake files. The Darwin media plugin links Qt Multimedia and Apple media frameworks. The application recipe disables the FFmpeg backend. Eigen, pffft and Resonance Audio are used by the separate spatial-audio targets. Qt Multimedia uses qt_internal_add_shaders to invoke the qsb build tool; qsb links ShaderToolsPrivate, which uses glslang and SPIRV-Cross. The build graph supports the distinction between the Darwin camera backend and the host shader compiler in share/qt/notices/README.txt. This was a source and build-graph check. Inventory of the final native app's frameworks, plugins and their Mach-O dependencies remains NOT RUN for this revision.

### Inspection of Mach-O dependencies in the extracted native app

Updated both Darwin release verification blocks to call `bash contrib/macdeploy/check_bundle.sh "$APP" arm64` or `x86_64` before the existing codesign and Cocoa smoke checks. It verifies the required GUI, Cocoa, Darwin media and SecureTransport binaries, enumerates every regular Mach-O file in Contents, checks the target architecture with lipo and logs its dependencies with otool. Absolute install names outside /usr/lib/ and /System/Library/ fail the check. Relative install names are listed; startup is still exercised by the separate Cocoa smoke test.

On Linux, exposed llvm-lipo-19 and llvm-otool-19 under the expected tool names. Ran the checker against ARM64 and x86_64 temporary bundles containing Clang-produced Mach-O objects, including a nested framework. Both matching architectures passed. Substituting an Intel member in the ARM64 framework failed. A synthetic x86_64 load command for /usr/lib/libSystem.B.dylib passed and one for /opt/homebrew/lib/libexample.dylib failed with the external path in the diagnostic. ShellCheck 0.8.0 passed. Actual extracted native release bundle inspection for this revision is NOT RUN. The Intel workflow job retains its existing disabled condition.

Ran `bash contrib/macdeploy/check_bundle.sh "$app" x86_64` with llvm-lipo-19 and llvm-otool-19 on a Linux fixture. The GUI loaded @executable_path/../Frameworks/A B and the Cocoa plugin referenced @loader_path/../../Frameworks/A B. Both resolved to the same packaged file (exit 0). Repeated after moving the file outside Contents (exit 1) and after replacing the missing file with a symlink to that outside file (exit 1). ShellCheck 0.8.0 passed. The checker inventories @rpath entries without simulating dyld runpath resolution. Actual native bundle execution for this change is NOT RUN.

Local source handoff PASS. qt6-ci-91f36ade72.bundle has SHA-256 a0e4fe08c6af83cfc2f6aaf1f5eb636b683e7a229550ed2937ed29b0feb49c29. A fresh depth-one fetch of the remote migration branch lacked prerequisite d8cb97d201. In the fresh repository, ran `git fetch --depth=8 https://github.com/saltduck/bitcoinpurity.git refs/heads/feature/qt6-migration`, then `git fetch "$out" refs/heads/feature/qt6-migration` and `git checkout --detach FETCH_HEAD`. HEAD was 91f36ade727d02bc7fefc0eb8d7f324b18bd0787 and `git merge-base --is-ancestor c2242a3bc3 HEAD` succeeded. This verifies transfer of the source revision only.

Buildkite 342 ARM32 excerpt ended with BusyBox patch usage and a failed .stamp_preprocessed target. Reproduced the old recipe with BusyBox 1.30.1 on x86_64 Linux: patch -d qtbase reported invalid option 'd'. With a temporary bin/patch symlink to BusyBox and the pinned Qt source archives, ran `PATH="$d/bin:$PATH" make -C depends HOST=arm-linux-gnueabihf SOURCES_PATH="$d/sources" WORK_PATH="$d/work" qt_preprocessed`. PASS, exit 0, all target patches applied and .stamp_preprocessed present. Full ARM build and unit tests with this change: NOT RUN.

Buildkite 342 ARM64 pinned Depends, commit 2c4f98bb7b: make failed to include hosts/.mk at Makefile:133. On Linux x86_64, `make -s -C depends HOST=aarch64-unknown-linux-gnu print-canonical_host print-host_os` returned host_os=linux (exit 0). Running the same command with HOST= and HOST=invalid-triplet-value returned exit 2 and the same missing makefile, with different config.sub diagnostics. The pasted job excerpt does not distinguish these cases. ARM64 Qt build and tests in this job: NOT RUN.

Build 342 lines 1913–1915 and 2044–2046 confirm config.guess failed in /var/lib/buildkite-agent/tmp, the export masked its failure, and make received HOST=. In a Linux x86_64 shell, ran the env-file generator from ci/test/02_run_container.sh with TMPDIR pointing to a missing directory and SAMPLE=retained. The generated file retained SAMPLE and omitted TMPDIR. Executed the updated HOST assignment under bash -e: with a missing TMPDIR and no HOST it exited at config.guess, with TMPDIR and HOST unset it produced x86_64-pc-linux-gnu (make print-host_os returned linux), and with HOST=arm-linux-gnueabihf it preserved the cross target despite the missing TMPDIR. bash -n passed for both scripts. Full ARM64 container build and tests on this revision: NOT RUN.

Build 342 native macOS GUI: project configuration failed at QtPublicPluginHelpers.cmake:486 for bitcoin-qt and test_bitcoin-qt. In a temporary Linux CMake project using Qt6 6.8.4 EXACT Core, three minimal executables each linked Qt6::Core and invoked qt6_finalize_target and the Qt plugin finalizer. Ran cmake -S "$w" -B "$w/plain" -G Ninja -Dsignature= against the pinned Qt installation: exit 1, same plain/keyword diagnostic at line 486. Configured with -Dsignature=PRIVATE and ran cmake --build "$w/PRIVATE": exit 0 for both, all three fixture executables linked. This isolates CMake signature compatibility. Actual macOS camera permission plugin linkage, native build and runtime on this revision: NOT RUN.

Build 343 reported missing QLatin1StringView and QAnyStringView in the pinned QtGui qcolor.h. Clang 19 ARM64 Darwin preprocessor fixture with distinct QtCore/qglobal.h markers: -iframework "$w/lib" -isystem "$w/brew" selected the ordinary include tree; adding a duplicate -F still selected it. Replacing -iframework with -F selected the framework. Generated a Ninja object-library project with imported Qt6::Core FRAMEWORK TRUE, SYSTEM includes and the new CMake flag settings. Ran cmake --build "$w/build2" --verbose: C++ and Objective-C++ objects compiled with --target=arm64-apple-macos13 and both asserted the framework marker. This verifies lookup precedence. The job excerpt does not identify the QtCore header actually opened. Native macOS compilation and GUI tests for the change: NOT RUN.

Build 343 macOS SV2: URITests::officialNetworkPolicy passed and socks5Proxy reached its refused-proxy assertion, which observed UnknownNetworkError instead of ProxyConnectionRefusedError. The later no-direct-connection and empty-response assertions were not reached on that run. In the pinned Linux Qt 6.8.4 build, copied the updated test into the isolated checkout, ran cmake --build "$b/app" --target test_bitcoin-qt -j3 and ctest --test-dir "$b/app" -R '^test_bitcoin-qt$' --no-tests=error -V with QT_QPA_PLATFORM=minimal. PASS for socks5Proxy and the GUI CTest entry. Linux retains the exact refused-proxy expectation. Updated native macOS test: NOT RUN.

Build 343 Win64 dynamic: installed MSYS2 version 20260927.0.0 reported present. Fetching mingw32.db.sig timed out and pacman returned an error before the Qt build. bash -n .github/scripts/install-msys2-svg-tools.sh passed. A Bash fixture mocked the renderer checks, pacman and sleep: usable tools exited 0 after zero pacman calls, simulated mirror recovery exited 0 after two calls, persistent failure exited 1 after three calls. Package signature verification remains enabled. Actual MSYS2 installation and Win64 dynamic build/test on the updated workflow: NOT RUN.

Build 344 Win64 cross reported unresolved BCryptGenRandom in libcurl_la-rand.o. Tested the datum_curl CMake declarations with an earlier bcrypt consumer and a stand-in libcurl.a containing a BCryptGenRandom call. Used clang-19 --target=x86_64-w64-mingw32 -c, x86_64-w64-mingw32-ar rcs and cmake --build with Ninja and direct MinGW GNU ld 2.44 (the local compiler driver lacks the full GCC runtime). Old order -lbcrypt libcurl.a reproduced the undefined reference. New order libcurl.a -lbcrypt linked. x86_64-w64-mingw32-objdump -p on the fixture confirmed bcrypt.dll and BCryptGenRandom. Full bitcoin-qt.exe link and deploy for this revision: NOT RUN.

Build 344 sendcoinsdialog.cpp: QtGui qevent.h m_reserved fields triggered -Werror,-Wshadow-field. Reproduced in a minimal framework with clang++-19 --target=x86_64-apple-macos13 and arm64-apple-macos13 using -F -Werror -Wshadow-field. Ran cmake --build "$w/$target" --verbose on Ninja C++ and Objective-C++ object fixtures using the updated Darwin configuration. Cross x86_64 passed with -iframework. Simulated native arm64 passed with -F and Qt system header prefixes despite a competing ordinary include tree. Deliberate field shadowing in main.cpp failed both controls. Actual macOS native and cross builds on this revision: NOT RUN.

Build 344 check summaries on e727a955d0 contained no annotations for these five failures. python3 test/lint/lint-files.py flagged the non-executable MSYS2 script and python3 test/lint/lint-shell-locale.py flagged both install-msys2-svg-tools.sh and check_bundle.sh. Both checks and ShellCheck 0.8.0 on both scripts passed after correction. Full hosted lint rerun: NOT RUN.

Build 344 UBSan: Qt 6.4.2 qarraydata.h:132 and Qt 6.8.4:170 use the same bitwise alignment mask. A Clang 19 probe built with -std=c++20 -fsanitize=integer -g against Qt 6.8.4 with qarraydata.h copied under qt6/QtCore called QTypedArrayData<char>::dataStart with alignment 8. UBSAN_OPTIONS=halt_on_error=1:suppressions=$PWD/test/sanitizer_suppressions/ubsan reported -8 converted to unsigned at column 69 before the change, then exited 0. A control converting -1 to unsigned in probe.cpp still failed. Full Ubuntu sanitizer CI after this change: NOT RUN. Build 344 excerpts also show a functional test stderr mismatch for block storage and an expiry message during fuzzing. The exact test and terminating fuzz diagnostic remain unconfirmed.

Build 344 follow-up on Linux x86_64. Rebuilt test_bitcoin-qt with Qt 6.8.4 and verified that moc_sendcoinsdialog.cpp dispatches bool. CTest test_bitcoin-qt PASS (1/1). Reproduced tool_purity_signet_miner.py --descriptors failing at the first node shutdown with 5.4 GiB free. Same test with the updated framework and existing release binaries PASS. Mock shutdown checks accepted the exact Signet advisory and rejected both additional stderr and a regtest advisory. Native macOS and ARM64 CI reruns NOT RUN. Fuzzer exit 1 remains unresolved. The supplied expiry messages do not identify a failing target.

Build 344 fuzz follow-up. The user reported wallet_create_transaction as the only target without a return record. The original runner buffered stderr until subprocess completion, so the missing record does not distinguish slow replay from a stall. A local stand-in executable verified 217 synthetic targets run exactly once with wallet first, unchanged seeded and empty corpus arguments, a four-worker subset without the wallet target, and exit 9 causing runner failure with timing diagnostics. Real sanitizer corpus replay after rescheduling and Buildkite rerun NOT RUN.
