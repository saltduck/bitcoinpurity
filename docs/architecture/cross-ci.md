# Native tests for cross-compiled CI binaries

Each cross build configures depends and builds on Linux. Its native test
job depends only on that build and checks out the same workflow revision.
The test job executes the archived binaries on macOS arm64 or Windows
x86_64. The existing macOS x86_64 cross build stays in the general CI matrix.

The native jobs exercise daemon startup, Qt, core unit tests, kernel
chainstate initialization, secp256k1, UniValue and the functional suite.
The macOS arm64 build enables multiprocess IPC. Its test job runs both
Purity IPC tests and provisions previous Bitcoin Core releases.

See the [CI artifact contract](../api/cross-ci.md).
