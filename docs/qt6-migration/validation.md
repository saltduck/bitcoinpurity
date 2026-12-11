# Qt 6 migration validation — recovery record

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
| Buildkite | Build 339 draft payloads NOT RUN. Check execution evidence from the ready-for-review run. The external pipeline configuration has not been inspected. |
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
