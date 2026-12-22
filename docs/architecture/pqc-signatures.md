# Post-quantum signature architecture

Normative rules: [doc/purity-pqc-consensus.md](../../doc/purity-pqc-consensus.md).

## Verifier library

ML-DSA-65 verification uses [mldsa-native](https://github.com/pq-code-package/mldsa-native)
v2.1.0 as an unmodified git subtree in `src/mldsa-native`. `cmake/mldsa.cmake`
builds its single compilation unit `mldsa/mldsa_native.c` for parameter set 65
with the portable C backend only (`MLD_CONFIG_NO_ASM`, no native backends), so
every platform runs the same code. The project configuration header lives in
this repository, outside the subtree.

`src/crypto/mldsa65.{h,cpp}` is the only code that includes the library. It
defines the sizes (`MLDSA65_PUBKEY_SIZE` 1952, `MLDSA65_SIGNATURE_SIZE` 3309)
and `MLDSA65Verify(pubkey, message, signature)` with an empty context.
`MLDSA65KeyGen` and `MLDSA65Sign` take explicit seeds and exist for tests and
benchmarks; the node never signs.

## Script interpreter

`SCRIPT_VERIFY_PQC` enables the rules. It is not part of the mandatory,
standard or reduced-data flag sets; validation adds it by height.

`ScriptExecutionData` carries the per-input state:

- `m_pqc_scope`: set by `VerifyWitnessProgram` for a witness v0 32-byte
  program that is not P2SH-wrapped, when the flag is set. `SigVersion` cannot
  express this because it is the same for native and wrapped programs.
- `m_pqc_objects`: the initial witness stack held the oversized pair.
- `m_pqc_checks`: number of ML-DSA-65 checks executed.

`ExecuteWitnessScript` applies G3 while it checks element sizes and G4 after
`EvalScript` returns. `EvalChecksigPreTapscript` dispatches on the public key
length before any ECDSA encoding check and calls
`BaseSignatureChecker::CheckPQCSignature`. `OP_CHECKMULTISIG` is untouched.

`GenericTransactionSignatureChecker::CheckPQCSignature` validates the hash
type byte, computes the BIP143 hash with the existing `SignatureHash` and
calls the virtual `VerifyPQCSignature`. `CachingTransactionSignatureChecker`
overrides it with a signature cache entry salted separately from ECDSA and
Schnorr entries. The check count is taken in the interpreter, so a cache hit
and a real verification are indistinguishable to the rules.

Because the flag relaxes validation, the usual test assumption that removing a
flag keeps a valid spend valid does not hold for it.

## Activation

`Consensus::Params::nPQCActivationHeight` defaults to never. Only regtest can
set it.

- Blocks: `GetBlockScriptFlags` adds the flag when the block's own height has
  reached it. The RDTS per-input exemption keeps the flag.
- Mempool: policy and consensus script checks add the flag when the next block
  (tip height + 1) has reached it, so a transaction is accepted as soon as it
  can be mined and block templates stay valid.
- Reorganization: when the next block is below the activation height,
  `MaybeUpdateMempoolForReorg` removes transactions whose witnesses carry a
  1952-byte or 3310-byte element. Such elements exceed every pre-activation
  limit, so nothing valid is removed.

## Relay policy

`IsWitnessStandard` receives whether the rules are active for the next block.
For a native P2WSH input whose witness stack, excluding the witnessScript,
holds exactly one 1952-byte and one 3310-byte element, it deducts their
serialized size (1955 + 3313 = 5268 bytes) from the `-maxscriptsize` witness
check and skips them in the 80-byte element check. Everything else on the
stack is checked as before.

## Tests

- `src/test/mldsa65_tests.cpp`: NIST ACVP signature verification vectors.
- `src/test/pqc_script_tests.cpp`: rules G1 to G5, scope, hash types, caches
  and policy.
- `test/functional/test_framework/crypto/mldsa.py`: independent pure-Python
  ML-DSA-65 used to sign in functional tests, checked against the same
  vectors.
- `test/functional/feature_pqc.py`: activation boundary for blocks and the
  mempool, migration scripts, RDTS grandfathering, reorganization and restart.
