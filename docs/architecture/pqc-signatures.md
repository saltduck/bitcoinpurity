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

## Version 4 candidate: shared authorization

Rules: [doc/purity-pqc-v4-shared-authorization.md](../../doc/purity-pqc-v4-shared-authorization.md).
Not implemented. Where it would touch the code at commit `67dae29`:

| Area | Today | Needed |
|---|---|---|
| Decision unit | Every rule is local to one input (approach C above) | A transaction-level step decides between the ordinary and the shared path and builds the groups; on the shared path the exact T1 template is recognized by consensus |
| Spent outputs | `PrecomputedTransactionData` holds them when supplied | Compute the group table and U there, once per transaction |
| Script checks | `CScriptCheck` per input, possibly parallel | Verify primary inputs only; publish the result for the transaction after all of them succeed; a single-input interface without transaction context reports that it cannot complete validation |
| Verifier | `MLDSA65Verify` takes a context | No change |
| Signature cache | The ML-DSA-65 entry covers digest, signature and key | Include the context, or bypass the cache on the shared path |
| Script execution cache | Keyed by wtxid and flags | A flag for the shared rules keeps results apart |
| Activation | `nPQCActivationHeight`, flag added by height | A second height that requires the first |
| Reorganization | Evicts ML-DSA spends when the next block is below the first height | The same for shared transactions below the second height |
| Relay policy | Deducts k pairs per input | A secondary input needs no exemption; the primary input is already covered |

The shared path is the one place where consensus recognizes a template. It is
limited to T1 so that grouping is a byte comparison of scripts and no script
has to be executed for a secondary input.

## Witness storage candidate

Rules: [doc/purity-pqc-witness-storage.md](../../doc/purity-pqc-witness-storage.md).
Not implemented, local to a node and independent of the consensus rules.

| Area | Today | Needed |
|---|---|---|
| Validation | Nothing records which witness elements were verified | A persistent record written when a block is connected with script checks; blocks below the assumevalid block have none |
| Block files | `blkNNNNN.dat`, obfuscated with `xor.dat` | A separate directory with kept records (`PQB1`) and body records (`PQW1`), written beside the original and switched atomically |
| Block index | `BLOCK_HAVE_DATA`, and `BLOCK_HAVE_UNDO` implies it | A new database version that separates complete, split, pruned and undo availability |
| Reading | `ReadBlock` returns a complete block or fails | Reassemble and verify a split block; report missing data for a pruned one |
| Services | `NODE_NETWORK`, or `NODE_NETWORK_LIMITED` with `-prune` | Announce only what can be served; limited service needs the last 288 complete blocks |
| Indexes | `txindex` stores an offset into the original serialization | Adapt or exclude |
| Reorganization | Needs block and undo data of the disconnected blocks | Check availability before switching and refill from an archive source |
