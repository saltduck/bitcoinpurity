# Qt 6 migration progress — recovery record

This is a partial reconstruction from the chat after workspace reconnection. The previous detailed progress log is outstanding.

Recovered feature/qt6-migration on baseline 9669f2786d8fb7a7fbc889c549c3165ce9bf44bd. Restored the 130-path migration delta from the verified unmarked candidate into the working tree. A local recovery branch retains the standalone candidate commit. The seven existing edits outside that delta retain their original diff hash. Restored plan.md verbatim from the maintainer's original attachment.

Windows recipient rebuild and native marker verification passed. The Windows candidate and recipient ZIPs each carry all 21 source notices. On macOS both Darwin targets built successfully for candidate 8f6d423bccb2. The app ZIP and binary tar for each target passed the 21-file comparison. Native Intel Mac runtime remains NOT RUN. See validation.md.

Next actions: reconcile this recovery record with the previous progress and validation logs if recovered, review notice coverage against linked components, and complete outstanding release acceptance. The user reported 499 MB free before proposed remote cleanup. Space reclaimed has not been verified.

Recovered the Windows a0036c0131ef GUI linker response file and mapped its four named Qt-bundled third-party archives to repository notices. The maintainer confirmed the Windows candidate build directory was cleaned. Same-revision link-input review is deferred until a future build of this candidate supplies a response file. Save build/src/qt/CMakeFiles/bitcoin-qt.dir/linklibs.rsp outside the temporary distsrc tree before cleanup.

Restored historical platform results from maintainer output, including glibc 2.31 GUI tests, four additional Linux cross-builds, both Darwin builds, Windows MSVC tests, PE hardening, MinGW LTO and Qt source archive equality. Their revisions are recorded in validation.md. Cross-platform independent release reproducibility and same-revision component review remain open.

Compared the candidate's official update verification implementation with the baseline. Signature and artifact verification code matched, while the updater changes were confined to platform selection and unsupported-platform reporting. Added scoped release gates to validation.md. Further evidence is needed for Buildkite, native runtime floors, physical camera capture and independent release hashes.

Validated the candidate CI and release YAML job graphs and local helper paths. All 18 job definitions parsed and the macOS Qt build helper passed Bash syntax checking. No hosted workflow was triggered.
