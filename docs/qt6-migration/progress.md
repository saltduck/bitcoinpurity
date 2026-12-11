# Qt 6 migration progress — recovery record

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
