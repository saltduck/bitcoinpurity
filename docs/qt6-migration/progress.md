# Qt 6 migration progress — recovery record

## Linux ARM64 release acceptance · 2026-12-14 Melbourne

Built and packaged the local ARM64 release candidate with static Qt 6.8.4 and glibc 2.28. Verified all 29 notice-directory files, ran the extracted daemon, CLI and GUI in an offline Cortex-A72 guest, and passed both ELF checks on all three AArch64 binaries. The ARM64 LIEF wheel requires a newer libstdc++ symbol than the runtime image provides. The release workflow now checks the ARM64 archive in a separate job using the same pinned LIEF version. See [validation.md](validation.md#linux-arm64-release-workflow-follow-up).

## Linux release candidate follow-up · 2026-12-14 Melbourne

Reproduced and corrected Linux release build failures for OpenSSL's Perl requirements, pkgconf 1.4.2's version probe, and mixed GCC toolsets. Declared the three XCB runtime packages needed to launch the extracted GUI on the workflow runner. Scoped the older glibc POSIX shared-memory dependency to the GUI in the ELF dependency check. Added the missing xcb-util-cursor notice and verified the linked code and its notice in the packaged candidate.

The local x86_64 manylinux glibc 2.28 candidate passed the extracted binaries' hardening and symbol checks, the GUI and mining-template smoke test, and the packaged SQLite/BDB wallet smoke. All 29 notice-directory files match the candidate source, and the recipient reproduced the Qt 6.8.4 source companion. Linux ARM64 workflow syntax passed. See [validation.md](validation.md#linux-x86_64-release-workflow-follow-up).

## Additional acceptance on the current PR head · 2026-12-14 Melbourne

Generated the source package on `463acd77ef9c` and verified that all 17 Qt patch files and 28 notice-directory files match the committed tree. The recipient reproduced the Qt 6.8.4 source companion byte for byte from the extracted source. The full legacy-wallet functional case also passed with the pinned Berkeley DB 4.8.30 and the previous-releases job's seed. See [validation.md](validation.md#source-packaging-on-the-current-pr-head).

The Debian 12 Clang 16.0.6 no-wallet Depends build passed with static Qt 6.8.4, DATUM and SV2 enabled. Its 141 CTest entries, ten selected functional invocations and the shared kernel genesis smoke passed. All six project hardening targets passed. The hosted CI run remains open. See [validation.md](validation.md#debian-bookworm-no-wallet-depends-build).

## Buildkite acceptance follow-up · 2026-12-14 Melbourne

Build 346 concluded at 22 passes and five failures on `463acd77ef9c`. The complete 217-target fuzz replay, MinGW deploy, ARM64 Depends and lint all ran and passed. The hosted ASan GUI test reached the same quirc loop exit already fixed in the local worktree. Verified the MSan timeout in the P2P test log and the previous-releases exit from the legacy wallet tool. See [validation.md](validation.md#buildkite-346-final-results).

The local wallet test now checks stderr and preserves the actual diagnostic on a failed tool invocation. Its full descriptor and legacy functional cases passed under Clang ASan/UBSan/integer with system BDB 5.3. All three standalone salvage checks passed with pinned BDB 4.8.30. The same sanitizer build passed the v1 P2P functional case with the failing hosted job's random seed. Hosted previous-releases and MSan validation remain open.

Local sanitizer CTest passed 155 of 156 entries. The GUI entry was the sole failure after all its assertions passed. LeakSanitizer traced the report to the system libproxy backend during an automatic update request. Disabled the automatic update and broadcast checks in the GUI test entry point. The rebuilt GUI suite passed twice with the CI sanitizer settings, including an 86-second run with the QR, HTTPS and SOCKS5 tests.

## Buildkite follow-up · 2026-12-12 Melbourne

Build 345 was canceled. Build 346 on PR #143 head `463acd77ef9c` imported all 27 workflow jobs. Reviewed both the live importer configuration and the failure logs. The tidy job stopped while the agent tried to write its shared global Git configuration. The no-wallet job reached container setup and stopped on a concurrent Docker image prune. The local container script now logs a prune failure and proceeds to start the build container. A simulated prune conflict reached the test entry point and exited successfully. The container-start failure control still propagated its exit code. See [validation.md](validation.md#buildkite-345-and-346).

On build 346, the native ARM64 macOS job built the pinned Qt configuration and passed the GUI and functional suites. This supplies native CI evidence for the checkbox slot fix from build 344. The macOS x86_64 cross build also passed after the framework-header fix. Windows x64 SV2 passed with static Qt 6.8.4 for both the SV2/DATUM-enabled build and the build without either backend, verifying the CMake version argument changes. The dedicated dynamic Qt 6.8.4 Windows job passed setup, build and GUI tests.

Reproduced the build 344 Qt array alignment report with the original suppression file in a local Ubuntu 24.04 GUI sanitizer build. With the current suppression, the suite exposed a quirc wrap on loop exit and Qt 6.4.2's SOCKS5 refusal error mapping. A bounded histogram loop and a version condition based on the Qt 6.5.3 mapping fix passed the local GUI CTest. The hosted sanitizer matrix still needs to run with both changes.

The no-wallet GUI test and libbitcoinkernel smoke passed on the local Ubuntu build. The isolated wallet fuzz replay finished with exit 0 after 27 minutes 46 seconds using the build 344 corpus. The hosted multi-worker replay and pinned no-wallet matrix remain open.

## Cloud handoff · 2026-12-12 Melbourne

See [handoff.md](handoff.md) for the current state and next actions. Earlier entries below are chronological evidence. The migration remains open. PR [#143](https://github.com/saltduck/bitcoinpurity/pull/143) received six fixes through `1e6d8f5e2a7fb49028b104da142f97b4b19e9dcf`. Build [345](https://buildkite.com/marvin-hong/bitcoin-purity-ci-advanced/builds/345) was running at the handoff snapshot. Verify the newest PR head separately. The seven original working-tree edits match this remote revision exactly. No migration fix remains local only.

Build 344 failed seven jobs. Changes cover MinGW link order, Darwin framework diagnostics, lint, Qt integer sanitizer reporting, the checkbox slot, Signet disk warnings and fuzz scheduling. The wallet replay timeout is still under investigation. The API now provides job logs. Restrict the credential to read-only scopes before routine use.

This is a partial reconstruction from the chat after workspace reconnection. The previous detailed progress log is outstanding.

Recovered feature/qt6-migration on baseline 9669f2786d8fb7a7fbc889c549c3165ce9bf44bd. Restored the 130-path migration delta from the verified unmarked candidate into the working tree. A local recovery branch retains the standalone candidate commit. The seven existing edits outside that delta retain their original diff hash. Restored plan.md verbatim from the maintainer's original attachment.

Windows recipient rebuild and native marker verification passed. The Windows candidate and recipient ZIPs each carry all 21 source notices. On macOS both Darwin targets built successfully for candidate 8f6d423bccb2. The app ZIP and binary tar for each target passed the 21-file comparison. Native Intel Mac runtime remains NOT RUN. See validation.md.

Next actions: reconcile this recovery record with the previous progress and validation logs if recovered, review notice coverage against linked components, and complete outstanding release acceptance. The user reported 499 MB free before proposed remote cleanup. Space reclaimed has not been verified.

Recovered the Windows a0036c0131ef GUI linker response file and mapped its four named Qt-bundled third-party archives to repository notices. The maintainer confirmed the Windows candidate build directory was cleaned. Same-revision link-input review is deferred until a future build of this candidate supplies a response file. Save build/src/qt/CMakeFiles/bitcoin-qt.dir/linklibs.rsp outside the temporary distsrc tree before cleanup.

Restored historical platform results from maintainer output, including glibc 2.31 GUI tests, four additional Linux cross-builds, both Darwin builds, Windows MSVC tests, PE hardening, MinGW LTO and Qt source archive equality. Their revisions are recorded in validation.md. Cross-platform independent release reproducibility and same-revision component review remain open.

Compared the candidate's official update verification implementation with the baseline. Signature and artifact verification code matched, while the updater changes were confined to platform selection and unsupported-platform reporting. Added scoped release gates to validation.md. Further evidence is needed for Buildkite, native runtime floors, physical camera capture and independent release hashes.

Validated the candidate CI and release YAML job graphs and local helper paths. All 18 job definitions parsed and the macOS Qt build helper passed Bash syntax checking. No hosted workflow was triggered.

Correction: Buildkite build 339 reported 27 green check wrappers for draft PR #143. All 12 workflow job definitions exclude drafts. Build/test payloads were skipped (NOT RUN). Marked PR ready for review to enable normal PR CI. Remaining release gates include independent unsigned artifact reproduction, unsupported-by-available-hardware runtime checks, physical camera validation and distribution review.

PR #143 is ready for review and labeled full-ci. Await a new CI run for the non-draft event and confirm execution of build/test steps before recording results.

Confirmed that #340 used the correct commit but the wrong event for a feature-branch CI run. Record #340 as NOT RUN. Use the Buildkite CI pipeline with explicit CI workflow and dispatch metadata; genuine job execution is still pending.

Build #341 scheduled the CI matrix. Multiple failures were reported across jobs including Linux no-wallet and macOS Qt. Need raw Output for representative failed jobs to identify the first failing command before changing build code or retrying.

Buildkite #341 has at least two distinct failure causes. The Linux no-wallet agent ran out of space preparing mise. The native macOS job compiled Qt Base and failed on __yield. Updated .github/scripts/build-macos-qt.sh locally to apply the existing Qt upstream fix used by Depends before configuring Qt Base. Agent storage remediation and a native Apple Silicon build with the updated script are pending.

The maintainer confirmed the Linux Buildkite agent v10614 had 73M available on its 96G root filesystem, with plentiful inodes. Identify the largest consumers on this host before selecting cleanup targets and retrying the no-wallet job.

The maintainer reported clearing disk space on v10614. Retry the failed no-wallet job in build 341 and verify the build/test steps. The macOS compiler fix is separate.

The macOS SV2 matrix log shows the same Qt Base __yield failure and uses the shared macOS Qt build script. Windows SV2 found static Qt 6.8.4 but passed a truncated exact-version argument to CMake. Quoted the full argument locally in both the SV2-enabled and SV2-disabled Windows configure commands. Both platform fixes await native CI runs on an updated commit.

Reproduced the Windows version-argument split with PowerShell on Linux and confirmed that both fixed SV2 workflow command lines preserve the exact Qt version. Validated the headless Linux daemon and CLI from a clean export of d8cb97d201 with wallet, GUI, DATUM and SV2 disabled. Both built, had no Qt dependencies, and passed seven selected P2P, proxy and RPC functional test invocations. See validation.md for commands and scope. Next verify the GUI TLS/proxy matrix separately and run the fixed SV2 workflows on their native agents.

### Phase checklist

The baseline is `9669f2786d8fb7a7fbc889c549c3165ce9bf44bd`. Each checkbox below denotes acceptance of the entire phase. Individual results and their revisions are in validation.md.

| Phase | Recorded evidence | Next acceptance item |
| --- | --- | --- |
| [ ] 0 · Audit | Baseline, migration delta and upstream compiler and platform patch inventory recorded | Reconcile the original detailed audit. |
| [ ] 1 · GUI source | Qt 6 GUI builds and runtime checks on Linux, macOS ARM64 and Windows x64. Virtual mixed-DPI transitions passed | Verify moving windows between physical displays with different scaling. |
| [ ] 2 · Depends | Shared 6.8.4 source pins, host/target recipes and cache invalidation verified. All nine Guix HOST configurations resolve both pins on the current PR head | Tie release-target builds and native-tool executions to the final revision. |
| [ ] 3 · HTTPS and proxy | System Qt TLS, signed manifest, loopback certificate failures, SOCKS5 and artifact checks passed | Verify required backends on final pinned platform builds. |
| [ ] 4 · Multimedia | System Qt 6.8.2 QR file and synthetic video-sink tests passed, including post-cancel handling | Exercise capture and decode with camera hardware. |
| [ ] 5 · MSVC | Build 346 passed the static SV2 and both dedicated Windows Qt jobs. Historical CTest and plugin relocation checks passed | Verify the final package and minimum Windows runtime. |
| [ ] 6 · CI | Build 346 completed 22 of 27 jobs successfully, including the full fuzz replay, lint and pinned Linux jobs | Resolve the five failures recorded in validation.md and run the matrix on a candidate carrying the local fixes. |
| [ ] 7 · Guix | Historical target builds, recipient source archive equality and Qt patch preprocessing verified | Compare unsigned output hashes from independent builds of the same source. |
| [ ] 8 · Packaging | Linux, Darwin and Windows artifact and notice checks recorded by revision | Verify remaining runtime floors, 28 notices in new artifacts, and configuration-specific license coverage. |
| [ ] 9 · Wallet and GUI data | Pinned Qt 5.15.19 → 6.8.4 → 5.15.19 Linux GUI round trip passed for encrypted SQLite and BDB wallets and widget state | Coin control, proxy settings and a published Qt 5 SQLite round trip passed. A published Qt 6 counterpart is still unavailable. |
| [ ] 10 · Regression | Pinned Linux CTest passed 155/155 with both mining backends. Seven historical functional cases still need privileged or network fixtures | Close sanitizer, feature-specific and remaining platform matrix entries. |
| [ ] 11 · Finalization | Qt 5 branches retained pending the required validation | Remove obsolete Qt 5 support after the preceding gates are satisfied. |

### Upstream references recovered from the Bitcoin Core repository

| Change | Verified upstream merge commit | Purity application |
| --- | --- | --- |
| [#30997](https://github.com/bitcoin/bitcoin/pull/30997), switch to Qt 6 | `639279e86a6edd6cb68e8cf077d14337bcd13959` | The cross-build follows the split between shared module metadata (`248613eb3ee034bf143821a51635e697dc114e6c`) and native build tools (`ab399c4db2e98aee8e01323c4c6cca48b520dc7f`). The target recipe selects Purity's TLS backend and enables SOCKS5 for official downloads. The intermediate upstream 6.7.3 version was excluded. |
| [#35709](https://github.com/bitcoin/bitcoin/pull/35709), Qt 6.8.4 inputs | `bc49bd154a31b285c0f89be51767a424ac380924` | `depends/packages/qt_details.mk` matches this upstream revision byte for byte, including all six SHA-256 values. |
| [#37103](https://github.com/bitcoin/bitcoin/pull/37103), missing declaration for getenv | `9846bf760be0104ff1f40f790737ab7d522b3941` | Both Qt recipes apply `fix_missed_headers.patch`. The patch matches upstream after ignoring trailing whitespace and adds stdlib.h to qsimd.cpp. |

### Additional upstream Depends adaptations verified on the current PR head

| Upstream commits | Purity application |
| --- | --- |
| [d7e972a90d59](https://github.com/bitcoin/bitcoin/commit/d7e972a90d59bbf705bd06f5d2606cccd1dcdcf9), [3cb4d6066b83](https://github.com/bitcoin/bitcoin/commit/3cb4d6066b83348411c43587605b624f067dbbf3) and [473e5f8efcda](https://github.com/bitcoin/bitcoin/commit/473e5f8efcdabc584b99f72c364cf15afad1ca97) | The target recipe applies the six GCC 16 header and template patches. Their patch bodies match upstream, with hunk positions adjusted for Qt 6.8.4 where needed. |
| [3aeccb7d739c](https://github.com/bitcoin/bitcoin/commit/3aeccb7d739c7e9a82c95fbc8f5647ea85a79635) | The Apple Silicon `qyieldcpu.h` patch matches upstream and is applied by both Depends recipes and the native macOS Qt helper. |
| [6848ed56dc5f](https://github.com/bitcoin/bitcoin/commit/6848ed56dc5f2c0f7cf8d67271896f81116352ec) | The static XCB fixes match the upstream patch body. The target recipe also enables HTTP, SOCKS5 and the platform TLS options used by Purity. |
| [8558902e576e](https://github.com/bitcoin/bitcoin/commit/8558902e576e2c2d66f6083b66953dd6cc464de4) | The pinned Qt Base source already has the Windows 11 spinbox size fix and removes the old forced-width property. Purity registers the pinned Qt release's modern Windows style plugin in static builds. |
| [bitcoin/bitcoin#32764](https://github.com/bitcoin/bitcoin/pull/32764), `d472a7798ac1ef0d7fe1fa11709e2cd2f9c6b4f3` | The separate LLVM-only Guix Darwin transition is outside this migration. The existing Guix toolchain is retained and its Qt native compiler settings are passed separately to Depends. |

The Linux x86_64 system Qt 6.8.2 GUI and GUI test executable built from c2242a3bc3. Loopback TLS, authenticated SOCKS5, proxy failure, redirect policy, artifact verification, cancellation, resume and QR image round-trip tests passed. The opt-in GUI test retrieved the live signed official manifest successfully. The release pin rejected Qt 6.8.2 when 6.8.4 was required. A separate Qt 5.15.15/6.8.2 widget probe preserved window size and transaction-header layout in both directions. Physical camera capture and the exact-version application and wallet round trip remain open. Depends cache invalidation passed for changes to version, source digest, shared patch, target options and native tool options.

Release blocker found in a separate Linux QSettings text-value probe: a saved non-ASCII data-directory string becomes unreadable to the older Qt reader after the Qt 6 writer syncs it. Verified the application's actual key and audited the pinned Qt 5.15.19 and 6.8.4 serializer source. Next verify the exact library pair and a writer-side solution that existing releases can read, including when an unrelated setting triggers the rewrite. Wallet content and database compatibility are separate checks.

The default system-Qt Linux functional run finished with 307 passes, 65 skips and zero failures. All 155 CTest entries passed. Debug bitcoin-tx failed FORTIFY under -O0; the separately optimized Release bitcoin-tx passed the unchanged security check.

Reproduced the INI downgrade failure with the exact Qt 5.15.19 and 6.8.4 libraries. Added a private compatibility switch to the bundled Qt INI writer and enabled it in BitcoinApplication. The Depends target recipe, native macOS helper and MSVC overlay share one patch. It uses Qt's existing hexadecimal escape branch and leaves upstream behavior in place for consumers without the switch. Added OptionTests::legacyIniEncoding to exact-version GUI test configurations and updated the source/rebuild notice. The standalone QtCore round trip now passes with old and new readers in separate processes. This result covers specific preference values. The unpatched system-Qt downgrade case, whole-wallet compatibility and fully rebuilt release GUI/package checks remain open.

Verified bidirectional payment URI frame compatibility between the baseline Qt 5.15.19 and migrated Qt 6.8.4 readers/writers using a Unicode label. Frame bytes matched and partial reads preserved position. Updated validation.md with the source revisions, commands and digest. Exact-version full GUI wallet and persistent-data round trips remain the next compatibility gate.

Exact-version recent receive request payload check passed in both directions, including amount, date, Unicode strings and opaque binary content. The Qt 5 and Qt 6 records matched byte for byte. Documented commands and digest in validation.md. Loading and displaying those records from synthetic SQLite and BDB wallets remains open.

The Qt 5 and Qt 6 receive-request records survived closing and reopening a synthetic SQLite wallet through CWallet. The opposite exact-version Qt reader decoded each recovered payload. Remaining coverage includes BDB, display in the GUI and opening whole wallets with both application revisions.

The baseline daemon, migrated system-Qt GUI and baseline daemon reopened the same encrypted SQLite descriptor wallet in succession. A baseline-created PSBT was signed, broadcast and confirmed on isolated regtest by the migrated build. After downgrade both the original wallet and a restored backup retained balances, Unicode labels and history, accepted the changed passphrase and signed fresh PSBTs. Added commands and scope to validation.md. Next cover BDB and both pinned GUI builds.

The encrypted Berkeley DB 4.8.30 legacy wallet passed baseline daemon → migrated system Qt 6.8.2 GUI → baseline daemon testing, including backup restoration and signing after downgrade. The passing setup explicitly reopened the new baseline wallet before funding. Two earlier baseline-only setups returned insufficient funds, documented in validation.md. Only the two migration tracking documents changed in this iteration. Next cover both pinned GUI runtimes and investigate initial funding independently of the migration.

Controlled first-funding checks reproduced the same encrypted legacy-wallet failure in the baseline daemon and migrated system-Qt GUI. A newly encrypted BDB wallet had no reported birthtime, advanced 105 heights and recorded zero transactions. Both the reopen-before-mining and unencrypted controls recognized all 105 payments. Wallet creation connects the legacy first-key notifier after initial key generation. Recorded the evidence in validation.md. This predates the Qt migration; a wallet-engine fix is outside its implementation boundary. Pinned application GUI testing remains open.

Verified recovery for the baseline encrypted BDB first-funding issue on both the baseline daemon and migrated system-Qt GUI. Reload alone left all 105 coinbases missing. After unlocking and explicitly rescanning the retained blocks, both wallets recognized every coinbase and preserved their balances across another reload. Only validation.md and progress.md changed. Pinned release GUI-to-GUI validation remains open.

Started the fixed-version Linux GUI wallet validation builds in fresh temporary directories. QtBase 5.15.19 and patched 6.8.4 both configured with GUI support, and the two matching QtTools source archives passed checksum verification. The existing exact-version builds had only QtCore. Next finish the runtime builds, build each application against its matching Qt and check the loaded library versions during the wallet round trips.

The pinned Linux GUI wallet round trip passed for both encrypted SQLite descriptor and Berkeley DB legacy wallets. Each GUI process loaded its expected Qt libraries and offscreen plugin. Both formats passed funding, signing, confirmation, passphrase change, Unicode labels and paths, backup restoration and signing again after downgrade. The exact-version widget probe preserved window size and the transaction header layout in both directions. Updated the phase 9 row and validation.md. Published release comparisons, common-source controls and the remaining GUI-specific behaviors remain open.

Both pinned GUI wallet round trips passed with explicit input selection, specified change and a binary PSBT file at a Unicode path. Downgrade and backup restore preserved the confirmed transaction and spendable change for both database formats. Updated validation.md with commands and assertions. Interactive coin-control and file chooser behavior and published-release comparisons remain open.

Both pinned GUIs imported legacy general and onion proxy settings and preserved the distinct endpoints across upgrades and downgrades. Confirmed effective IPv4, IPv6 and onion configuration and credential randomization on all six starts. Updated validation.md with the fixture, commands and limits. Remaining phase 9 checks include interactive dialogs and published-release comparisons.

Verified the custom DisplayBitcoinUnit QVariant in both pinned Qt version orders for all four supported display units. Both readers recognized the original metatype and value after rewriting to a fresh INI file. Updated validation.md with the commands and the scope of the result. Published-release wallet comparisons and interactive GUI checks remain open.

Recent receive requests now have cross-version GUI model coverage for both SQLite and BDB. Qt 6 read the Qt 5 request and added a second one. After downgrade Qt 5 recovered both requests, including their distinct IDs, amounts and Unicode text. Used instrumented temporary binaries, documented in validation.md. Remaining phase 9 work includes interactive dialogs and published-release comparisons.

The Linux GUI regression suite passed against patched Qt 6.8.4 with both wallet engines enabled. The legacy INI encoding regression, TLS backend, proxy and live HTTPS checks all ran. Updated validation.md with the build and CTest commands, resolved libraries and suite totals. The complete CTest matrix on this pinned dual-wallet configuration remains open.

The complete Linux Debug CTest run with pinned Qt 6.8.4 and both wallet engines passed all 154 registered entries. The JUnit report recorded zero skipped or disabled entries. Updated validation.md with commands and results. Next exercise the Python functional suite with BDB enabled to cover applicable legacy-wallet cases skipped in the SQLite-only run.

All 52 functional cases skipped earlier for missing Berkeley DB now pass on the pinned dual-wallet build. Built the optional wallet tool for three cases and supplied checksum-verified upstream Bitcoin Core release fixtures for three others. Recorded exact selection and results in validation.md. Published Purity GUI release comparisons and the remaining platform-specific acceptance criteria are still open.

The verified Linux x86_64 v1.3.1 release GUI passed the encrypted SQLite wallet round trip through the local Qt 6 migration build. The released Qt 5 binary lacks Berkeley DB support, confirmed by createwallet, so the same artifact cannot complete the legacy wallet test. Updated validation.md with asset hashes and scope. The newest published release still uses Qt 5; published-to-published Qt migration remains pending.

All six Linux executables in a fresh shared Qt 6.8.4 Release build passed check-security. The host-linked configuration failed release symbol policy; validation.md records representative imports, Qt dependencies and RUNPATH. On the published Qt 5 baseline, check-symbols passed and an independent inspection clarified the named-main limitation of the hardening checker on stripped files. Final migration Guix build and artifact checks remain outstanding.

Corrected the native Qt 6 GUI examples in doc/build-osx.md and grouped the required CMake flags in doc/build-unix.md. Both guides now identify the pinned Rust prerequisite for default SV2 builds. Recorded the successful system-Qt configure and the unavailable default-feature dependencies in validation.md. Native CI verification remains outstanding.

Built the pinned Linux Qt 6.8.4 GUI tests and daemon with embedded DATUM enabled. Eight mining-page test methods and feature_datum.py passed. Updated validation.md with package versions, commands and the explicit SV2-only skip. The next mining check is the SV2-enabled build with the required Rust toolchain.

Verified the Linux mining GUI with Qt 6.8.4, Rust 1.96.0 and both DATUM and SV2 enabled. All nine mining-page methods passed, including credential masking. DATUM and all three Unix CI SV2 functional configurations passed using isolated regtest fixtures. Updated validation.md with commands and the offline fixture build used after the standard helper attempted to write to a read-only Cargo home. The macOS and Windows SV2 CI jobs still need native runs on a revision containing c2242a3bc3.

The full Linux x86_64 Debug CTest suite passed with pinned Qt 6.8.4, both mining backends and both wallet database formats enabled. All 155 registered tests ran. Updated validation.md with the commands and JUnit counts. Native Buildkite reruns on a revision containing the macOS and Windows fixes remain pending.

All four functional cases previously skipped for unavailable upstream releases passed on the Linux dual-wallet, dual-mining-backend build. Added the verified v0.14.3 and v28.0 fixtures for the UTXO database and wallet migration cases. Recorded commands, fixture setup failures and retry results in validation.md. The earlier default functional run still has outstanding ZeroMQ, USDT and routable-address checks.

The previously skipped ZeroMQ notification test passed with libzmq 4.3.5 and PyZMQ 26.4.0. Updated validation.md with dependency setup, commands and runtime. Seven historical functional skips remain: five USDT cases require a BPF-capable test host and two bind/discovery cases require isolated routable-address fixtures. The current executor lacks those prerequisites.

Verified the b731ab9a8f90 Qt source companion from a clean checkout and then from the extracted application distribution. Both archives matched exactly, all 17 tracked Qt patch-directory files and 21 notices survived packaging, and an altered input was rejected. Recorded commands and hashes in validation.md. Independent Guix unsigned binary reproduction still requires a second build of the same revision.

Exercised the actual Depends Qt preprocessing rules using the b731ab9a8f90 recipient sources. Native Linux, cross Linux, MinGW LTO and native Qt build-tool patch stages passed. Confirmed the QSettings compatibility change in all three target trees and the Windows LTO fix in the MinGW tree. Recorded commands and the bounds of the check in validation.md. Independent same-revision binary rebuilds are still pending.

Found four missing upstream texts while reviewing components compiled into QtCore, QtGui and QtNetwork. Added the forkfd, MD4C, libpsl lookup and Public Suffix List licenses under share/qt/notices and identified their uses in README.txt. Verified the files against pinned Qt Base and a local Linux packaging round trip. Historical 21-file results still describe their original artifacts. Check the expanded set against each new release artifact and continue reviewing configuration-specific components.

Added the two license texts, copyright list and binary distribution acknowledgment identified by Qt for builds using bundled libjpeg-turbo. The native Windows configuration log selects that dependency. Verified the texts against pinned Qt Base and checked all 28 notices in local ZIP staging. Actual final-package component and notice checks remain pending.

Verified deterministic generation of all 129 application translation catalogs and their Qt resource at a fixed source epoch with different paths and mtimes. Loaded every catalog at runtime and confirmed a Simplified Chinese wallet translation. Documented the local scope, commands and hashes in validation.md. Independent unsigned release archive comparisons remain pending.

Verified the camera-enabled dialog's Qt 6 video sink with controlled frames on Linux system Qt 6.8.2. Preview, QR decoding, single acceptance and ignoring frames after acceptance or cancellation passed in repeated runs. Updated validation.md with probe configuration and coverage. Physical device selection, permission prompts and capture on a camera-enabled release configuration remain pending.

Verified QR image copying and Unicode text replacement using the application's GUI code and Qt 6.8.4 on both minimal and offscreen plugins. The copied image decoded to the exact source URI. Recorded the commands and limits in validation.md. Cross-process clipboard exchange on native desktop platforms remains unverified.

Confirmed cross-process QR image and UTF-8 text clipboard exchange on an isolated X11 display using system Qt 6.8.2. An external xclip client obtained the PNG, a second application probe decoded the exact URI, and the original process received replacement Chinese text. Recorded the commands in validation.md. Native clipboard evidence on other desktop backends remains pending.

Verified GitHub release selection with synthetic artifacts and the workflow's actual checksum and updater manifest steps. All three Qt source companions were checksummed and selected for attachment. Four application downloads entered the updater manifest. Missing or empty companions were rejected on all three platforms. Updated validation.md with scope and results. Real release artifact and independent builder comparisons remain pending.

Fixed three migration lint findings in the macOS Qt helper, Guix source companion writer mode and Qt proxy test port formatting. All 15 selected repository lints and the pinned Linux GUI CTest passed after the fixes. Updated validation.md with selection and scope. The remote PR still needs CI on a revision carrying these changes.

Fixed the pinned Qt Depends CI environment script so exporting the architecture-specific container name preserves uname errors. Verified both architecture names, failure propagation and the entire repository shell lint with CI's ShellCheck 0.8.0. Updated validation.md. Buildkite lint on the revised branch remains pending.

Verified the Python portion of lint with CI's pinned tools in a clean checkout. Ruff, mypy and encoding checks passed. The repository dead-code scan reported the same three findings as the migration baseline, with none in either changed Python file. Recorded commands and scope in validation.md. Full hosted CI validation remains outstanding.

Reviewed both added diagnostics from the pinned CI spelling checker against the migration baseline. They identify a consensus algorithm name and an intentional truncated-download fixture. Recorded the comparison in validation.md. The advisory results required no code changes; the complete hosted lint job remains pending.

The full local ci/lint/06_script.sh entry point passed in a clean clone on the migration commit range with all pinned lint tools present. Advisory spelling and dead-code output is tracked separately. Recorded scope and invocation in validation.md. The hosted PR merge-commit job still requires a run on the revised branch.

The pinned Linux Qt 6.8.4 GUI suite passed under Clang 19 ASan and UBSan with leak detection enabled. A second run passed with no leak suppressions. Updated validation.md with configuration, runtime verification and the distinction from the outstanding full CI sanitizer matrix.

Completed the full Clang 19 ASan/UBSan Linux build. Of 155 CTest entries, 154 passed including the pinned GUI. An isolated rerun confirmed the sole failure, a 640-byte Berkeley DB leak in wallet_tests. Recorded both runs and allocation stacks in validation.md. Next compare with the migration baseline before attributing the leak. Native macOS and Windows CI still need to exercise the local fixes.

Reproduced the wallet_tests leak on the pre-migration baseline with the GUI disabled. The four Berkeley DB allocation stacks match the candidate by test and source line. Recorded the baseline build and result in validation.md. Keep the full sanitizer run marked failed and track this pre-existing wallet issue separately. Native CI on the revised macOS and Windows workflows remains pending.

Verified QR widget rendering and decoding at four display scales with pinned Qt 6.8.4 on Linux, including fractional scaling. The GUI test suite also passed at 125% and 200%. Updated validation.md with geometry, commands and scope. Moving windows between mixed-DPI displays still needs a desktop test.

Moved the same Qt 6.8.4 QR widget between 96- and 144-DPI virtual screens and back. Both screen transitions, pixel dimensions, frame placement and QR decoding passed. Recorded the virtual screen configuration and command in validation.md. Native mixed-DPI desktop behavior still needs verification.

Verified the Linux Freedesktop notification payload across a private D-Bus session with system Qt 6.8.2. The receiver matched the Unicode title/body, timeout and every icon byte. Recorded configuration and scope in validation.md. Visible desktop presentation and a pinned Qt 6.8.4 D-Bus-enabled run remain pending.

Verified the application's notification component with pinned Qt 6.8.4 and runtime-loaded libdbus in a fresh build. The private session bus receiver matched the full notification and RGBA payload. Updated validation.md with the exact configuration and result. Native desktop presentation remains pending.

Built the complete Qt 6.8.4 Linux GUI with D-Bus enabled and verified both sides of a regtest wallet transfer through an independent notification receiver. The incoming notification preserved the amount, wallet name and Chinese address label. The GUI stopped cleanly. Updated validation.md. Visible desktop popup presentation remains pending.

Confirmed visible X11 presentation of the pinned GUI's regtest incoming transaction with the Dunst notification server. X11 reported a mapped popup, and a screen capture showed the expected amount, recipient and Unicode label. Documented the OCR rerun and platform scope in validation.md. Wayland and other native platform notification checks remain pending.

Verified the complete pinned GUI loads its Simplified Chinese translations when launched with -lang=zh_CN. A real regtest transfer generated localized incoming and outgoing notification titles, translated field names and the unchanged Unicode address label. Updated validation.md with observed text and the distinction from date locale formatting. Native platform CI remains pending.

Confirmed the transaction date follows the system regional setting and matched the pre-migration format in four locales. With both the system locale and GUI language set to Simplified Chinese, the full Qt 6.8.4 regtest notification used a numeric year/month/day date. Recorded comparisons in validation.md. Native platform CI remains pending.

Exercised the Linux x86_64 release workflow packaging step twice with the local Release binaries. Both extracted tarballs matched all 28 source notices, six executables, README and COPYING. Archive bytes matched across distinct staging directories, notice mtimes and umasks. Added commands and hash to validation.md. Independent binary builds and final Guix artifact checks remain pending.

Ran the release workflow's executable version checks and feature_ipc_gui.py against the extracted local Linux archive. The GUI's regtest RPC, block generation, next block template and shutdown checks passed. Recorded the commands and shared runtime scope in validation.md. Final static release artifact and ABI validation remain pending.

Confirmed the cloud executor lacks Guix and sufficient store space for the final Linux build. Prepared and locally verified a small baseline-dependent Git bundle of df7c099eb7 for the maintainer's Mac-to-builder route. Updated validation.md with prerequisite, digest and verified import. Next build that exact revision on the Guix host and retain its manifest and ELF check results.

Confirmed the generated x86_64 and AArch64 Linux Depends toolchains select Qt major 6, require 6.8.4 and point CMake at the target prefix. A clean NO_QT=1 control disabled the GUI and omitted the Qt pin. Updated validation.md with test scope and the corrected isolation of the headless probe. Final Guix binaries remain pending.

Fixed Windows release ZIP assembly in .github/workflows/release.yml and .github/scripts/package-windows-zip.py. PowerShell Compress-Archive produced different bytes when only an input timestamp changed. The revised workflow produced identical ZIPs across two fixture directories and preserved all staged files through Expand-Archive. Recorded scope and results in validation.md. The native Windows release workflow still needs a run on this change.

Normalized both native Darwin workflow tarballs and app ZIPs in .github/workflows/release.yml and contrib/macdeploy/macdeployqtplus. Local ARM64 and x86_64 fixtures produced matching archive bytes across timezone or staging metadata differences and preserved a framework symlink and executable mode. Updated validation.md with scope and commands. Native Darwin deployment and signing still require a macOS run.

Rechecked the full local lint entry point after the Windows and Darwin packaging changes. The complete migration commit range passed. Advisory output matched the previous run, and the new Windows ZIP writer passed targeted Ruff and mypy checks. Documented the existing macdeploy import-style advisory in validation.md. Native release jobs and hosted CI remain pending.

Fetched and repackaged the actual upstream MSVC and macOS Qt modules twice. Both platform source companions reproduced byte for byte on Linux. Verified all nine module entries against their pinned Git commits and checked that the platform patches apply to the archived sources. Added commands, hashes and scope to validation.md. Native binary CI and independent release builds remain pending.

Verified that the macOS source companion preserves all 24 selected third-party license and attribution files for Qt Multimedia and Shader Tools. Traced the Darwin backend and shader compiler dependencies in the pinned source. Recorded the boundary of this check in validation.md. Final native app dependency inventory and license sign-off remain open.

Extended native Darwin release verification to inventory every Mach-O image in the extracted app, verify the requested architecture and reject absolute non-system install names. Added contrib/macdeploy/check_bundle.sh and wired it into both existing Darwin release verification blocks. Local architecture and dependency fixtures passed the expected positive and negative controls. Recorded results in validation.md. Native artifact results and license sign-off remain open.

Extended contrib/macdeploy/check_bundle.sh to resolve explicit executable-relative and loader-relative Mach-O paths in the extracted app. Linux fixtures covered spaces in member names, missing files and links to files outside Contents. Native Darwin release inspection and both post-fix native SV2 CI jobs remain pending.

Prepared a Git bundle of revision 91f36ade72 for native CI diagnosis and verified checkout against the remote migration branch in an isolated repository. Next action is native execution of the corrected macOS and Windows SV2 jobs.

Buildkite 342 ARM32 stopped at Qt preprocessing. Changed depends/packages/qt.mk to enter qtbase in a subshell for the INI compatibility patch because BusyBox patch rejects -d. The arm-linux-gnueabihf qt_preprocessed target passed locally with BusyBox patch. Full ARM CI rerun remains pending.

Buildkite 342 native ARM64 failed while Depends selected the host makefile, before Qt preprocessing. Reproduced the reported error for empty and invalid HOST inputs. Await the actual make invocation and config.guess/config.sub diagnostics from the job before changing host selection.

Build 342 ARM64 log lines 1913–1915 confirmed that config.guess could not create a directory in the inherited agent TMPDIR. Updated ci/test/02_run_container.sh to omit that variable from Docker's env file and ci/test/03_test_script.sh to propagate probe failures before exporting HOST. Verified native detection, explicit cross HOST and failure handling locally. Next action is the ARM64 CI rerun with this fix.

Build 342 native macOS ARM64 reached project configuration with pinned Qt. Qt's plugin finalizer used PRIVATE linkage after the project used plain linkage on bitcoin-qt and test_bitcoin-qt. Changed both executable declarations and the optional bitcoin-gui declaration in src/qt/CMakeLists.txt and src/qt/test/CMakeLists.txt to PRIVATE. Plugin selection and finalization remain enabled. Next action: rerun the native macOS GUI job.

Build 343 reached blockview.cpp compilation. The pinned QtGui header encountered missing Qt 6 Core types while the compiler searched a general Homebrew include directory. Updated src/qt/CMakeLists.txt to prefer the selected framework path for Darwin Qt 6 GUI C++ and Objective-C++ builds. Verified framework lookup with competing module headers using Clang's ARM64 Darwin target. Native job rerun and exact identity of the runner's conflicting header remain pending.

Build 343 macOS SV2 reached the Qt tests. The SOCKS5 refusal returned UnknownNetworkError. Updated the test to accept this observed macOS mapping and reserve the direct listener before releasing the proxy port. Authentication, proxy-side destination lookup and fail-closed checks remain active. The pinned Linux GUI test passed; rerun native macOS SV2.

Build 343 Win64 dynamic stopped before CMake while MSYS2 synchronized package signatures. Both Windows Qt setup paths now use .github/scripts/install-msys2-svg-tools.sh to reuse working renderers and retry a failed pacman invocation up to three times. Native rerun pending.

Build 344 Win64 cross failed linking bitcoin-qt.exe. Added bcrypt to the MinGW CURL::libcurl link interface in src/datum/CMakeLists.txt to order the import library after static curl. A focused MinGW link reproduced the failure and linked with the fix. Full cross deploy rerun pending.

Build 344 macOS cross failed on QtGui qevent.h shadow warnings after the framework precedence change. Restricted -F to native Qt 6 framework builds in src/qt/CMakeLists.txt and marked the Qt module include prefixes as system headers there. Cross builds retain CMake's -iframework. Rerun macOS cross and native CI.

Build 344 GitHub checks reported failures for lint, macOS native GUI, ARM64 Depends, ASan and fuzz. Fixed locally reproduced executable mode and locale violations in the MSYS2 and Darwin bundle scripts. Obtain the first diagnostics for the remaining jobs and rerun lint.

Build 344 integer sanitizer reported the Qt array alignment mask conversion. Scoped a UBSan sign-change exception to the distribution Qt 6 qarraydata.h header and verified a separate signed conversion still fails. Await full sanitizer rerun, fuzz target failure context, ARM64 failing test name and native macOS error text.

Build 344 follow-up. The two-state custom change checkbox now uses toggled(bool) with a single slot signature across Qt versions. Signet tests accept the exact 9 GB startup advisory for the node's blocks directory when otherwise expecting empty stderr. Preparation still requires unpruned history. Local GUI and miner checks passed. Rerun native macOS and Linux ARM64 and identify the failing fuzz target before changing expiry handling.

Build 344 reached the job deadline with 216 of 217 fuzz targets reporting a return. Schedule wallet_create_transaction first during replay and log worker start, elapsed time and exit status at DEBUG level. Confirm completion on Buildkite before treating the timeout as resolved.
