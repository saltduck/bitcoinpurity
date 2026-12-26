# Bitcoin Purity post-quantum signatures (ML-DSA-65)

This document is the source of truth for the post-quantum signature rules.
Code must match it. It specifies a regtest prototype: **no public network has
an activation height**, and the algorithm choice is provisional until mainnet
activation is decided separately.

This is version 3 of the rules. It replaced version 2 before any activation;
section 23 lists the differences.

## 1. Abstract

From a fixed block height, an input that spends a native P2WSH output may
authorize with ML-DSA-65 signatures. `OP_CHECKSIG` and `OP_CHECKSIGVERIFY`
verify an ML-DSA-65 signature when their top operand is a 32-byte SHA-256 hash
written in the witnessScript: the full public key and the signature come from
the witness stack, and the opcode checks the key against the hash. An input
may carry several key and signature pairs, each used by exactly one successful
check. This allows single-signature, migration and M-of-N scripts built from
existing opcodes, without a new opcode, witness version, output type, address
format or transaction version.

## 2. Motivation

Version 2 allowed one ML-DSA-65 check per input and left the way a script
binds the key to the script author. Version 3 changes two things:

- **Multisignature in script.** With one check per input, multisignature needed
  an off-chain threshold protocol, which exists only as proof-of-concept code.
  Version 3 lets a script count M independent signatures out of N committed
  keys.
- **Commitments enforced by consensus.** Every ML-DSA-65 public key is bound to
  a SHA-256 hash that is a literal of the witnessScript, so the output commits
  to it. Scripts cannot use a weaker commitment or none.

Both changes keep the property that matters most for this chain: an oversized
witness element is valid only as a key or signature that a successful
verification actually uses.

## 3. Design goals

1. Post-quantum authorization for native P2WSH outputs with ML-DSA-65.
2. Unused public keys never appear on chain; only their 32-byte hashes do.
3. Every oversized witness element has a verified cryptographic use; P2WSH
   does not become a general store for large data.
4. General script stays available: a script may combine ML-DSA-65 checks with
   time locks, hash locks, branches and ECDSA checks.
5. Nothing valid before activation becomes invalid, and nothing outside native
   P2WSH changes.
6. Rules are deterministic, testable and small enough to implement
   independently.

## 4. Non-goals

- New opcodes, witness versions, output types, address formats, transaction
  versions, or a changed transaction serialization.
- A changed signature hash, or transaction-level replay protection.
- Signature aggregation, threshold cryptography or distributed key generation
  in consensus. A threshold signature made off chain is an ordinary single
  signature here.
- Consensus templates. The scripts in sections 11 to 13 are wallet standards.
- A larger block weight, a changed witness discount, or changed
  `OP_CHECKMULTISIG` semantics.
- Proving that a valid key or signature carries no other information (section
  19).

## 5. Terminology

- **H**: `nPQCActivationHeight`.
- **L**: the stack element size limit that applies to an input: 256 bytes under
  the reduced-data rules, 520 bytes for an input exempt from them because the
  output it spends was created below `nReducedDataGrandfatherHeight`.
- **PQ scope**: an input is in the PQ scope when its transaction is in a block
  of height H or greater and the scriptPubKey it spends is itself a witness
  version 0 program of 32 bytes (native P2WSH, not nested in P2SH).
- **Oversized element**: an element of the initial witness stack, not counting
  the witnessScript, that is larger than L.
- **PQ input**: an input in the PQ scope with at least one oversized element.
- **ML-DSA check**: an execution of `OP_CHECKSIG` or `OP_CHECKSIGVERIFY` that
  rule C1 dispatches to ML-DSA-65.
- **Pair**: one public key element together with one signature element.

MUST, MUST NOT, SHOULD and MAY are used as in RFC 2119. A transaction that
violates a MUST of sections 7 to 10 and 14 is invalid.

## 6. Cryptographic parameters

| Parameter | Value |
|---|---|
| Algorithm | ML-DSA-65, FIPS 204 final, NIST category 3 |
| Interface | pure `ML-DSA.Verify` (FIPS 204 Algorithm 3), not HashML-DSA |
| Context string | empty (length 0) |
| Public key | 1952 bytes |
| Signature | 3309 bytes |
| Signature element | 3310 bytes: signature followed by one hash type byte |
| Public key commitment | SHA-256 of the 1952-byte public key, 32 bytes |
| Message | the 32-byte BIP143 signature hash |

The parameter set is fixed and MUST NOT be altered. The owner chose ML-DSA-65
over ML-DSA-87: by its designers' analysis the best known attacks, classical
and quantum, cost more than 2^128 operations, at about three quarters of the
size. That figure was not checked against the primary document for this
design.
ML-DSA-87 (category 5) remains an option to revisit before any mainnet
activation (section 22).

There is no algorithm identifier byte. The algorithm is identified by the
exact lengths in rules K1 and S1. A future algorithm would be added by a new
hard fork that defines its own lengths; an element of any other length gets no
exemption.

## 7. Activation rules

**G1. Activation.** The rules of this document apply to every transaction in a
block whose height is H or greater, judged by the height of the block that
contains the transaction. H is unset, meaning never, on mainnet, testnet and
signet. Regtest sets it with `-testactivationheight=pqc@<height>`.

**G2. Scope.** The rules apply only to inputs in the PQ scope. P2SH-wrapped
P2WSH, P2WPKH, bare and P2SH scripts, witness version 1 and all other witness
versions MUST validate exactly as before activation.

**G3. Unchanged inputs.** An input in the PQ scope without an oversized element
MUST validate exactly as before activation. In particular a 32-byte operand of
`OP_CHECKSIG` keeps its existing meaning there.

The rules use their own script verification flag. It is independent of the
reduced-data flags and is not removed by the reduced-data exemption.

## 8. Consensus rules

### 8.1 Oversized witness elements

**W1. Shape.** In a PQ input the oversized elements MUST be exactly k elements
of 1952 bytes and k elements of 3310 bytes, for some k ≥ 1. An oversized
element of any other length is invalid. Data pushes inside the witnessScript
are not exempt from L.

**W2. Count.** A PQ input MUST execute exactly k ML-DSA checks. The count is of
checks the interpreter executes and does not depend on signature or script
caches.

**W3. Distinctness.** Within one input, no two ML-DSA checks may have the same
hash operand, and no two may have the same signature element.

**W4. Minimal conditional argument.** In a PQ input the argument consumed by
`OP_IF` or `OP_NOTIF` MUST be either empty or the single byte `0x01`.

### 8.2 The ML-DSA check

**C1. Dispatch.** In a PQ input, `OP_CHECKSIG` and `OP_CHECKSIGVERIFY` perform
an ML-DSA check when the top stack element is exactly 32 bytes. With any other
top element they follow the existing ECDSA rules.

**C2. Operands.** An ML-DSA check pops three elements: the hash (top), the
public key and the signature element. Fewer than three elements on the stack
fails the script.

**C3. Result.** If the check satisfies K1, K2, S1, S2, S3 and W3 and is not
more than the k-th check of the input, `OP_CHECKSIG` pushes the single byte
`0x01` and `OP_CHECKSIGVERIFY` pushes nothing. Otherwise the script fails. The opcode never pushes false, an empty
signature is not a way to skip a key, and no other algorithm is tried.

**C4. `OP_CHECKMULTISIG`.** `OP_CHECKMULTISIG` and `OP_CHECKMULTISIGVERIFY` are
unchanged and never perform an ML-DSA check.

### 8.3 Soundness of the oversized element rules

Scripts cannot create an element larger than L: pushes are limited to L and the
concatenation opcodes are disabled. The public key and signature operands of an
ML-DSA check can therefore only be copies of oversized witness elements. By K1
a check's public key is determined by its hash, by W3 the k checks have k
different hashes and k different signature elements, and by W1 there are
exactly k elements of each length. So every oversized element is the operand of
exactly one successful check, and no key can be counted twice.

**If an opcode that can produce an element larger than L is ever enabled, W1
to W3 MUST be reviewed again.**

## 9. Public key encoding

**K1. Public key.** The public key operand MUST be exactly 1952 bytes, the
FIPS 204 `pkEncode` output, and its SHA-256 hash MUST equal the hash operand.
Every 1952-byte string decodes, so there is no non-canonical encoding to
reject.

**K2. Commitment.** The hash operand MUST have been pushed by the opcode
immediately preceding the check opcode in the witnessScript, and that opcode
MUST be the direct push of 32 bytes (`0x20`). A hash taken from the witness, or
produced or moved by another opcode, fails the script.

Because the witnessScript is committed to by the output, K2 makes the output
commit to the SHA-256 hash of every ML-DSA-65 key that can authorize it.

## 10. Signature encoding

**S1. Signature element.** The signature operand MUST be exactly 3310 bytes:
the 3309-byte FIPS 204 `sigEncode` output followed by one hash type byte.

**S2. Hash type.** The hash type byte MUST be one of `0x01`, `0x02`, `0x03`,
`0x81`, `0x82`, `0x83`.

**S3. Verification.** `ML-DSA.Verify(pk, M, σ, ctx)` MUST accept, where `pk` is
the public key operand, `σ` the first 3309 bytes of the signature element,
`ctx` the empty string and `M` the message of section 14. The verifier applies
the FIPS 204 decoding checks, so a signature with a malformed hint or an
out-of-range response is rejected.

Signing may be hedged or deterministic; both produce signatures that verify
and consensus cannot tell them apart. Wallets SHOULD use the hedged variant,
the FIPS 204 default.

## 11. Single-signature script (wallet standard)

**T1.**

```
<32-byte SHA256(public key)> OP_CHECKSIG
```

Bytes: `20` H(32) `ac`, 34 bytes. Witness stack, bottom to top:
`<signature element> <public key> <witnessScript>`.

## 12. Migration script (wallet standard)

**T2.** Dual-path, spendable with ECDSA or ML-DSA-65:

```
OP_IF
  OP_DUP OP_HASH160 <20-byte EC public key hash> OP_EQUALVERIFY OP_CHECKSIG
OP_ELSE
  <32-byte SHA256(ML-DSA public key)> OP_CHECKSIG
OP_ENDIF
```

Bytes: `63 76 a9 14` KH(20) `88 ac 67 20` H(32) `ac 68`, 62 bytes.

- ML-DSA branch: `<signature element> <public key> <> <witnessScript>`.
- EC branch: `<ECDSA signature> <EC public key> <01> <witnessScript>`. This is
  an ordinary P2WSH spend, valid before activation and on a chain that does
  not enforce these rules. There the other branch cannot succeed, because a
  32-byte operand is not a valid ECDSA public key.

## 13. Multisignature script (wallet standard)

**T3.** M-of-N with independent keys, 1 ≤ M ≤ N ≤ 20:

```
OP_0 OP_TOALTSTACK
{ OP_IF <H_i> OP_CHECKSIGVERIFY OP_FROMALTSTACK OP_1ADD OP_TOALTSTACK OP_ENDIF }   for i = 1..N
OP_FROMALTSTACK <M> OP_NUMEQUAL
```

Bytes: `00 6b`, then N times `63 20` H_i(32) `ad 6c 8b 6b 68`, then `6c`
PUSHNUM(M) `9c`, where PUSHNUM(M) is the single byte `0x50 + M` for M ≤ 16 and
`01` M for M from 17 to 20. The script is 39N + 5 bytes (39N + 6 for M > 16)
and has 6N + 3 counted opcodes.

Witness stack, bottom to top: for i from N down to 1, a signer contributes
`<signature element_i> <public key_i> <01>` and a non-signer the empty element
`<>`; then the witnessScript. The key of H_1 is therefore nearest the top.

The script accepts exactly M signers. Non-signers reveal nothing and carry no
placeholder data. After execution the main stack holds the result alone and the
altstack is empty.

Wallet rules for T3, not consensus:

- The hashes MUST be distinct. A repeated hash could only ever be counted once
  (W3).
- The hashes SHOULD be sorted in ascending byte order, so that the same set of
  keys always gives the same script and address, as BIP67 does for
  `OP_CHECKMULTISIG`.
- N is limited to 20 by wallet convention. The 201-opcode limit allows 33.

The form proposed in the task brief, with `OP_1 OP_ELSE OP_0` in each branch
and a chain of `OP_ADD`, is also valid under these rules. It is 42N + 1 bytes
with 7N counted opcodes and allows N up to 28. T3 is preferred because it is
smaller.

### Sizes

ML-DSA-65, including every length prefix. An input's non-witness part is 41
bytes; weight is 164 plus the witness bytes.

| Script | Script bytes | Counted opcodes | Sigops | Witness elements | Witness bytes | Weight | vsize |
|---|---:|---:|---:|---:|---:|---:|---:|
| T1 single | 34 | 1 | 1 | 3 | 5304 | 5468 | 1367 |
| T2, ML-DSA branch | 62 | 8 | 2 | 4 | 5333 | 5497 | 1374.25 |
| T2, EC branch | 62 | 8 | 2 | 4 | 173 | 337 | 84.25 |
| T3 1-of-1 | 44 | 9 | 1 | 4 | 5316 | 5480 | 1370 |
| T3 1-of-2 | 83 | 15 | 2 | 5 | 5356 | 5520 | 1380 |
| T3 2-of-2 | 83 | 15 | 2 | 7 | 10625 | 10789 | 2697.25 |
| T3 2-of-3 | 122 | 21 | 3 | 8 | 10665 | 10829 | 2707.25 |
| T3 3-of-5 | 200 | 33 | 5 | 12 | 16014 | 16178 | 4044.5 |
| T3 4-of-7 | 278 | 45 | 7 | 16 | 21365 | 21529 | 5382.25 |
| T3 5-of-9 | 356 | 57 | 9 | 20 | 26714 | 26878 | 6719.5 |
| T3 7-of-10 | 395 | 63 | 10 | 25 | 37292 | 37456 | 9364 |
| T3 10-of-15 | 590 | 93 | 15 | 36 | 53299 | 53463 | 13365.75 |
| T3 15-of-15 | 590 | 93 | 15 | 46 | 79644 | 79808 | 19952 |
| T3 15-of-20 | 785 | 123 | 20 | 51 | 79844 | 80008 | 20002 |
| T3 20-of-20 | 786 | 123 | 20 | 61 | 106190 | 106354 | 26588.5 |

For T3 the main stack never holds more than 2M + N + 1 elements and the
altstack never more than one.

## 14. Signature hash

The message of an ML-DSA check is the BIP143 signature hash computed for the
check's hash type exactly as for an ECDSA check in a witness version 0 script:
the same scriptCode, `OP_CODESEPARATOR` and amount rules. The 32 bytes are
passed to the verifier as binary, in the order the double SHA-256 produces
them, the same byte string an ECDSA check verifies. The hash type byte takes
part in computing the message and is not passed to the verifier. BIP143 itself
is unchanged.

## 15. Resource accounting

**R1. Signature operations.** Signature-operation counting is unchanged: each
`OP_CHECKSIG` and `OP_CHECKSIGVERIFY` in a witnessScript counts as one, whether
or not it is executed. A T3 script counts N.

Bounds that follow from the rules and the existing limits:

- **Checks per block.** Each ML-DSA check needs its own pair in the witness
  (5268 bytes serialized) and its own 33-byte push and opcode in the script, at
  least 5302 weight units. A block of 4,000,000 weight units therefore holds at
  most 754 ML-DSA checks, ignoring everything else in it.
- **Checks per input.** The 201-opcode limit allows at most 201 checks in one
  input. T3 reaches 33.
- **Copies.** A script cannot multiply oversized elements without bound: at
  most about 600 copies, 2 MB, before a script fails on the opcode limit.

Measured on two x86_64 virtual machines with the portable C code and noisy
timings: one ML-DSA-65 verification takes 0.12 to 0.24 ms, three to four times
an ECDSA P2WPKH input on the same host. A block full of ML-DSA checks then
costs at most about 0.2 s of single-threaded verification, against 2.5 to 5 s
for a block that spends the whole 80,000 signature-operation budget on ECDSA.
**These figures are from virtual machines of one architecture. Whether
signature operations need a separate weight for ML-DSA is open until the
benchmarks of section 20 are run.**

Theoretical block capacity with the existing 4,000,000 weight unit limit:

| Transaction, one input and two P2WSH outputs | Weight | Per block | Per second |
|---|---:|---:|---:|
| T1 single | 5854 | 683 | 1.14 |
| T3 2-of-3 | 11215 | 356 | 0.59 |
| T3 3-of-5 | 16564 | 241 | 0.40 |

A T1 input weighs as much as about 20 P2WPKH inputs, so a block mixes the two
in that proportion.

## 16. Standardness policy

Relay policy is not consensus. See
[docs/api/pqc-signatures.md](../docs/api/pqc-signatures.md). In short:
the serialized pairs are deducted from the `-maxscriptsize` witness check and
exempt from the 80-byte witness element limit, everything else keeps the
existing limits, the mempool applies the rules of the next block, and after a
reorganization below H it evicts ML-DSA spends.

## 17. Wallet compatibility

Nothing here needs a wallet change for a sender: T1, T2 and T3 outputs are
ordinary P2WSH addresses. Receiving and spending need new wallet code. BIP32
public derivation, output descriptors and PSBT have no ML-DSA support, and none
is assumed. The work is described in
[docs/architecture/pqc-signatures.md](../docs/architecture/pqc-signatures.md)
and is not part of consensus.

Avoiding outputs that cannot be spent on a chain without these rules stays a
wallet duty: move coins to a T2 output first, then spend its ML-DSA branch. A
transaction is not replayable there when it has an input with an ML-DSA check,
or an input known to exist only on this chain, and all of its signatures use
`SIGHASH_ALL`. Only such a transaction should create an output without an EC
branch.

The addresses a wallet gives out for receiving payments should be T2
addresses, so that coins received on a chain without these rules can be spent
there. A wallet does not control the transactions of those who pay it: a payer
may spend coins that exist on both chains, and such a payment is valid on a
chain without these rules as well. There the coins arrive at the same address.
In a T2 output the receiver can spend them through the EC branch. In a T1 or
T3 output nobody can ever spend them, because the 32-byte hash is not a valid
ECDSA public key. T1 and T3 addresses are for the wallet's own second step.

## 18. Backward compatibility

- Before H every block validates as before.
- Outside the PQ scope, and for inputs in it without an oversized element,
  validation is unchanged (G2, G3). Before activation no valid spend has an
  oversized element, so no valid spend changes meaning.
- W4 applies only to PQ inputs. Other P2WSH scripts keep the consensus rule
  that any non-zero value is a true `OP_IF` argument.
- This is a hard fork: a node without these rules rejects a block containing a
  PQ input.

## 19. Security considerations

**What the rules guarantee.** In a valid block, every witness element larger
than L in a native P2WSH input is an ML-DSA-65 public key or signature that one
successful verification used; every such key hashes to a SHA-256 value that is
a literal of the script the output committed to; and no key is counted twice in
one input.

**What they do not guarantee.**

- A hash in a script that no signer uses can be any 32 bytes. A T3 script with
  N keys can carry up to 32(N − 1) such bytes. This is no more than an
  ordinary P2WSH script can already carry, and it lives in the witness, not in
  the UTXO set.
- A real key pair can be generated so that 32 bytes of its public key are
  chosen freely, and a signer can vary the randomness of a signature.
- The rules cannot show that valid cryptographic data carries no information.

**Script authorship.** K2 binds each key to the output. Everything else about a
script, such as who may spend and when, is its author's responsibility, as for
any P2WSH script.

**Malleability.** ML-DSA is strongly unforgeable, so a third party cannot
produce a different valid signature, and W4 fixes the selectors. For T1, T2 and
T3 a third party cannot change the witness of a valid spend.

**Hash commitments.** A key is revealed only when it signs. An output is exposed
to an attacker who can break ML-DSA-65 only after one of its keys has signed,
and to one who can break SHA-256 preimage resistance at 256 bits.

**Migration.** A T2 output is a migration state: its EC branch stays spendable
by ECDSA until ECDSA spending is retired by a separate decision.

## 20. Test plan

Every rule has tests with a fixed expected result. Unit tests in
`src/test/pqc_script_tests.cpp` exercise the interpreter directly;
`test/functional/feature_pqc.py` exercises blocks and the mempool with
signatures made by the independent Python implementation. The test cases name
the entries of this table.

| Test | Rule | Content |
|---|---|---|
| TG1 | G1 | Blocks and mempool at heights H−2, H−1 and H; reorganization across H; restart |
| TG2 | G2 | The same witness under P2SH-wrapped P2WSH, P2WPKH, P2SH, bare script and tapscript gives the pre-activation result |
| TG3 | G3 | `<32 bytes> OP_CHECKSIG OP_NOT` without an oversized element stays valid; ECDSA P2WSH scripts are unchanged |
| TW1 | W1 | k = 1, 2, 20; one key without a signature and the reverse; unequal counts; neighbouring lengths; a 1952-byte push in the script |
| TW2 | W2 | A pair that no check uses; a script that would check more often than there are pairs; cache hit and miss give the same result |
| TW3 | W3 | The same hash checked twice; the same signature element used twice |
| TW4 | W4 | A PQ input with selector `0x02`, `0x0100` or `0x80` is rejected; the same selector in a non-PQ input stays valid |
| TC1 | C1 | A 33-byte EC key in a PQ input takes the ECDSA path; a script mixing one ECDSA and one ML-DSA check |
| TC2 | C2 | Fewer than three elements |
| TC3 | C3 | `OP_CHECKSIG OP_NOT` with a bad signature fails instead of succeeding; empty signature |
| TC4 | C4 | `OP_CHECKMULTISIG` fed a pair keeps its ECDSA behaviour |
| TK1 | K1 | Key of 1951 or 1953 bytes; key that does not match the hash |
| TK2 | K2 | Hash supplied in the witness; hash pushed with `OP_PUSHDATA1`; another opcode between push and check; hash selected by a branch |
| TS1 | S1 | Signature element of 3309 or 3311 bytes |
| TS2 | S2 | Each of the six hash types; `0x00`, `0x04`, `0x40`, `0x80`, `0x84`, `0xff` |
| TS3 | S3 | NIST ACVP verification vectors; modified signature, key, message; another transaction, amount or scriptCode; `OP_CODESEPARATOR` |
| TR1 | R1 | Sigop count of T1, T2, T3; T3 with 33 keys valid and with 34 rejected on the opcode limit |
| TT1 | T1 | Valid spend; extra witness element |
| TT2 | T2 | Both branches; the ML-DSA branch without the rules |
| TT3 | T3 | Every M-of-N of section 13 with several signer sets; M−1 and M+1 signers; a signer in the wrong position; an extra element |
| TP1 | policy | Deduction of k pairs, element limit, `-maxscriptsize`, data carrier accounting |
| TX1 | all | Signatures by the Python implementation verified by the node, and the reverse for the library's signatures |

Benchmarks, to be run on Apple Silicon, Linux x86_64 with and without AVX2,
Linux ARM64 including a Raspberry Pi 5, and Windows x86_64: one verification;
validation of T1 and T3 inputs; a block of 754 checks, serial and parallel;
peak memory of script execution; regression of ECDSA validation.

The benchmarks have been run on one machine only (section 15).

## 21. Deployment considerations

- Activation is regtest only. A mainnet height needs a frozen
  specification, a second implementation, wallet recovery tests and a public
  test network run.
- ECDSA and Schnorr spending are not retired by this document.

## 22. Open questions

1. Whether signature operations need a separate weight for ML-DSA, after the
   benchmarks.
2. Whether to revisit ML-DSA-87 before a mainnet activation.
3. A wallet key derivation scheme, descriptor fragments and PSBT fields for
   ML-DSA-65.
4. A migration script for multisignature wallets (an EC multisignature branch
   beside a T3 branch).
5. The final choice of verifier library and its optimized backends.
6. Whether, and when, to retire ECDSA and Schnorr spending.

## 23. Changes from version 2

| Version 2 | Version 3 |
|---|---|
| Kept: fixed-height hard fork, native P2WSH only, ML-DSA-65, pure interface, empty context, 3310-byte signature element, six hash types, BIP143 message, a failed check fails the script, `OP_CHECKMULTISIG` unchanged, sigop counting unchanged, no replay protection | |
| Dispatch on a 1952-byte public key as top operand; two operands | Dispatch on a 32-byte hash as top operand in a PQ input; three operands (C1, C2) |
| The script decides how to bind the key | The key must match a SHA-256 hash that is a literal of the script (K1, K2) |
| Exactly one key and one signature may be oversized | k keys and k signatures (W1) |
| At most one check per input | Exactly k checks, with distinct hashes and signatures (W2, W3) |
| `OP_IF` arguments minimal by policy only | Minimal by consensus in a PQ input (W4) |
| Multisignature only by an off-chain threshold signature | M-of-N in script (T3); a threshold signature still works as T1 |
| Wallet scripts of 37 and 65 bytes | 34 and 62 bytes (T1, T2) |

Not taken from the task brief for this version, by owner decision: ML-DSA-87,
consensus byte-level templates, and an algorithm identifier byte (version 2
never had one).

## 24. References

- NIST FIPS 204, Module-Lattice-Based Digital Signature Standard.
- BIP141, BIP143, BIP144, BIP147, BIP67, BIP174, BIP370.
- This repository:
  `src/script/interpreter.cpp` (`EvalScript`, `EvalChecksigPreTapscript`,
  `ExecuteWitnessScript`, `VerifyWitnessProgram`); `src/script/script.h`
  (`MAX_SCRIPT_ELEMENT_SIZE` 520, `MAX_SCRIPT_ELEMENT_SIZE_REDUCED` 256,
  `MAX_OPS_PER_SCRIPT` 201, `MAX_SCRIPT_SIZE` 10000, `MAX_STACK_SIZE` 1000);
  `src/consensus/consensus.h` (`MAX_BLOCK_WEIGHT` 4000000,
  `MAX_BLOCK_SIGOPS_COST` 80000); `src/policy/policy.h`
  (`DEFAULT_SCRIPT_SIZE_POLICY_LIMIT` 1650,
  `MAX_STANDARD_P2WSH_STACK_ITEM_SIZE` 80, `MAX_STANDARD_P2WSH_STACK_ITEMS`
  100, `MAX_STANDARD_P2WSH_SCRIPT_SIZE` 3600, `MAX_STANDARD_TX_WEIGHT` 400000).
- mldsa-native v2.1.0, vendored in `src/mldsa-native`.

### Status of the statements in this document

- **Confirmed in the source code:** the limits listed above; that opcodes above
  `OP_16` count toward the opcode limit whether executed or not; that the
  minimal `OP_IF` argument is policy only for witness version 0; that witness
  scripts require a clean stack by consensus; that the concatenation opcodes
  are disabled.
- **Confirmed by the tests:** the behaviour of T1, T2, T3 and of the brief's
  alternative, the sizes of section 13, and the opcode limits.
- **Design decisions of this version:** rules G1 to G3, W1 to W4, C1 to C4,
  K1, K2, S1 to S3, R1, and the scripts T1 to T3.
- **Assumptions to be tested:** the timing figures of section 15 on other
  hardware.
- **Owner decisions:** ML-DSA-65; consensus-enforced commitments; M-of-N in
  script; templates as wallet standards; no replay protection.
