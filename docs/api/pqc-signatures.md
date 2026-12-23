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
| `SCRIPT_ERR_PUSH_SIZE` (existing) | Push value size limit exceeded | W1, an oversized element of another length; a large push in the script |
| `SCRIPT_ERR_PQC_OBJECTS` | Oversized witness elements must be ML-DSA public keys and as many signatures | W1, unequal numbers of keys and signatures |
| `SCRIPT_ERR_PQC_COUNT` | Invalid number of ML-DSA signature checks | W2, more or fewer checks than pairs |
| `SCRIPT_ERR_PQC_DUPLICATE` | ML-DSA public key or signature used twice | W3 |
| `SCRIPT_ERR_MINIMALIF` (existing) | OP_IF/NOTIF argument must be minimal | W4 |
| `SCRIPT_ERR_PQC_PUBKEY` | ML-DSA public key does not match its hash | K1, wrong key length or hash mismatch |
| `SCRIPT_ERR_PQC_COMMITMENT` | ML-DSA public key hash is not a literal of the script | K2, hash not pushed by the preceding `0x20` push |
| `SCRIPT_ERR_PQC_SIG` | Invalid ML-DSA signature | S1, S2, S3 |
| `SCRIPT_ERR_INVALID_STACK_OPERATION` (existing) | Operation not valid with the current stack size | C2 |

## Mempool

A spend with an ML-DSA check is accepted once the next block is at or above
the activation height. After a reorganization that
leaves the next block below it, transactions with a native P2WSH input whose
witness holds a 1952-byte or 3310-byte element other than the witnessScript
are removed with reason `reorg`.

## Standardness

For an input spending a native P2WSH output whose witness stack, excluding the
witnessScript, contains k elements of 1952 bytes and k of 3310 bytes, k ≥ 1:

- `-maxscriptsize` (default 1650) is compared with the serialized witness
  stack size minus 5268k bytes, the serialized size of the pairs including
  their length prefixes.
- The 80-byte witness element limit does not apply to those 2k elements.

All other limits are unchanged: witnessScript 3600 bytes, 100 witness
elements, transaction weight 400,000, and the minimal `OP_IF` argument, which
is already relay policy for every witness version 0 script.

What is left after the deduction, for the wallet scripts:

| Script | Bytes counted against `-maxscriptsize` |
|---|---:|
| T1 single | 36 |
| T2, ML-DSA branch | 65 |
| T3 2-of-3 | 129 |
| T3 3-of-5 | 210 |
| T3 20-of-20 | 830 |

A standard transaction of 400,000 weight units holds at most 73 T1 inputs, 36
T3 2-of-3 inputs, or 3 T3 20-of-20 inputs.

## Wallet scripts

Exact bytes, sizes and witness layouts of T1, T2 and T3 are in sections 11 to
13 of the consensus document. They are wallet standards and are not recognized
by consensus or by relay policy.

## Shared authorization (version 4, regtest prototype)

Rules: [doc/purity-pqc-v4-shared-authorization.md](../../doc/purity-pqc-v4-shared-authorization.md).

`-testactivationheight=pqcshared@<height>` (regtest only) sets the height.
The node refuses to start unless `pqc@<height>` is also given, at or below it:
`-testactivationheight=pqcshared@height needs -testactivationheight=pqc@height at or below it.`

| Error | Message | Rule |
|---|---|---|
| `SCRIPT_ERR_PQC_SHARED` | Invalid shared ML-DSA authorization | SA5, SA6: reported for every input of a transaction with a script-only input and a broken structure |
| `SCRIPT_ERR_PQC_PUBKEY` (existing) | ML-DSA public key does not match its hash | SA6, primary input |
| `SCRIPT_ERR_PQC_SIG` (existing) | Invalid ML-DSA signature | SA7, SA8, primary input: hash type other than `SIGHASH_ALL`, or the signature does not verify with the group context |
| `SCRIPT_ERR_WITNESS_MALLEATED` (existing) | Witness requires empty scriptSig | An input with a scriptSig, as for any native witness input |

The structure is checked before any key or signature. Block validation
checks inputs in parallel and reports the error of one failing input.

A shared transaction is accepted to the mempool once the next block is at or
above the height. After a reorganization that leaves the next block below it,
transactions with a native P2WSH input whose only witness element is the
single-signature script are removed with reason `reorg`, together with their
descendants.

Standardness has no new exemption: the witness of a secondary input is one
34-byte element, and a primary input has the one pair that is already
deducted.

## Witness storage (regtest prototype)

Rules: [doc/purity-pqc-witness-storage.md](../../doc/purity-pqc-witness-storage.md).

### Options

| Option | Meaning |
|---|---|
| `-pqwitnessstorage=<off\|split\|prune>` | Regtest only, default `off`. `split` stores verified keys and signatures of buried block files apart; `prune` deletes them afterwards |
| `-pqwitnesskeep=<n>` | Most recent blocks left untouched. Default 2016, minimum 291 |
| `-pqstoragecrashpoint=<n>` | Test only: exit at step n of an operation |

Refused at startup: the mode on another chain than regtest; with `-prune`;
with `-txindex`, also when the mode is off and converted files exist;
`-reindex` when converted files exist; `-reindex-chainstate` when bodies were
deleted; a retention depth below 291; an unknown mode.

### RPC

| RPC | Result |
|---|---|
| `getpqstorageinfo` | `mode`, `keep`, `split_blocks`, `pruned_blocks`, `copied_blocks`, `split_bytes`, `released_bytes`, `earliest_complete_height`, `corrupt` (block hashes), `refill` (height and hash of blocks a chain switch waits for) |
| `processpqstorage` | Flushes and runs a pass now. `converted_blocks`, `pruned_blocks`. Error when the mode is off |
| `getpqblockview "blockhash"` | `version`, `hash`, `height`, `state` (`full`, `split` or `pruned`), and for a split or pruned block `integrity`, `original_size`, `kept_size` and per transaction `txid`, `wtxid` (the original one) and `moved`: `vin`, `witness_index`, `kind`, `offset`, `size`, `witness_script`. No hex that could be broadcast |
| `exportpqstorage` | With the mode off: rebuilds original block files. `exported_files`, `incomplete_files` (those with deleted bodies) |

### Behaviour of existing interfaces

| Interface | For a block with deleted bodies |
|---|---|
| `getblock`, REST block | Error "Block not available (post-quantum witness data deleted)" |
| `getrawtransaction` with a block hash | Error "Block not available" |
| `getblockheader`, UTXO queries | Unchanged |
| `invalidateblock` at or below such a block | Error, nothing is disconnected |
| `submitblock` with the complete block | Restores the block if it is byte for byte the original; otherwise the block stays as it is |
| Announced services | `NODE_NETWORK_LIMITED` without `NODE_NETWORK`, from startup in prune mode and whenever such a block exists |

A split or copied block is served exactly as before. A split block whose
records fail a check is not served, and its hash is listed under `corrupt`.
