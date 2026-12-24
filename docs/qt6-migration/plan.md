# Bitcoin Purity — Migrate Qt 5.15.19 directly to Qt 6.8.4

## 1. Objective

Migrate Bitcoin Purity (`saltduck/bitcoinpurity`) directly from Qt 5.15.19 to Qt 6.8.4.

This is a comprehensive migration covering the entire GUI development, dependency, testing, and release infrastructure, including:

- Qt GUI source code
- CMake build system
- Depends
- Native Qt build tools
- Cross-compilation
- Static Qt linking and plugin registration
- HTTPS, TLS and SOCKS5 support
- Qt Multimedia and QR code scanning
- Windows MSVC and vcpkg
- CI scripts
- Buildkite pipelines
- GitHub Actions workflows
- Guix reproducible builds
- Release packaging
- Security and compatibility regression tests
- Build and dependency documentation

Do not migrate through intermediate Qt versions such as Qt 6.2, 6.5 or 6.7.

The final official release build must use Qt 6.8.4.

## 2. Fundamental requirements

Treat this as a narrowly scoped GUI and build infrastructure migration, not a Bitcoin Core version upgrade.

The following must remain unchanged unless a strictly necessary migration-related adjustment is identified and explicitly justified:

- Consensus rules
- Bitcoin Purity network parameters
- BIP110/RDTS
- ASERT difficulty adjustment
- Deep-reorg parking
- P2P protocol
- Mempool and transaction relay policies
- RPC interfaces and semantics
- DATUM mining functionality
- Stratum V2 functionality
- Wallet database formats
- Berkeley DB wallet support
- SQLite descriptor wallet support
- Blockchain and chainstate formats
- Existing official package verification and software update security policies
- Existing supported build targets

Retain C++20 and the Qt Widgets architecture.

Do not introduce QML, Qt Quick or Qt5Compat unless a concrete requirement is demonstrated and documented.

Do not bundle unrelated dependency upgrades, GUI redesigns, code refactoring or consensus changes into this migration.

Preserve existing minimum operating system and toolchain requirements wherever technically possible.

## 3. Upstream reference implementation

Use the Bitcoin Core upstream implementation as the primary technical reference.

Inspect the following PRs in detail:

### Bitcoin Core PR #30997

https://github.com/bitcoin/bitcoin/pull/30997

`build: Switch to Qt 6`

Use this PR to identify the complete scope of the original Qt 5 to Qt 6 migration, including its prerequisite changes and subsequent fixes.

### Bitcoin Core PR #35709

https://github.com/bitcoin/bitcoin/pull/35709

`depends: Update Qt to 6.8.4`

Use this PR as the reference for:

- Qt 6.8.4 source packages
- Source download locations
- SHA256 checksums
- Qt build configuration
- Updated Qt patches
- Compiler compatibility fixes

### Bitcoin Core PR #37103

https://github.com/bitcoin/bitcoin/pull/37103

`depends, qt: Add missing <stdlib.h> for getenv`

Include this fix where applicable.

Inspect the latest Bitcoin Core master branch for additional Qt 6.8.4-related fixes, particularly those concerning:

- GCC compatibility
- Clang compatibility
- Apple SDK compatibility
- macOS compatibility
- MinGW cross-compilation
- Static linking
- Qt plugins
- Guix builds
- Reproducibility

Record the exact upstream commit hashes used as references.

Prefer adapting the complete, mature Qt 6.8.4 implementation over replaying the historical migration through intermediate Qt versions.

Do not blindly cherry-pick or copy entire upstream files where doing so would overwrite Purity-specific functionality.

For each relevant upstream change, determine whether it should be:

1. Imported unchanged.
2. Adapted for Purity.
3. Excluded because it is incompatible or irrelevant.
4. Replaced by a Purity-specific implementation.

Document these decisions.

## 4. Phase 0 — Repository audit and implementation plan

Before changing any code, inspect the current Purity repository and establish a baseline.

Record:

- Current branch and commit hash.
- Existing uncommitted changes.
- Current Qt versions and build configurations.
- Existing CI and release build targets.
- Existing Guix-supported HOSTs.
- Existing platform-specific Qt configuration.
- Existing Qt-dependent features.
- Existing GUI tests.
- Existing Qt 5 compatibility workarounds.
- Current minimum OS and compiler requirements.

Inspect at least:

- `CMakeLists.txt`
- `CMakePresets.json`
- `cmake/`
- `src/qt/`
- `src/qt/test/`
- `depends/`
- `ci/`
- `.github/workflows/`
- Buildkite pipeline definitions and associated scripts, wherever maintained
- `contrib/guix/`
- `contrib/devtools/`
- `contrib/macdeploy/`
- `contrib/windeploy/`
- `share/`
- `vcpkg.json`
- `doc/`

Perform a repository-wide search for:

- `Qt5`
- `QT5`
- `qt5`
- `qt@5`
- `5.15.19`
- `WITH_QT_VERSION`
- `QT_VERSION_CHECK`
- `qmake`
- `Qt5Multimedia`
- Qt 5-specific CMake targets
- Qt 5-specific static plugins
- Qt 5-specific compiler workarounds
- Qt 5-specific sanitizer suppressions

Do not automatically replace every match. Determine whether each occurrence is active, obsolete, historical or intentionally retained.

Produce a detailed implementation plan and compatibility risk inventory before proceeding with implementation.

Use an isolated development branch or worktree. Do not overwrite unrelated existing changes.

## 5. Phase 1 — GUI source compatibility

Purity already contains partial Qt 6 support, including the `WITH_QT_VERSION` CMake option.

Initially use this existing support to compile Purity against an installed Qt 6.8.4 environment without replacing the Qt 5 Depends implementation.

For example:

```bash
cmake -S . -B build-qt6 \
    -DBUILD_GUI=ON \
    -DBUILD_GUI_TESTS=ON \
    -DWITH_QT_VERSION=6
```

Supply the appropriate Qt installation path and other required Purity dependencies.

Inspect and fix all remaining Qt 6 incompatibilities.

Pay particular attention to:

- Removed or deprecated Qt APIs
- QVariant conversion semantics
- QMetaType registration
- QDataStream serialization
- QByteArray and QString size types
- `qsizetype` and integer conversions
- Container API changes
- Signal and slot compatibility
- Queued connections
- QObject ownership and lifetime
- Thread safety
- QSettings compatibility
- High DPI scaling
- Font rendering
- Clipboard handling
- Native event handling
- Platform-specific GUI integration

Inspect Purity-specific GUI components, including:

- `miningpage.cpp`
- `sv2settings.cpp`
- `datumcoinbasetag.cpp`
- `mempoolstats.cpp`
- `netwatch.cpp`
- `blockview.cpp`
- `pairingpage.cpp`
- `sweepprivkeydialog.cpp`
- `transactionoverviewwidget.cpp`
- `officialnetwork.cpp`
- `officialbroadcasts.cpp`
- `softwareupdater.cpp`
- `packagedownloader.cpp`
- `qrscan.cpp`

Preserve the existing behavior of these components.

Do not change underlying mining, wallet, networking or node logic merely to resolve GUI compilation errors.

During migration, retain Qt 5 compatibility where practical to support differential testing. Do not maintain permanent dual-version support after migration acceptance.

## 6. Phase 2 — Depends migration

Replace the Qt 5 qmake-based Depends implementation with the upstream Qt 6 CMake-based architecture.

Use Qt 6.8.4 directly.

Introduce or adapt:

```text
depends/packages/qt_details.mk
depends/packages/native_qt.mk
depends/packages/qt.mk
depends/packages/libxcb_util_cursor.mk
depends/packages/packages.mk
depends/Makefile
depends/funcs.mk
depends/toolchain.cmake.in
depends/hosts/
depends/patches/qt/
```

Separate native build tools from target-platform Qt libraries.

Native tools must include all required tools, such as:

- moc
- rcc
- uic
- lrelease
- lupdate
- lconvert

Ensure the correct native tools are used during cross-compilation.

Use the upstream Qt 6.8.4 source package checksums as a reference, independently verifying all downloaded source files.

Preserve:

- Deterministic source acquisition
- Source checksum validation
- Offline builds after dependency downloads
- Static linking
- Cross-compilation
- Deterministic build paths
- Existing compiler and linker hardening flags
- Existing Depends caching mechanisms
- Existing DATUM and SV2 dependency integration
- Existing wallet dependencies

Review every existing Qt 5 patch individually.

Remove patches that are obsolete under Qt 6, port Purity-specific patches where necessary, and import applicable upstream Qt 6.8.4 patches.

Do not carry forward incompatible qmake-specific configuration.

Ensure native Qt and target Qt use the same pinned version.

Ensure that `NO_QT=1` excludes both target Qt and native Qt build dependencies.

Prevent accidental discovery of system Qt libraries, host headers or host libraries in Depends builds.

Review the Linux `pkg-config` environment and static linking configuration.

Verify that changes to Qt version, source hashes, patches or build options correctly invalidate the relevant Depends cache.

## 7. Phase 3 — Preserve Purity-specific HTTPS, TLS and proxy support

This is a mandatory, security-critical migration requirement.

Bitcoin Core's Qt Depends configuration cannot be copied unchanged because upstream disables certain networking features required by Purity.

Purity uses Qt Network for:

- Official software update detection
- Software update downloads
- Official announcements
- Official data package downloads
- Manifest retrieval
- SOCKS5 proxy configuration

Inspect the existing implementation in:

```text
src/qt/officialnetwork.cpp
src/qt/officialnetwork.h
src/qt/softwareupdater.cpp
src/qt/packagedownloader.cpp
src/qt/officialbroadcasts.cpp
```

Preserve the existing platform-specific TLS strategy:

| Platform | TLS backend |
|---|---|
| Linux x86_64 | Statically linked OpenSSL |
| Linux ARM64 | Statically linked OpenSSL |
| Windows | Schannel |
| macOS | SecureTransport |

Audit the TLS capabilities of all additional supported targets and preserve their existing behavior.

Do not introduce unnecessary OpenSSL runtime dependencies on Windows or macOS.

Ensure the required Qt Network features remain enabled:

- HTTP
- HTTPS
- TLS
- Network proxy support
- SOCKS5

Use actual Qt 6.8.4-supported configure and CMake options. Do not assume Qt 5 option names remain valid.

Review Qt static plugin registration in `src/qt/CMakeLists.txt`.

Qt 6 uses a plugin-based TLS backend architecture. Ensure the necessary TLS plugins are explicitly linked and registered where static linking is used.

Inspect the existing `EXCLUDE_BY_TYPE` rules, particularly:

```text
tls
networkaccess
networkinformation
```

Do not indiscriminately enable all plugins. Import only the required plugins and dependencies.

Validate the resulting executables using relevant Qt 6 runtime APIs, including:

```cpp
QSslSocket::supportsSsl();
QSslSocket::availableBackends();
QSslSocket::activeBackend();
```

Compile-time SSL feature detection alone is insufficient.

### Mandatory security tests

Add or extend automated regression tests for:

- Successful HTTPS requests with trusted certificates.
- Rejection of expired certificates.
- Rejection of hostname mismatches.
- Rejection of untrusted certificates.
- Rejection of unauthorized redirects.
- Rejection of HTTPS-to-HTTP downgrade where prohibited.
- Manifest signature verification.
- Downloaded artifact SHA256 verification.
- Truncated or corrupted downloads.
- Interrupted and resumed downloads.
- Atomic file commit behavior.
- Download cancellation.
- SOCKS5 proxy operation.
- Proxy authentication and credential randomization.
- No direct connection fallback when a configured proxy fails.
- Correct handling of `-networkactive=0`.
- Correct handling of applicable `-onlynet` restrictions.
- Existing network privacy guarantees.

Use controlled local test servers, test certificates and isolated proxy fixtures wherever practical.

Do not weaken certificate verification, signature verification, redirect policies or proxy enforcement to make tests pass.

Do not use `ignoreSslErrors()` as a workaround.

A build that compiles successfully but loses HTTPS or existing proxy functionality must be treated as a failed migration.

## 8. Phase 4 — Qt Multimedia and QR scanning

Port the optional camera-based QR scanning implementation from Qt 5 Multimedia to Qt 6 Multimedia.

Inspect:

```text
src/qt/qrscan.cpp
src/qt/qrscan.h
src/qt/CMakeLists.txt
CMakeLists.txt
```

Replace removed Qt 5 APIs with appropriate Qt 6 equivalents:

| Qt 5 API | Qt 6 replacement |
|---|---|
| QCameraInfo | QCameraDevice / QMediaDevices |
| QAbstractVideoSurface | QVideoSink |
| QCamera::setViewfinder | QMediaCaptureSession |
| QVideoSurfaceFormat | QVideoFrameFormat |
| QCamera::error | QCamera::errorOccurred |

Preserve:

- Existing quirc decoder
- Image-file QR scanning
- Camera preview
- Frame throttling
- Camera selection
- Error handling
- Dialog cancellation
- Camera shutdown and resource cleanup

Implement appropriate camera permission handling on supported platforms.

Ensure frame processing and GUI updates are thread-safe.

Keep camera scanning optional.

Do not automatically introduce FFmpeg, GStreamer or additional multimedia dependencies into the baseline Depends or Guix builds.

First audit which existing official and development builds actually provide camera support. Preserve their functionality or explicitly identify any proposed release capability change for approval.

Test both configurations:

- Qt 6 with Multimedia.
- Qt 6 without Multimedia.

The latter must retain image-file QR decoding.

## 9. Phase 5 — Windows MSVC and vcpkg

Inspect and update:

```text
vcpkg.json
CMakePresets.json
depends/vcpkg-triplets/
```

Migrate the existing Qt 5 manifest feature to Qt 6.

Determine whether the current pinned vcpkg baseline supports Qt 6.8.4.

If it does not, evaluate a narrowly scoped baseline update, version pin or overlay port.

Avoid unrelated dependency upgrades.

Preserve existing:

- Berkeley DB
- SQLite
- DATUM
- MiniUPnPc
- ZeroMQ
- Boost
- QRencode
- Static and dynamic MSVC build configurations

Verify:

- MSVC dynamic builds
- MSVC static builds
- MinGW cross-builds
- Windows static Qt plugins
- Schannel TLS backend
- Windows taskbar progress
- Windows installer and uninstaller behavior
- DLL deployment and runtime dependencies
- LTO where previously supported
- Windows executable hardening

Do not silently disable previously supported build configurations.

## 10. Phase 6 — CI and Buildkite migration

CI migration must be implemented alongside the source code and Depends migration, not deferred until the end.

Audit and update:

```text
ci/test/00_setup_env.sh
ci/test/00_setup_env_native_asan.sh
ci/test/00_setup_env_native_tidy.sh
ci/test/00_setup_env_native_centos.sh
ci/test/00_setup_env_mac_native.sh
ci/test/00_setup_env_mac_cross.sh
ci/test/00_setup_env_win64.sh
ci/test/00_setup_env_arm.sh
ci/test/01_base_install.sh
ci/test/03_test_script.sh
ci/test_imagefile
test/sanitizer_suppressions/
.github/workflows/ci.yml
.github/workflows/release.yml
```

Also inspect other CI scripts and container definitions for obsolete Qt 5 dependencies.

Add Ninja wherever required.

Review distribution-specific package names and repository requirements.

For CentOS-based environments, inspect whether CRB must be enabled for Ninja installation.

Update Linux runtime dependencies, including XCB cursor support where required.

Update macOS Qt installation paths, Homebrew package selection and SDK handling.

Distinguish between:

### System Qt CI

Use distribution-provided or explicitly installed Qt 6 to verify source compatibility.

### Pinned Qt CI

Use Depends-built Qt 6.8.4 to verify official release configurations.

Do not treat successful system Qt builds as proof that pinned Qt 6.8.4 release builds work.

### Buildkite

Buildkite is Purity's primary CI platform.

Locate and inspect the actual Buildkite pipeline definitions, including any externally maintained pipeline-generation scripts.

Update the applicable pipeline configuration for:

- Linux agents
- macOS ARM64 agents
- Windows agents
- Cross-compilation jobs
- Depends caching
- Compiler caching
- CMake build directories
- Test execution
- Artifact collection
- Release build preparation

Use separate cache identities and build directories for Qt 5 and Qt 6 during migration.

Prevent reuse of stale Qt 5 libraries, generated files and native build tools.

Account for limited RAM and storage on self-hosted agents. Avoid uncontrolled parallel compilation of Qt.

Do not modify live Buildkite agent configurations or trigger production release pipelines without explicit authorization.

If Buildkite configuration is maintained outside the accessible repository, report this limitation and provide the exact configuration changes required.

Do not claim that Buildkite migration is complete unless the actual pipeline has been inspected and validated.

### Required CI coverage

Preserve all existing supported configurations and include at least:

- Linux x86_64 Depends
- Linux ARM64 Depends
- Linux system Qt 6
- macOS ARM64 native Qt 6
- macOS ARM64 Depends
- macOS x86_64 Depends
- Windows MinGW
- Windows MSVC static
- Windows MSVC dynamic
- Headless `NO_QT=1`
- Wallet enabled and disabled
- DATUM enabled and disabled
- SV2 enabled and disabled
- GUI unit tests
- ASan and UBSan
- Existing functional tests
- Existing fuzz and lint jobs
- Guix release build verification

Preserve additional currently supported CI configurations even if they are not listed above.

## 11. Phase 7 — Guix migration

Guix is a mandatory part of this migration.

A successful ordinary Depends build does not establish Guix compatibility.

Inspect:

```text
contrib/guix/manifest.scm
contrib/guix/libexec/build.sh
contrib/guix/guix-build
contrib/guix/
contrib/devtools/symbol-check.py
contrib/devtools/security-check.py
depends/toolchain.cmake.in
```

Use the actual upstream Qt 6 migration patches from Bitcoin Core PR #30997 as a reference.

### 11.1 Guix manifest

Add Ninja to the Guix build environment.

Import the appropriate Guix Ninja package module.

Verify that the pinned Guix channel provides compatible versions of:

- CMake
- Ninja
- GCC
- Clang
- pkg-config
- Existing native and cross-compilers

Avoid changing the Guix channel commit or upgrading the entire Guix toolchain unless demonstrated necessary.

### 11.2 Native and cross toolchains

Adapt `contrib/guix/libexec/build.sh` to correctly separate the native compiler environment from the target cross-compiler environment.

Review the upstream transition from global include-path environment variables to explicit native compiler definitions.

For example:

```bash
build_CC="${NATIVE_GCC}/bin/gcc -isystem ${NATIVE_GCC}/include"

build_CXX="${NATIVE_GCC}/bin/g++ -isystem ${NATIVE_GCC}/include/c++ -isystem ${NATIVE_GCC}/include"
```

Pass the native compiler definitions to Depends where required.

Prevent native Qt tools from being compiled against target architecture libraries or headers.

Prevent target Qt libraries from accidentally linking native system dependencies.

Preserve all existing Purity-specific Guix build logic, including:

- DATUM
- SV2
- Rust toolchain integration
- Vendored Rust crates
- libmultiprocess
- Wallet build options
- Existing release packaging

### 11.3 Supported HOSTs

Determine the complete list of currently supported HOSTs directly from the repository.

Do not limit Guix verification to Linux x86_64, Windows and macOS ARM64.

Retain all existing supported architectures and build targets unless an unavoidable incompatibility is demonstrated.

Validate each target independently.

### 11.4 Symbol checks

Review `contrib/devtools/symbol-check.py` against upstream Qt 6 changes.

Potential additional platform dependencies include:

- `libxcb-cursor.so.0`
- macOS `UniformTypeIdentifiers`
- Metal-related frameworks
- Windows Direct3D libraries
- Windows DXGI and DirectWrite
- Windows authorization and WinRT libraries
- Platform-specific TLS dependencies

Do not blindly copy the upstream allowlist.

Determine the actual required dependencies from the built executables.

Add only justified dependencies.

Do not disable security or symbol checks.

Preserve the current glibc compatibility target and platform ABI requirements wherever possible.

### 11.5 Reproducible builds

Ensure:

- All dependency sources are pinned and checksum-verified.
- Native Qt tools are deterministic.
- SOURCE_DATE_EPOCH is correctly propagated.
- rcc-generated resources are deterministic.
- Translation files are deterministic.
- Absolute build paths do not leak into artifacts.
- Build environments do not access the network after dependency acquisition.
- Static linking remains reproducible.
- Unsigned release archives are deterministic.
- Release packaging remains reproducible.

Perform independent clean Guix builds and compare SHA256 checksums of corresponding unsigned release artifacts.

Where feasible, use different build directories and independent build environments.

If only one build environment is available, explicitly report that independent reproducibility has not yet been established.

### 11.6 Guix security checks

Ensure the existing checks continue to pass:

```bash
cmake --build build --target check-security
cmake --build build --target check-symbols
```

Verify the applicable checks for every supported release target.

Do not weaken existing hardening requirements.

Do not relax symbol checks merely to obtain a successful build.

## 12. Phase 8 — Platform compatibility and release packaging

Preserve the existing minimum platform requirements wherever technically possible.

In particular, investigate compatibility with the current Purity targets for:

- Linux glibc 2.31
- macOS 13.0
- Existing macOS SDK configuration
- Windows 10
- Existing GCC and Clang toolchains
- CMake 3.22
- C++20

Do not confuse Qt's official prebuilt binary requirements with the requirements of Purity's source-built static Qt distribution.

If raising a minimum requirement is unavoidable:

1. Identify the precise technical reason.
2. Provide the failing build or runtime evidence.
3. Evaluate available upstream fixes.
4. Document affected platforms.
5. Propose the smallest necessary requirement increase.

Do not silently drop support for existing operating systems or architectures.

Verify release packaging for:

- Linux archives
- macOS app bundles
- macOS DMG generation
- macOS signing and notarization preparation
- Windows NSIS installers
- Windows executable and DLL deployment
- Debug symbol packages
- Release manifests
- Applicable software update artifacts

Every retained official GUI release path must use Qt 6.8.4.

If a release path currently uses an unpinned system Qt package, adapt it to a pinned build environment or identify it as a release blocker.

Do not publish, sign with production keys, or upload release artifacts.

## 13. Phase 9 — Wallet and data compatibility

The Qt migration must not introduce wallet database or blockchain format changes.

Test Qt 5 and Qt 6 builds derived from the same Purity source baseline wherever possible to isolate changes caused by Qt itself.

Perform bidirectional compatibility testing:

```text
Qt 5.15.19 → Qt 6.8.4 → Qt 5.15.19
```

Then separately test the relevant published Purity release-to-release upgrade and downgrade paths.

Use isolated temporary data directories and synthetic test wallets.

Never access production wallets, real private keys, real funds or live node data directories.

Test:

- Berkeley DB wallets
- SQLite descriptor wallets
- Encrypted wallets
- Wallet loading and unloading
- Wallet backup and restore
- Wallet passphrase changes
- Wallet balances
- Address generation
- Transaction signing
- Transaction broadcasting on isolated test networks
- PSBT import, export and signing
- Coin control
- Change output handling
- Transaction history
- Recent receive requests
- QSettings
- QDataStream serialization
- QVariant serialization
- Non-ASCII filenames and paths
- GUI proxy configuration
- Data directory selection
- Window geometry and layout persistence

Inspect all Qt-serialized persistent data, especially where default Qt stream versions may have changed.

Preserve compatibility with existing serialized data.

If explicit serialization version pinning is required, use the existing on-disk format rather than introducing an unnecessary new format.

Verify that switching Qt versions does not require:

- Wallet database migration
- Blockchain resynchronization
- Chainstate rebuilding
- Reindexing

Any identified incompatibility must be documented and evaluated before release.

## 14. Phase 10 — Regression tests

Run all applicable existing tests and add targeted tests for migration-specific risks.

At minimum:

```bash
ctest --test-dir build-qt6 --output-on-failure
```

```bash
ctest --test-dir build-qt6 \
    -R test_bitcoin-qt \
    --output-on-failure
```

```bash
python3 build-qt6/test/functional/test_runner.py
```

Validate:

- GUI startup and shutdown
- Node initialization and shutdown
- Wallet operations
- RPC console
- Transaction creation
- QR code generation and decoding
- Camera scanning where enabled
- Official downloads and software updates
- TLS and proxy behavior
- DATUM mining GUI
- SV2 mining GUI
- Mempool monitoring
- Network monitoring
- Native notifications
- High DPI rendering
- Multiple displays
- Translations
- GUI resource loading

Confirm that the Qt 5 and Qt 6 builds exhibit equivalent consensus and non-GUI node behavior when built from the same source baseline.

Run the existing consensus, wallet, P2P, DATUM and SV2 functional test suites.

Verify that headless binaries do not acquire Qt dependencies.

Do not skip failing tests, remove assertions or introduce broad warning suppressions to conceal migration regressions.

## 15. Phase 11 — Finalize Qt 6 migration

After the required migration validation is complete:

- Make Qt 6 the default and sole supported GUI framework.
- Remove obsolete Qt 5 configuration branches.
- Remove obsolete `WITH_QT_VERSION` handling where no longer required.
- Remove Qt 5-specific patches.
- Remove obsolete qmake-based infrastructure.
- Remove obsolete CI packages.
- Remove Qt 5-specific sanitizer suppressions where no longer applicable.
- Remove obsolete vcpkg Qt 5 features.
- Update CMake package discovery.
- Update installation instructions.
- Update dependency documentation.

Keep official Depends and release builds pinned to Qt 6.8.4.

Set the minimum supported system Qt version according to demonstrated source compatibility, rather than blindly inheriting the upstream minimum.

If Qt 6.2 compatibility cannot be demonstrated for Purity-specific functionality, document and enforce the actual minimum supported version.

Review the licensing obligations for the selected Qt modules, especially static linking, third-party notices and applicable source and relinking requirements.

Do not claim release readiness until licensing obligations have been reviewed.

## 16. Suggested change organization

Organize the implementation into logically independent, reviewable changes.

Suggested sequence:

```text
01. gui: Fix remaining Qt 6 compatibility issues

02. build: Add Qt 6 build and CI prerequisites

03. depends: Introduce native Qt build infrastructure

04. guix: Adapt native and cross toolchains for Qt 6

05. depends: Migrate directly to Qt 6.8.4

06. depends, gui: Preserve TLS and SOCKS5 support

07. build: Update static Qt plugin integration

08. gui: Port camera QR scanning to Qt 6 Multimedia

09. build: Migrate MSVC and vcpkg to Qt 6

10. ci: Migrate CI, Buildkite and release configurations

11. guix: Update symbol checks and reproducible build support

12. test: Add Qt 6 security and compatibility regression tests

13. build: Make Qt 6 mandatory and remove Qt 5 support

14. doc: Update build and dependency documentation
```

This sequence is illustrative rather than mandatory.

Adjust change boundaries according to actual dependencies.

In particular, the Depends, Guix, TLS and static plugin changes may need to be introduced together to avoid intermediate commits that are unbuildable or disable security-critical functionality.

Keep each change buildable and testable wherever possible.

Do not create unrelated modifications.

## 17. Acceptance criteria

The migration is complete only when all applicable requirements below are satisfied:

- [ ] Official GUI release builds use exactly Qt 6.8.4.
- [ ] All required native Qt tools use the correct version.
- [ ] All existing supported Depends targets build successfully.
- [ ] All existing supported Guix HOSTs build successfully.
- [ ] System Qt 6 builds pass.
- [ ] Linux, macOS and Windows GUI binaries run successfully.
- [ ] Required Buildkite jobs pass.
- [ ] Retained GitHub Actions CI and release configurations are updated.
- [ ] MSVC static and dynamic builds pass.
- [ ] MinGW cross-builds pass.
- [ ] Existing HTTPS functionality is preserved.
- [ ] Required TLS backends are available at runtime.
- [ ] Existing SOCKS5 and proxy privacy behavior is preserved.
- [ ] Official manifest and artifact verification remains unchanged.
- [ ] QR image scanning works.
- [ ] Optional camera scanning works in supported configurations.
- [ ] DATUM and SV2 GUI functionality has no regressions.
- [ ] Existing unit tests pass.
- [ ] Existing functional tests pass.
- [ ] Existing GUI tests pass.
- [ ] Applicable sanitizer tests pass.
- [ ] Wallet upgrade and downgrade compatibility is verified.
- [ ] QSettings and persistent GUI data compatibility is verified.
- [ ] No unintended consensus changes are introduced.
- [ ] No unintended P2P or RPC changes are introduced.
- [ ] Headless builds do not require Qt.
- [ ] Existing platform requirements are preserved or justified.
- [ ] All applicable check-security targets pass.
- [ ] All applicable check-symbols targets pass.
- [ ] Independent Guix builds produce matching unsigned artifact hashes.
- [ ] Release packaging succeeds.
- [ ] Build documentation is updated.
- [ ] Licensing and redistribution requirements are reviewed.
- [ ] Obsolete active Qt 5 build infrastructure is removed.

Do not mark an acceptance criterion as passed without supporting evidence.

## 18. Required deliverables

Implement the migration in the working tree and provide a comprehensive final report containing:

### A. Executive summary

- Migration status
- Overall feasibility
- Implemented changes
- Remaining blockers
- Release readiness

### B. Upstream changes

For each imported or adapted upstream PR or commit:

- Original PR or commit hash
- Purpose
- Adaptation required
- Purity-specific differences
- Excluded changes and reasons

### C. Modified files

Categorize all modified, added and removed files into:

- GUI
- CMake
- Depends
- TLS and networking
- Multimedia
- CI
- Buildkite
- Guix
- Windows
- Release packaging
- Tests
- Documentation

### D. Build and test matrix

For every build configuration, report:

- Platform and architecture
- Compiler version
- Qt version
- Build mode
- Depends or system Qt
- Build result
- Test result
- Security check result
- Runtime verification result
- Remaining issues

Use explicit statuses:

```text
PASS
FAIL
NOT RUN
BLOCKED
NOT APPLICABLE
```

### E. Security and compatibility findings

Document:

- TLS backend verification
- Proxy behavior
- Wallet compatibility
- GUI persistent data compatibility
- Platform compatibility
- Headless dependency verification
- Reproducibility results
- Any remaining security concerns

### F. Remaining work

List any incomplete tasks, including tasks requiring:

- Additional hardware
- Additional operating systems
- Buildkite pipeline access
- Guix build infrastructure
- Manual GUI testing
- Camera hardware
- Independent reproducibility verification
- Explicit maintainer decisions

For each blocker, provide the exact next action required.

## 19. Execution constraints

- Do not push changes to remote branches.
- Do not merge pull requests.
- Do not publish releases.
- Do not modify production infrastructure.
- Do not access production wallets or private keys.
- Do not modify live Buildkite agent configurations.
- Do not trigger production signing or deployment.
- Do not perform unrelated dependency upgrades.
- Do not weaken security checks.
- Do not silently remove supported features.
- Do not claim that unexecuted tests have passed.
- Do not conceal unresolved build failures or compatibility problems.

Begin with the repository audit and implementation plan, then proceed with implementation and available validation in the isolated working environment.

If a security-critical design decision or an unavoidable compatibility regression requires maintainer approval, document the evidence and stop that affected part of the migration while continuing independent safe work.

The final objective is a secure, reproducible and maintainable Qt 6.8.4-based Bitcoin Purity release infrastructure, with no unintended changes to consensus, wallet formats or existing node functionality.