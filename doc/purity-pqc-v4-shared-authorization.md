# Bitcoin Purity post-quantum signatures, version 4: shared authorization

This document specifies a regtest prototype. **No public network has an
activation height for it**, and without one a node rejects every transaction
that depends on it. It builds on version 3,
[purity-pqc-consensus.md](purity-pqc-consensus.md), referred to below as "v3".
The consensus rules SA1 to SA12 are implemented; the wallet rules of section 9
are not.

Version 4 is an increment to v3 as of commit
`67dae29ab82197dfb589340661618472672107db`. Sections 7 to 10, 14 and 15 of v3
are included by reference. Only the differences stated in rules SA1 to SA12
take precedence; every other transaction, block and script rule is unchanged.

Rule names: SA1 to SA12 are rules C1 to C12 of the owner's draft
"Bitcoin Purity PQC v4, 4.0-draft.1" (2026-12-23), and SW1 to SW3 are its
wallet rules W1 to W3. They are renamed here because v3 already uses C1 to C4
and W1 to W4.

## 1. Abstract

From a second fixed height, a transaction whose inputs all spend the exact
single-signature script T1 may authorize all inputs that share one script with
one ML-DSA-65 public key and one signature. The first input of each script
carries the key and the signature; the others carry only the script. A
transaction of N inputs over G distinct scripts carries G keys, G signatures
and runs G verifications, instead of N.

## 2. Scope and owner decisions

- Shared authorization is open to the exact T1 script only. The dual-path
  script T2, the multisignature script T3 and general scripts keep working
  under v3 and cannot be members of a shared group (owner, 2026-12-23).
- The shared path is a consensus template, allows `SIGHASH_ALL` only, uses a
  non-empty FIPS 204 context and is decided per transaction. On the ordinary
  path the v3 decisions stand: no templates, six hash types, empty context,
  rules local to one input.
- No new opcode, witness version, output type, address format, transaction
  version or network serialization. No chain identifier and no replay
  protection.
- Block weight (4,000,000), the witness discount and static signature
  operation counting are unchanged.
- The local witness storage scheme of the same draft does not change the set of
  valid blocks. It is specified in
  [purity-pqc-witness-storage.md](purity-pqc-witness-storage.md).

## 3. Notation

`H` is one SHA-256, `D` is double SHA-256. `CS` is the shortest CompactSize
encoding. `LE32` and `LE64` are little-endian fixed-width integers. Hashes are
concatenated as raw digest bytes, not as reversed display hex. Indices start
at 0. Witness stacks are written in wire order, bottom to top.

```text
K  = H(pk)                         # pk is 1952 bytes
S  = 0x20 || K || 0xac             # T1, exactly 34 bytes
P  = 0x00 || 0x20 || H(S)          # native P2WSH, 34 bytes
```

## 4. Activation

**SA1. Inheritance.** As stated in the introduction. Rules of the storage,
wallet and implementation layers MUST NOT change the set of valid blocks.

**SA2. Heights.** H3 is the v3 activation height `nPQCActivationHeight`. H4 is
the shared authorization height. Both are judged by the height h of the block
that contains the transaction. Unset means never. Setting H4 requires H3 to be
set and H4 ≥ H3; a node MUST refuse to start otherwise. They may be equal.
Mainnet, testnet and signet set neither; only regtest can set H4, with
`-testactivationheight=pqcshared@<height>`.

| Height | Validation |
|---|---|
| h < H3 | Existing rules, no post-quantum exception |
| H3 ≤ h < H4 | v3 |
| h ≥ H4 | SA4 decides whether a transaction is a shared candidate; every other transaction follows v3 |

The height at which an output was created does not matter. The reduced-data
grandfathering exemption keeps its own rules. Version 4 accepts spends that
always failed before, so it is a hard fork.

**SA3. Exact template.** A shared input MUST spend a real previous output
whose scriptPubKey equals P byte for byte, with an empty scriptSig. P2SH
nesting, a non-minimal push, extra bytes and branches are not T1.

## 5. Dispatch and groups

**SA4. Trigger.** The existing checks of transaction structure, duplicate
inputs, existence of the spent outputs, amounts, maturity and lock times run
first. A coinbase never enters the shared path. For h ≥ H4, for each input i:

```text
trigger(i) =
    scriptSig_i is empty
    AND witness_i has exactly one element S
    AND S matches SA3
    AND prevout_i.scriptPubKey == 0x00 || 0x20 || H(S)
```

With no triggering input the transaction MUST be validated by the existing
rules in full, including the six hash types and the empty context of v3. With
at least one triggering input the whole transaction MUST satisfy SA5 to SA11;
any violation makes it invalid and there is no fallback to v3. Missing data
about a spent output means validation cannot be completed; it MUST NOT be
read as success of either path.

**SA5. Groups.** Every input MUST have an empty scriptSig and a non-empty
witness whose last element is a script S matching SA3, and MUST spend the
output P of that S. Inputs are grouped by byte equality of the complete S, not
by address string, wallet ownership, key prefix or partial script match. The
first input of a group, in input order, is its primary input a; the others are
secondary inputs. Groups may interleave.

| Input | Witness, exactly | Oversized elements | Verifications |
|---|---|---:|---:|
| Primary, also of a one-member group | `[σ ∥ 01, pk, S]` | 2 | 1 |
| Secondary | `[S]` | 0 | 0 |

The draft also requires at least one group with two or more inputs. This
follows from SA4 and the table: a triggering input is a secondary input, and
its group has a primary input before it.

**SA6. Shape and success.** σ is 3309 bytes, `01` is the single byte `0x01`,
pk is 1952 bytes and H(pk) MUST equal the K of S. Empty placeholders, extra
elements, indices, bitmaps, a second primary input in a group and nested
references are invalid. A one-member group in a shared transaction also uses
the context of SA8. Authorization of the transaction passes only when every
primary signature verifies and every input has the required shape. All other
validity checks still apply.

**Disjointness from v3.** A one-element witness does not trigger by itself: an
ordinary P2WSH `[OP_TRUE]` spend keeps its rules. A real triggering input
leaves `OP_CHECKSIG` without operands under v3 and always failed. The shared
path therefore accepts no transaction that v3 accepts, and the reverse.

## 6. Message and context

**SA7. Message.** The algorithm is pure ML-DSA-65 of FIPS 204. The message M
is the 32-byte BIP143 `SIGHASH_ALL` digest of the primary input. The trailing
`01` of the signature element goes into the digest only; the verifier receives
the first 3309 bytes. Every other hash type value is invalid.

```text
Out(i) = LE64(value_i) || CS(len(P_i)) || P_i
U      = H(CS(N) || Out(0) || ... || Out(N-1))
M_a    = D(LE32(version) || hashPrevouts || hashSequence ||
           outpoint_a || 0x22 || S_a || LE64(value_a) ||
           LE32(sequence_a) || hashOutputs ||
           LE32(locktime) || LE32(1))
```

`Out(i)` is the spent output of input i. `hashPrevouts`, `hashSequence` and
`hashOutputs` are as in BIP143. `0x22` is the CompactSize of 34. T1 has no
`OP_CODESEPARATOR`. M_a is exactly what `SignatureHash` computes today for
that input; U is new.

**SA8. Context.**

```text
tag   = ASCII("P2WSH/ML-DSA-65/group/v1")      # 24 bytes, case-sensitive, no NUL
ctx_a = tag || U || LE32(a)                    # 60 bytes
ok_a  = ML-DSA-65.Verify(pk_a, M_a, sigma_a, ctx_a)
```

The context is passed through the FIPS 204 external interface, which adds its
own prefix and length. HashML-DSA MUST NOT be used. Every `ok_a` MUST be true.
A signature made with the empty context MUST NOT be accepted as a group
signature.

**SA9. What is committed.** `SIGHASH_ALL` fixes the ordered outpoints,
sequences, outputs, version and lock time. U binds the amount and scriptPubKey
of every input, and `a` binds the position of the primary input. The groups
follow uniquely from the spent outputs, so no separate member list is signed.
A signature does not cover itself or other signatures. A signer has to check
all inputs, the fee, the outputs and the members of its group.

This isolates the two authorization modes from each other. It is not replay
protection: two chains with these rules and the same unspent outputs accept
the same authorization.

## 7. Invariants and resources

**SA10. Use of oversized data.** With N inputs in G groups, the shared path
has exactly G keys, G signatures and G verifications that must succeed, one
pair per primary input. A primary input meets the same key hash and success
conditions as exact T1 under v3, with v3 rules S2 and S3 replaced by SA7 and
SA8. A secondary input is authorized only when SA6 holds for the whole
transaction, which is the one exception to v3 rule G3. On the ordinary path
v3 rules W1 to W4, K1, K2 and C1 to C4 are unchanged. The general element
size limit and `OP_CHECKMULTISIG` are not relaxed.

**SA11. Resources.** Weight is counted as in BIP141. Each T1 `OP_CHECKSIG`
counts as one static signature operation, N in total. A cache hit changes
neither the obligation to verify nor the count. The limits stay 4,000,000
weight units and 80,000 signature operation cost per block.

**SA12. Determinism and activation boundary.** The result MUST NOT depend on
the order in which inputs are scheduled, the degree of parallelism, cache
state or local storage settings. The mempool applies the rules of the next
block. After a reorganization across H4 the affected transactions and their
descendants are judged again; a shared transaction that is no longer valid
MUST NOT stay in block templates, and a failure recorded before H4 MUST NOT be
reused after H4 is reached again.

## 8. Sizes

N < 253 inputs, two 34-byte P2WSH outputs, G groups. B is the size without
witness, W the witness bytes including marker and flag. A primary witness is
5304 bytes, a secondary one 36 bytes.

```text
B  = 96 + 41N                   W = 2 + 36N + 5268G
WU = 4B + W = 386 + 200N + 5268G
```

| N | Weight, independent (v3) | Weight, one group | Verifications |
|---:|---:|---:|---:|
| 2 | 11,322 | 6,054 | 2 → 1 |
| 5 | 27,726 | 6,654 | 5 → 1 |
| 10 | 55,066 | 7,654 | 10 → 1 |
| 20 | 109,746 | 9,654 | 20 → 1 |
| 100 | 547,186 | 25,654 | 100 → 1 |

A secondary input costs 200 weight units. Under the existing limits a block
holds 7 independent 100-input transactions or 155 shared ones. Inputs with
different scripts gain nothing.

## 9. Wallet rules (not consensus)

"Old chain" means a chain with the existing witness version 0 and ECDSA rules
and without these rules.

**SW1. Two risks.** An old chain accepts a transaction that creates a T1
output and can never spend that output. A shared transaction spends T1
outputs only, so nobody can make a valid witness for it there.

| Transaction | On the old chain | Strict wallet |
|---|---|---|
| Coins that exist on both chains pay a T1 output directly | Coins may be locked | Refuse |
| Coins that exist on both chains move to the wallet's own T2 output | Replayable, EC branch remains | Only when a transfer on both chains and its fee are accepted |
| The ML-DSA branch of T2 creates a T1 output | The witness is invalid, the EC branch remains | Still require isolation evidence |
| A necessary input spends exact T1, or is otherwise isolated | The input cannot be satisfied | Allow after checking |

**SW2. Isolation evidence.** In strict mode at least one necessary input of
the transaction has one of the following, established by the wallet from the
history of a validating node it trusts and never from an unchecked PSBT flag.
All signatures use `SIGHASH_ALL` without `ANYONECANPAY`.

- The input, or an ancestor transaction, spends an exact T1 output.
- The input descends from a matured coinbase that exists on this chain only,
  with the txid and output index of every hop checked. A different block hash
  or an empty `gettxout` is not enough.
- A conflicting transaction that spends the same input is confirmed in a fixed
  prefix of the old chain. This holds only while that prefix is not
  reorganized.

**SW3. Signer and recovery.** Give out T2 addresses for receiving and keep the
EC recovery key. Without isolation evidence, and when the old-chain balance is
to stay put, do not sign. Never sign an old-chain-compatible witness for a
transaction meant to move coins to post-quantum-only outputs. Check all
inputs, amounts, change and fee, and check again after combining PSBTs, fee
bumping, a reorganization or restoring a backup. A published signature cannot
be withdrawn.

Wallet rules cannot bind an external payer. Version 4 does not protect
old-chain balances unconditionally.

## 10. Implementation

- **Transaction level.** `PrecomputedTransactionData::Init` decides SA4 to SA6
  once per transaction from the witnesses and the spent outputs: no shared
  transaction, a shared transaction with an invalid structure, or a valid
  structure with the primary inputs and U. Without the spent outputs of the
  whole transaction nothing is decided and every input follows v3, under which
  a script-only input fails.
- **Input level.** With `SCRIPT_VERIFY_PQC_SHARED`, `VerifyWitnessProgram`
  asks the signature checker for the role of a native P2WSH input. In a shared
  transaction no script runs. A secondary input passes on the structure alone;
  the transaction is valid only if every input passes, so it depends on the
  primary input of its script, whatever the order or parallelism of the
  checks. A primary input checks the key against the script and the signature
  with the context of SA8.
- **Order of checks and errors.** Structure first: every input of a
  transaction that breaks SA5 or SA6 fails with `SCRIPT_ERR_PQC_SHARED`. Then,
  per primary input, the key (`SCRIPT_ERR_PQC_PUBKEY`) and the hash type byte
  and signature (`SCRIPT_ERR_PQC_SIG`).
- **Caches.** The signature cache entry for ML-DSA-65 includes the context.
  The script execution cache is keyed by wtxid and flags, and the flag is part
  of them.
- **Activation.** `nPQCSharedActivationHeight`; blocks get the flag by their
  own height, the mempool by the height of the next block. After a
  reorganization that leaves the next block below H4, transactions with a
  native P2WSH input whose witness is the T1 script alone are removed with
  their descendants.
- **Relay policy.** Unchanged: a secondary witness is one 34-byte element and
  the primary input has the one pair that is already deducted.

## 11. Test plan

| Test | Rule | Content |
|---|---|---|
| A01 | SA2 | Heights H4−1, H4, H4+1; H3 equal to H4 and apart; invalid configuration |
| A02 | SA4, SA10 | All v3 tests; T2, T3, a one-element `OP_TRUE` witness, nesting and the six hash types keep their result |
| A03 | SA4 to SA6 | A triggering input with an ordinary input; no primary input; primary input not first; second primary input; extra element; non-empty scriptSig |
| A04 | SA7 to SA9 | A changed outpoint, input order, amount or script of another input, output, context or hash type |
| A05 | SA11, SA12 | Serial and parallel validation, cold and warm caches, a bad primary signature with valid secondary inputs |
| A06 | SA12 | Reorganization out of and back into H4; mempool descendants and block templates |
| A07 | SA6, SA8 | An ordinary v3 transaction with one witness replaced by `[S]` is rejected without affecting the original transaction; group signatures copied onto every input are rejected |

## 12. Status of the statements in this document

- **Checked by arithmetic:** the size formulas and table of section 8.
- **Confirmed by the tests** of `src/test/pqc_shared_tests.cpp` and
  `test/functional/feature_pqc_shared.py` (see TASK-20261223-0928-03): tests
  A01 to A07, unchanged ordinary spends with the six hash types, the weight
  formula and relay. The functional test passes with parallel script checks
  and, run by hand, with `-par=1`.
- **Confirmed by an executable model** with real ML-DSA-65 keys and signatures
  (see TASK-20261223-0928-01): the valid layouts, the weight formula, that the
  message of SA7 equals the existing BIP143 digest, the activation heights,
  unchanged v3 behaviour of exact T1 with the six hash types, isolation of the
  two modes in both directions, and the rejections of A03 and A04. The model
  covers the shared path and exact T1 only; it is not the node's interpreter.
- **Reasoned, not tested:** the wallet rules.
- **Not reproduced:** the transaction and disk vectors of the draft, whose
  vector file was not available.

## 13. Open questions

1. Reach. Wallets give out T2 addresses for receiving, and T2 outputs cannot
   be group members. Shared authorization then serves outputs a wallet pays to
   itself and coinbase outputs paid to a fixed T1 address.
2. A shared transaction cannot contain any input that is not exact T1, for
   example one that only pays the fee.
3. Address reuse. The saving exists only for outputs with the same script.
   After the first spend the public key is known, and later payments to that
   address no longer have the hash protection of v3 section 19.
4. The third row of the table in SW1 is stricter than v3 section 17, which
   treats a transaction with an ML-DSA check as not replayable. The remaining
   risk is the owner signing the EC branch for the same transaction, which SW3
   forbids.
5. The draft's research option of a 16-fold discount for verified keys and
   signatures assumes a block of 32,000,000 vB. It is not part of this
   document.
6. The open questions of v3 section 22 remain.
