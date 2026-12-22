# Bitcoin Purity post-quantum signatures (ML-DSA-65)

This document is the source of truth for the post-quantum signature rules.
Code must match it. It specifies a regtest prototype: **no public network has
an activation height**, and the algorithm choice is provisional until mainnet
activation is decided separately.

## Summary

- Fixed-height hard fork, `nPQCActivationHeight`. Unset (never active) on
  mainnet, testnet and signet. Regtest: `-testactivationheight=pqc@<height>`.
- No new opcode, witness version, output type, address format or transaction
  version. The signature hash algorithm is unchanged and there is no
  transaction-level replay protection.
- Scope: inputs that spend a **native P2WSH** output only.
- Algorithm: ML-DSA-65 as specified in FIPS 204.
- Block weight, the witness discount and signature-operation counting are
  unchanged.

## Parameters

| Parameter | Value |
|---|---|
| Algorithm | ML-DSA-65 (FIPS 204, NIST category 3) |
| Interface | pure ML-DSA (`ML-DSA.Verify`), not HashML-DSA |
| Context string | empty (length 0) |
| Public key | 1952 bytes |
| Signature | 3309 bytes |
| Signature element on chain | 3310 bytes: signature followed by one hash type byte |
| Message | the 32-byte BIP143 signature hash |

## Activation

The rules below apply to every transaction in a block whose height is
`nPQCActivationHeight` or greater. The height is that of the block containing
the transaction. All validation below that height is unchanged.

The rules are enabled by their own script verification flag. They are
independent of the reduced-data (RDTS) flags and are not removed by the RDTS
exemption for outputs created before `nReducedDataGrandfatherHeight`.

## Scope

An input is in the *PQC scope* when the output it spends has a scriptPubKey
that is itself a witness version 0 program of 32 bytes. A P2WSH program nested
in P2SH is not in scope. P2WPKH, bare and P2SH scripts and witness version 1
are not in scope.

Outside the PQC scope nothing changes: no element size exemption exists and
every script evaluates exactly as before activation.

## Rules

Let *L* be the stack element size limit that applies to the input: 256 bytes
under the reduced-data rules, 520 bytes for an input exempt from them.

**G1. Dispatch.** `OP_CHECKSIG` and `OP_CHECKSIGVERIFY` perform an ML-DSA-65
check instead of an ECDSA check when all of the following hold:

1. the block height is at least `nPQCActivationHeight`;
2. the input is in the PQC scope;
3. the public key operand is exactly 1952 bytes.

Any other public key length follows the existing rules.

**G2. Verification.** In an ML-DSA-65 check:

- The signature operand must be exactly 3310 bytes.
- Its last byte is the hash type and must be one of `0x01`, `0x02`, `0x03`,
  `0x81`, `0x82`, `0x83`.
- The message is the BIP143 signature hash computed for that hash type exactly
  as for an ECDSA check in a witness version 0 script, including the
  scriptCode, `OP_CODESEPARATOR` and amount rules. The 32 bytes are passed as
  binary in the order the double SHA256 produces them, the same byte string an
  ECDSA check verifies.
- The first 3309 bytes are the signature. The hash type byte is part of the
  message computation but is not passed to the verifier.
- `ML-DSA.Verify(pk, message, signature, ctx = "")` must accept.

If any of these fails, including for an empty signature, the script fails.
The opcode never pushes false and no other algorithm is tried.

**G3. Oversized witness elements.** In the initial witness stack of an input
in the PQC scope, not counting the witnessScript, the elements larger than *L*
must be either none, or exactly two: one of 1952 bytes and one of 3310 bytes.
Data pushes inside the witnessScript are not exempt from *L*.

**G4. Count.** At most one ML-DSA-65 check may be executed per input. If the
witness stack holds the two oversized elements, exactly one must be executed.
This is the number of checks the interpreter executes; it does not depend on
whether a signature or script cache answered the check.

**G5. `OP_CHECKMULTISIG`.** `OP_CHECKMULTISIG` and `OP_CHECKMULTISIGVERIFY`
are unchanged and never perform an ML-DSA-65 check.

**G6. Everything else.** Signature-operation counting, all other opcodes and
all rules outside the PQC scope are unchanged.

### Witness states

| 1952-byte elements | 3310-byte elements | ML-DSA-65 checks | Result |
|---:|---:|---:|---|
| 0 | 0 | 0 | existing rules apply |
| 1 | 1 | 1, successful | valid |
| 1 | 1 | 0 | invalid |
| 1 | 1 | 2 or more | invalid |
| any other combination | | | invalid |

### Outputs by creation and spend height

| Output created | Spent | *L* | ML-DSA-65 |
|---|---|---:|---|
| below `nReducedDataGrandfatherHeight` | before activation | 520 | not available |
| below `nReducedDataGrandfatherHeight` | after activation | 520 | available |
| at or above it | before activation | 256 | not available |
| at or above it | after activation | 256 | available |

## Guarantee and its premises

The rules guarantee that a public key and a signature that receive the size
exemption take part in one successful ML-DSA-65 verification. They do not
guarantee that a valid key or signature carries no other information.

The guarantee relies on scripts being unable to create an element larger than
*L*: pushes are limited to *L* and the concatenation opcodes are disabled, so
an oversized operand of a check can only be a copy of a witness element. **If
an opcode that can produce larger elements is ever enabled, G3 and G4 must be
reviewed again.**

How a script binds the public key to the output is the script's own
responsibility. Consensus does not require a particular commitment.

## Capacity

The smallest input that can execute an ML-DSA-65 check weighs 5435 weight
units (a witnessScript consisting of `OP_CHECKSIG` alone). With the 4,000,000
weight unit block limit, a valid block therefore contains at most 735
successful ML-DSA-65 checks. This is a conservative bound that ignores all
other block content.

## Standard scripts (informative)

Wallets are expected to use two witnessScripts. Neither is a consensus
template.

Dual-path, 65 bytes, for migration:

```
OP_IF
  OP_DUP OP_HASH160 <20-byte EC public key hash> OP_EQUALVERIFY OP_CHECKSIG
OP_ELSE
  OP_DUP OP_SHA256 <32-byte ML-DSA public key hash> OP_EQUALVERIFY OP_CHECKSIG
OP_ENDIF
```

ML-DSA only, 37 bytes:

```
OP_DUP OP_SHA256 <32-byte ML-DSA public key hash> OP_EQUALVERIFY OP_CHECKSIG
```

A threshold signature produced off chain uses the second script: the chain
sees one key and one signature.

## Replay (informative)

Transactions stay valid on a chain that does not enforce these rules whenever
they contain no ML-DSA-65 check. A transaction that spends an input with an
ML-DSA-65 check is invalid there. Avoiding outputs that cannot be spent on
such a chain is left to wallets: move coins to a dual-path output first, then
spend its ML-DSA branch.

## Not specified here

Wallet key derivation, descriptors, PSBT fields and UTXO classification,
threshold signing, an ECDSA or Schnorr sunset, and any mainnet or signet
activation. Relay policy is described in
[docs/api/pqc-signatures.md](../docs/api/pqc-signatures.md).
