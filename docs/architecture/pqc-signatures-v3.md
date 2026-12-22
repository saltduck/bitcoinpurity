# Post-quantum signature architecture, version 3 (design)

**Not implemented.** Normative rules:
[doc/purity-pqc-consensus-v3.md](../../doc/purity-pqc-consensus-v3.md). The
implemented version 2 is described in [pqc-signatures.md](pqc-signatures.md).

## Interpreter approach

Three ways to enforce the oversized element rules were compared.

| | A. Template recognition, then the existing interpreter | B. Template recognition, then a dedicated verifier | C. Four local rules in the existing interpreter |
|---|---|---|---|
| What consensus must parse | Every permitted template | Every permitted template | Nothing beyond the script as today |
| Scripts that can use ML-DSA-65 | Only the templates | Only the templates | Any script |
| Meaning of a template | One implementation, the interpreter | Two: the verifier and the script it stands for | One, the interpreter |
| Change to the interpreter | Pre-check plus a size exemption | None, but a second code path for consensus | The check opcode, the element size loop and the `OP_IF` argument check |
| Adding a script form later | A hard fork per template | A hard fork per template | No consensus change |
| Independent implementation | Template grammar plus interpreter | Template grammar plus verifier | Four rules |

**C is chosen.** It gives the same guarantee for oversized elements as strict
templates (section 8.3 of the consensus document) and keeps the migration
script, time locks and hash locks usable without naming them in consensus. A
and B would make every new script form a hard fork, and B would add a second
implementation of script semantics that has to agree with the interpreter
forever. If strict templates were wanted later, A can be added on top of C as
relay policy without touching consensus.

## Changes to the version 2 code

| Location | Version 2 | Version 3 |
|---|---|---|
| `ScriptExecutionData` (`src/script/interpreter.h`) | scope flag, one-pair flag, check count | scope flag, number of pairs k, check count, the hashes and signature elements already checked |
| `ExecuteWitnessScript` | exactly one key and one signature may be oversized; exactly one check | k keys and k signatures (W1); exactly k checks (W2) |
| `EvalScript`, `OP_CHECKSIG` and `OP_CHECKSIGVERIFY` cases | two operands; dispatch in `EvalChecksigPreTapscript` on a 1952-byte key | in a PQ input with a 32-byte top element: three operands, the previous opcode must be the push `0x20` (K2), SHA-256 of the key must equal the hash (K1), distinctness (W3) |
| `EvalScript`, opcode loop | | remember whether the previous opcode was a direct 32-byte push |
| `EvalScript`, `OP_IF` and `OP_NOTIF` | minimal argument only with `SCRIPT_VERIFY_MINIMALIF` | also in a PQ input (W4) |
| `BaseSignatureChecker::CheckPQCSignature`, signature cache | | unchanged |
| `src/script/script_error.{h,cpp}` | three errors | add errors for the key and commitment rules and for duplicates |
| `IsWitnessStandard` (`src/policy/policy.cpp`) | deducts one pair | deducts k pairs |
| `src/validation.cpp` | flag by height, next-block mempool rules, eviction after a reorganization | unchanged |
| `src/crypto/mldsa65.*`, `src/mldsa-native`, `cmake/mldsa.cmake` | | unchanged |
| `test/functional/test_framework/crypto/mldsa.py` | | unchanged |
| `src/test/pqc_script_tests.cpp`, `test/functional/feature_pqc.py` | | rewritten for the new operands, scripts and rules; see the test plan in the consensus document |

The check count stays an interpreter count, independent of the signature and
script caches. The set of checked hashes and signature elements lives in
`ScriptExecutionData`, which exists per input, so parallel script checks do not
share it.

## Resources

- At most 754 ML-DSA checks fit in a block. The opcode limit allows 201 in one
  input; the multisignature script T3 reaches 33.
- Distinctness (W3) compares the 32-byte hashes and the signature elements of
  at most 201 checks per input.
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

The wallet rules of version 2 for avoiding unspendable coins on a chain
without these rules carry over: move to a T2 output first; create an output
without an EC branch only from a transaction that cannot be replayed; classify
each output by chain attribution and authorization type, with unknown scripts
in a class of their own.
