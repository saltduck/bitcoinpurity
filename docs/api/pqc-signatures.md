# Post-quantum signature policy and test contract

Normative consensus rules: [doc/purity-pqc-consensus.md](../../doc/purity-pqc-consensus.md).

## Configuration

`-testactivationheight=pqc@<height>` (regtest only) sets the activation
height. Without it the rules never activate. Mainnet, testnet and signet have
no activation height and no option to set one.

There is no option to refuse relay of post-quantum transactions.

## Script errors

| Error | Message | Rule |
|---|---|---|
| `SCRIPT_ERR_PQC_OBJECTS` | Oversized witness elements must be one ML-DSA public key and one signature | G3 |
| `SCRIPT_ERR_PQC_SIG` | Invalid ML-DSA signature | G2 |
| `SCRIPT_ERR_PQC_COUNT` | Invalid number of ML-DSA signature checks | G4 |

An oversized element of any other length keeps the existing
`SCRIPT_ERR_PUSH_SIZE`.

## Mempool

A transaction with an ML-DSA-65 check is accepted once the next block is at
or above the activation height. After a reorganization that leaves the next
block below it, transactions with a native P2WSH input whose witness holds a
1952-byte or 3310-byte element other than the witnessScript are removed with
reason `reorg`.

## Standardness

For an input spending a native P2WSH output whose witness stack, excluding
the witnessScript, contains exactly one 1952-byte and one 3310-byte element:

- `-maxscriptsize` (default 1650) is compared with the serialized witness
  stack size minus 5268 bytes, the serialized size of the two elements
  including their length prefixes. The element count prefix and all other
  elements still count. The dual-path script leaves 68 bytes and the
  ML-DSA-only script 39 bytes.
- The 80-byte witness element limit does not apply to the two elements.

`-maxscriptsize` therefore limits ordinary scripts and the non-exempt part of
a witness. The witnessScript limit (3600 bytes), the element count limit
(100) and the transaction weight limit (400,000) are unchanged, as are all
limits for other transactions. Reject reasons keep their existing names
(`bad-witness-witness-size`, `bad-witness-stackitem-size`).

Transaction weight, fee estimation and block template construction count all
bytes as usual.

## Sizes

| Input | Weight | Virtual size |
|---|---:|---:|
| Dual-path, ML-DSA branch | 5500 | 1375 |
| ML-DSA only | 5471 | 1367.75 |
| Dual-path, EC branch | 340 | 85 |
| Smallest possible ML-DSA input | 5435 | 1358.75 |
