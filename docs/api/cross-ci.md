# Cross-compiled CI artifact contract

The CI workflow uploads `macos-arm64-binaries` and `windows-x86_64-binaries`
from their respective Linux build jobs. Each contains `cross-binaries.tar`
with executables in `bin/`, secp256k1 and UniValue test binaries under
`src/`, and the generated `test/config.ini`. The tar archive preserves
macOS executable modes.

The target runner extracts the archive to `cross-build/`, writes the
relocated `test/config.ini` in the checkout and build tree, and copies the
checkout's functional scripts to the build tree. The workflow
run provides the revision and artifact scope. A failed archive transfer,
preparation step or test fails the corresponding native job.
