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
| `-pqstoragecrashpoint=<n>` | Test only: exit at step n (1 to 9, and 11) of an operation; 10 makes `invalidateblock` flush completely after the first block it disconnects |
| `-pqstoragecrashfile=<n>` | Test only: apply the exit only while block file n is worked on |

Refused at startup:

- the mode on another chain than regtest, an unknown mode, a retention depth
  below 291;
- the mode together with `-prune` or `-txindex`;
- with files of the mode in `blocks/pqv1`, whatever the mode: `-txindex`,
  `-prune`, `-reindex` and `-reindex=auto`. The quarantine directory inside
  `pqv1` does not count as such a file;
- `-reindex-chainstate` when bodies were deleted.

When loading the databases fails and such files exist, the node stops with
the error instead of offering or starting a rebuild.

### RPC

| RPC | Result |
|---|---|
| `getpqstorageinfo` | `mode`, `keep`, `split_blocks`, `pruned_blocks`, `copied_blocks`, `split_bytes`, `released_bytes`, `earliest_complete_height`, `corrupt` (block hashes), `refill` (height and hash of blocks a chain switch waits for) |
| `processpqstorage` | Flushes and runs a pass now. `converted_blocks`, `pruned_blocks`. Error when the mode is off |
| `getpqblockview "blockhash"` | `version`, `hash`, `height`, `state`: `full` (complete, in the original or a copied file), `split`, `pruned`, or `missing` (the node has no data of the block). `corrupt: true` when the stored records failed a check or lack a file. For a split or pruned block also `integrity`, `original_size`, `kept_size` and per transaction `txid`, `wtxid` (the original one) and `moved`: `vin`, `witness_index`, `kind`, `offset`, `size`, `witness_script`. No hex that could be broadcast |
| `exportpqstorage` | With the mode off: rebuilds original block files. `exported_files`, `incomplete_files` (those with deleted bodies or an unreadable block) |

### Behaviour of existing interfaces

| Interface | Behaviour |
|---|---|
| `getblock` | For a block with deleted bodies: error "Block not available (post-quantum witness data deleted)" |
| REST block | For such a block: HTTP 404 "<block hash> not available (post-quantum witness data deleted)" |
| `getrawtransaction` with a block hash | For such a block: error "Block not available" |
| `getblockheader`, UTXO queries | Unchanged |
| `getblocklocations`, `getblockfileinfo` | Error for a block that is not in a block file any more, and for a block file that was replaced |
| `getblockchaininfo` `size_on_disk` | Counts the files in `blocks/pqv1` in place of the removed block files |
| `verifychain`, `-checkblocks` | Stop at a block with deleted bodies or with unreadable records, as at a pruned block |
| `invalidateblock` at or below a block with deleted bodies or damaged records | Error "blocks to disconnect have deleted or damaged post-quantum witness data; restore them from an archive source first"; nothing is disconnected. When a file merely cannot be opened: "a file of post-quantum witness storage could not be read; nothing was disconnected, try again" |
| `reconsiderblock`, and any switch to another chain | Converted blocks to disconnect or connect are read first. With one unreadable the node follows the best chain it can read and lists the block under `refill` |
| `submitblock`, `getblockfrompeer` | For a block with deleted bodies or one listed as corrupt: stored again if it is the block of that hash, witness commitment included. `getblockfrompeer` accepts a corrupt block although the index says its data is there. `submitblock` answers `duplicate`; the result shows in `getpqblockview`. A block that is not the original is rejected like any mutated block; a failure to write is logged and changes nothing |
| Announced services | `NODE_NETWORK_LIMITED` without `NODE_NETWORK`: from startup in prune mode, whenever a block has deleted bodies, and when a block is known to be unreadable at startup |
| Peer requests | A split or copied block is served exactly as before. A block with deleted bodies or a corrupt one is not served and the peer is disconnected, as for any block a node cannot provide. `getblocks` is answered as by a pruned node |

A restored block is not deleted again; the body file of its block file stays
with it.
