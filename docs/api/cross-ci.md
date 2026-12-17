# Cross-compiled CI artifact contract

The CI workflow uploads `macos-arm64-binaries` and `windows-x86_64-binaries`
from their respective Linux build jobs. Each contains `cross-binaries.tar`
with executables in `bin/`, secp256k1 and UniValue test binaries under
`src/`, and the generated `test/config.ini`. The tar archive preserves
macOS executable modes.

The target runner extracts the archive to `cross-build/`, then writes a
local `test/config.ini` with the checkout and artifact paths. The workflow
run provides the revision and artifact scope. A failed archive transfer,
preparation step or test fails the corresponding native job.
