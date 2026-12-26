# Post-quantum signature architecture

Normative rules: [doc/purity-pqc-consensus.md](../../doc/purity-pqc-consensus.md).

## Verifier library

ML-DSA-65 verification uses [mldsa-native](https://github.com/pq-code-package/mldsa-native)
v2.1.0. `src/mldsa-native/mldsa` is an unmodified copy of the upstream `mldsa`
directory; the rest of the upstream repository (proofs, tests, tooling, 23 MB)
is not vendored. `src/mldsa-native/README.md` records the commit and the git
tree hash that proves the copy is unmodified. `cmake/mldsa.cmake` builds the
single compilation unit `mldsa/mldsa_native.c` for parameter set 65. The
native arithmetic and Keccak backends are not enabled, so every platform runs
the same portable C code; the library keeps its small inline-assembly value
barrier and zeroization. The configuration header `src/crypto/mldsa65_config.h`
lives outside the vendored directory.

`src/crypto/mldsa65.{h,cpp}` is the only code that includes the library. It
defines the sizes (`MLDSA65_PUBKEY_SIZE` 1952, `MLDSA65_SIGNATURE_SIZE` 3309)
and `MLDSA65Verify(pubkey, message, signature)` with an empty context.
`MLDSA65KeyGen` and `MLDSA65Sign` take explicit seeds and exist for tests and
benchmarks; the node never signs.

## Interpreter approach

Three ways to enforce the oversized element rules were compared.

| | A. Template recognition, then the existing interpreter | B. Template recognition, then a dedicated verifier | C. Local rules in the existing interpreter |
|---|---|---|---|
| What consensus must parse | Every permitted template | Every permitted template | Nothing beyond the script as today |
| Scripts that can use ML-DSA-65 | Only the templates | Only the templates | Any script |
| Meaning of a template | One implementation, the interpreter | Two: the verifier and the script it stands for | One, the interpreter |
| Change to the interpreter | Pre-check plus a size exemption | None, but a second code path for consensus | The check opcode, the element size loop and the `OP_IF` argument check |
| Adding a script form later | A hard fork per template | A hard fork per template | No consensus change |
| Independent implementation | Template grammar plus interpreter | Template grammar plus verifier | A handful of rules |

**C is implemented.** It gives the same guarantee for oversized elements as
strict templates (section 8.3 of the consensus document) and keeps the
migration script, time locks and hash locks usable without naming them in
consensus. A and B would make every new script form a hard fork, and B would
add a second implementation of script semantics that has to agree with the
interpreter forever. If strict templates were wanted later, A can be added on
top of C as relay policy without touching consensus.

## Script interpreter

`SCRIPT_VERIFY_PQC` enables the rules. It is not part of the mandatory,
standard or reduced-data flag sets; validation adds it by height. Because the
flag relaxes validation, the usual test assumption that removing a flag keeps
a valid spend valid does not hold for it.

`ScriptExecutionData` carries the per-input state, so parallel script checks
do not share it:

- `m_pqc_scope`: set by `VerifyWitnessProgram` for a witness v0 32-byte
  program that is not P2SH-wrapped, when the flag is set. `SigVersion` cannot
  express this because it is the same for native and wrapped programs.
- `m_pqc_pairs`: the number k of oversized pairs, set by
  `ExecuteWitnessScript` while it checks element sizes (W1).
- `m_pqc_checks`: number of ML-DSA checks executed. `ExecuteWitnessScript`
  compares it with k after `EvalScript` returns (W2).
- `m_pqc_hashes`, `m_pqc_sigs`: the hash and signature operands of the checks
  so far, for W3.

`EvalScript` remembers whether the previous opcode was the direct push of 32
bytes (K2). In the `OP_CHECKSIG` and `OP_CHECKSIGVERIFY` cases, an input with
k > 0 and a 32-byte top element takes the three-operand path through
`EvalChecksigPQC`, which checks the count, the key against the hash (K1),
distinctness (W3) and then the signature through
`BaseSignatureChecker::CheckPQCSignature`. Everything else falls through to
the existing two-operand code, which is unchanged. The `OP_IF` and `OP_NOTIF`
argument check that `SCRIPT_VERIFY_MINIMALIF` enables is also applied when
k > 0 (W4). `OP_CHECKMULTISIG` is untouched.

`GenericTransactionSignatureChecker::CheckPQCSignature` validates the hash
type byte, computes the BIP143 hash with the existing `SignatureHash` and
calls the virtual `VerifyPQCSignature`. `CachingTransactionSignatureChecker`
overrides it with a signature cache entry salted separately from ECDSA and
Schnorr entries. The check count is taken in the interpreter, so a cache hit
and a real verification are indistinguishable to the rules.

## Activation

`Consensus::Params::nPQCActivationHeight` defaults to never. Only regtest can
set it.

- Blocks: `GetBlockScriptFlags` adds the flag when the block's own height has
  reached it. The RDTS per-input exemption keeps the flag.
- Mempool: policy and consensus script checks add the flag when the next block
  (tip height + 1) has reached it, so a transaction is accepted as soon as it
  can be mined and block templates stay valid.
- Reorganization: when the next block is below the activation height,
  `MaybeUpdateMempoolForReorg` removes transactions with an input that spends a
  native P2WSH output and has a 1952-byte or 3310-byte witness element other
  than the witnessScript. Such an element exceeds every pre-activation limit,
  so nothing valid is removed.

## Relay policy

`IsWitnessStandard` receives whether the rules are active for the next block.
For a native P2WSH input whose witness stack, excluding the witnessScript,
holds k elements of 1952 bytes and k of 3310 bytes, it deducts their
serialized size (5268k bytes) from the `-maxscriptsize` witness check and skips
them in the 80-byte element check. Everything else on the stack is checked as
before.

## Tests

- `src/test/mldsa65_tests.cpp`: NIST ACVP signature verification vectors,
  random and mutated inputs.
- `src/test/pqc_script_tests.cpp`: the rules, the wallet scripts including
  twelve M-of-N combinations, the scope, caches and policy.
- `test/functional/test_framework/crypto/mldsa.py`: independent pure-Python
  ML-DSA-65 used to sign in functional tests, checked against the same
  vectors.
- `test/functional/feature_pqc.py`: activation boundary for blocks and the
  mempool, the wallet scripts, RDTS grandfathering, relay policy,
  reorganization and restart. It starts the node with `-corepolicy=0`, because
  the test framework's default `-corepolicy` lifts `-maxscriptsize`.
- `src/bench/mldsa65.cpp` and the `mldsa65` fuzz target.

## Resources

- At most 754 ML-DSA checks fit in a block. The opcode limit allows 201 in one
  input; the multisignature script T3 reaches 33.
- Distinctness (W3) compares the 32-byte hashes and the signature elements of
  at most 201 checks per input.
- A script cannot multiply oversized elements without bound: the opcode limit
  allows at most about 600 copies (2 MB) before a script fails.
- Signature operations are counted statically as today, N for an N-key script
  whatever M is. Whether ML-DSA needs its own weight is decided after
  benchmarks on Apple Silicon, Linux x86_64, Linux ARM64 including a Raspberry
  Pi 5, and Windows x86_64.

## Wallets and other software

None of this is consensus work, and none of it exists yet.

| Component | Effect |
|---|---|
| Senders, any wallet | None. T1, T2 and T3 outputs are P2WSH addresses |
| Bitcoin Purity wallet, descriptor wallets | Need a key type for ML-DSA-65, hardened-only derivation from the seed, and descriptor fragments for T1, T2 and T3. Miniscript cannot express them |
| Legacy wallet | No support planned |
| Raw transaction and PSBT signing | `signrawtransactionwithkey`, and by the same code the wallet's signing and PSBT finalization, check an existing witness without these rules. They take a complete ML-DSA-65 input for unsigned and return it with the witness reduced to the witnessScript. Until the wallet work changes this, add ML-DSA-65 witnesses after any use of these calls |
| PSBT v0 and v2 | No fields for ML-DSA keys or signatures. Partial signatures have to be keyed by the public key hash and carry the public key; proprietary fields until a standard exists |
| Multisignature coordination | The script fixes the key order (sorted hashes). Combining partial signatures means placing each signer's signature, key and `01` at its position and an empty element for the others |
| Fee estimation | From the size table: about 1367 vB for T1; in T3 about 1317 vB per additional signer and 10 vB per additional key that does not sign |
| Watch-only wallets | Need only the hashes to build scripts and addresses. Without public derivation they import batches of hashes |
| Hardware wallets | Need ML-DSA-65 signing and the BIP143 message; signing memory is larger than for ECDSA |
| Electrum and Fulcrum servers | Index by scriptPubKey hash; unaffected |
| Block explorers | Should decode the witness of a PQ input and label keys and signatures |
| Recovery | The seed is not enough to find T2 or T3 outputs on its own: the wallet must rebuild the scripts from derived keys, or keep the descriptors |

Wallet rules for avoiding unspendable coins on a chain without these rules:
move to a T2 output first; create an output without an EC branch only from a
transaction that cannot be replayed; give out T2 addresses for receiving
payments, because a payment can be replayed on such a chain and only an output
with an EC branch can be spent there; classify each output by chain attribution
and authorization type, with unknown scripts in a class of their own.

## Shared authorization (version 4, regtest prototype)

Rules: [doc/purity-pqc-v4-shared-authorization.md](../../doc/purity-pqc-v4-shared-authorization.md).

Shared authorization is the one place where consensus recognizes a template
and where a rule spans the inputs of a transaction. It is limited to the
single-signature script so that grouping is a byte comparison of scripts and
no script runs for a shared input. Everything else stays with approach C.

`SCRIPT_VERIFY_PQC_SHARED` enables the rules; like `SCRIPT_VERIFY_PQC` it
relaxes validation and is added by height only.

- `PrecomputedTransactionData::Init` decides the transaction-level part once,
  when it has the spent outputs: `m_pqc_shared` is `NONE` (no input whose
  witness is the script alone), `INVALID` (such an input exists and the
  structure rules are broken) or `VALID`, with `m_pqc_shared_primary` marking
  the first input of each script and `m_pqc_shared_spent_outputs_hash` holding
  U. The decision does not depend on flags; without the flag it is not read.
- `BaseSignatureChecker::GetPQCSharedRole` exposes the role of the checker's
  input, and `CheckPQCSharedSignature` verifies a primary signature: hash type
  `SIGHASH_ALL` only, the existing BIP143 digest, and the context
  `tag || U || LE32(input index)`. A checker without the spent outputs of the
  whole transaction reports no role, so the input follows version 3 and a
  script-only input fails.
- `VerifyWitnessProgram` asks for the role of a native P2WSH input before it
  would run the script. `INVALID` fails with `SCRIPT_ERR_PQC_SHARED`. A
  secondary input passes on the structure. A primary input checks the key
  against the script and then the signature. The transaction is valid when
  every input passes, so a secondary input depends on the primary input of
  its script without any ordering between the per-input checks, which may run
  in parallel as before.
- `VerifyPQCSignature` and the signature cache entry take the context, so a
  signature made with a context and an ordinary one never share an entry. The
  script execution cache needs no change: its key covers the wtxid and the
  flags.
- `nPQCSharedActivationHeight` defaults to never. `GetBlockScriptFlags` adds
  the flag by the block's height, the mempool by the height of the next block.
  `MaybeUpdateMempoolForReorg` removes, when the next block is below the
  height, every transaction with a native P2WSH input whose only witness
  element is the single-signature script; such an input is never valid without
  the rules.
- Relay policy and signature operation counting are unchanged.

Tests: `src/test/pqc_shared_tests.cpp` and
`test/functional/feature_pqc_shared.py`.

## Witness storage (regtest prototype)

Rules: [doc/purity-pqc-witness-storage.md](../../doc/purity-pqc-witness-storage.md).
Local to a node and independent of the consensus rules.

| Part | Where | What it does |
|---|---|---|
| Record formats | `src/node/pqstorage.{h,cpp}` | Candidate scan of a witness stack for the three wallet scripts; locating fields in a serialized block; the `PQB1` and `PQW1` records; reassembly with all checks; the body record from a complete block; the zero-filled layout for viewing. No disk or chain access |
| Manifest and files | `src/node/blockstorage_pq.cpp` | `BlockManager` methods: loading and repairing at startup, the pass that splits and deletes, reading, restoring, exporting, figures for monitoring. `BlockTreeDB` keys `q` (validation record) and `Q` (manifest entry) |
| Reading | `BlockManager::ReadRawBlock` | Looks the position up in the manifest first; every caller that reads a block by index or position is served through it |
| Validation record | `Chainstate::ConnectBlock` | With script checks and the mode on, collects the fields of inputs that spend a native P2WSH output committing to a recognized script |
| The pass | `Chainstate::FlushStateToDisk` | Runs after a complete flush on the active chainstate |
| Chain selection | `Chainstate::FindMostWorkChain`, `InvalidateBlock` | A chain that needs an unreadable block disconnected or connected waits in `m_pq_waiting_candidates`; nothing is marked invalid. `BlockManager::PQPassBlocker` keeps a pass from running while blocks are disconnected |
| Restore and repair | `ChainstateManager::AcceptBlock` | A requested complete block for a block with deleted bodies, or for one marked corrupt, is checked with `CheckBlock` and `ContextualCheckBlock` and goes to `RestorePQBlock` instead of a block file |
| Verification | `CVerifyDB::VerifyDB` | Stops at a block with deleted bodies |
| Startup | `src/init.cpp`, `src/node/blockmanager_args.cpp` | Options, the combinations refused, and the announced services. The marker `blocks/pqv1/PRUNED` lets startup refuse `-reindex-chainstate` before any database is open |
| RPC | `src/rpc/blockchain.cpp` | `getpqstorageinfo`, `getpqblockview`, `processpqstorage`, `exportpqstorage` |

Design choices:

- **Original positions stay the key.** A converted block keeps `nFile` and
  `nDataPos` in the block index. The undo file of that number is untouched, so
  undo data needs no second location, and export can rebuild the original
  file with every block at its old position.
- **A block with deleted bodies looks pruned to the rest of the node**
  (`BLOCK_HAVE_DATA` cleared, `m_have_pruned` set in memory), which reuses the
  existing handling of missing blocks in RPC, peer serving and index checks.
  It differs in keeping `BLOCK_HAVE_UNDO` and in being restorable in place.
  The database flag of `-prune` is kept apart as `m_have_pruned_files`: the
  mode never writes it, and that data is missing is derived from the manifest
  at every start. A datadir whose blocks were all restored therefore starts
  in any mode again.
- **A complete copy is identified by the block itself.** The header fixes the
  transactions and the witness commitment fixes every witness, so the restore
  path does not depend on the kept record being intact. With a good kept
  record only the bodies are written; otherwise the records are made again.
- **Restored means kept.** The manifest entry remembers that a block was
  restored, and a pass does not delete it again, in this run or a later one.
- **Nothing is read on trust.** The manifest entry holds the SHA-256 of the
  complete block, and every read from `pqv1` is compared with it, for a
  copied block as for a reassembled one. Without that a repair that writes
  into a file other entries still point into would hand out one block's bytes
  as another's. A block found unreadable is marked so in the manifest: at
  once when startup finds it, otherwise with the next block index write and
  before any repair changes a file. A later start reads marked blocks again
  and clears the mark if they are fine. `BlockManager::CheckPQReadable` reads
  the converted blocks a chain switch is about to disconnect or connect, and
  tells a damaged block from a file that could not be opened just then.
- **The manifest wins at startup.** Whatever step an operation stopped at, the
  committed manifest says which files count; everything else is removed or
  set aside. The test option `-pqstoragecrashpoint=<n>` exits the process at
  nine steps: after the temporary files (1), after the renames (2), after the
  manifest batch (3), after releasing the original (4), after `PRUNED` is on
  disk (5), after the body file is removed (6), after an exported file is in
  place (7), after its manifest entries are erased (8), and after restored
  bodies are written (9). `-pqstoragecrashfile=<n>` limits the exit to one
  block file, so that it can be placed in a file that has kept and body
  records. Step 10 exits nowhere: it makes `invalidateblock` flush completely
  after the first block, the moment at which a pass must not run. Step 11
  exits between the marker of deleted bodies and the manifest batch.

Tests: `src/test/pqstorage_tests.cpp` and
`test/functional/feature_pqc_storage.py`.
