# Bitcoin Purity post-quantum witness storage: candidate specification

This document is a **candidate specification** of a local storage mode.
Nothing in it is implemented. It changes no transaction, block, peer-to-peer
message, UTXO set, block commitment or fee, and therefore not the set of valid
blocks. File names, directory names, option names and RPC names below are
proposals.

It specifies "storage scheme C" of the owner's draft "Bitcoin Purity PQC v4,
4.0-draft.1" (2026-12-23). Rules ST1 to ST15 are rules S1 to S15 of the draft,
renamed because the consensus rules already use S1 to S3. The consensus rules
are in [purity-pqc-consensus.md](purity-pqc-consensus.md) ("v3") and the
candidate [purity-pqc-v4-shared-authorization.md](purity-pqc-v4-shared-authorization.md)
("shared authorization").

## 1. Abstract

After a block has been fully validated and is buried deep enough, a node may
move the bodies of the ML-DSA-65 public keys and signatures that validation
verified out of the block file, and later delete them. Everything else of the
block stays byte for byte: headers, transactions without witness, scripts,
ordinary witness elements, length prefixes and hash type bytes. A node that
has deleted the bodies says so; it never serves a block with holes as if it
were complete.

Shared authorization and this storage mode are independent. Shared
authorization removes duplicate data when a transaction is made and so lowers
what is first relayed and validated. Storage pruning recovers disk space after
local validation and does not lower what is first downloaded. Neither is a
condition of the other, and their savings must not be added: 100 inputs of one
script keep 7,805 bytes of the transaction after pruning with shared
authorization and 8,498 bytes without it.

## 2. Notation

`H` is one SHA-256, `D` is double SHA-256. Integers are unsigned
little-endian. Hashes are raw digest bytes. R is the canonical network
serialization of a block after the local block file obfuscation is removed:
it starts with the 80-byte header and has no network magic, outer length or
checksum. `BHash = D(R[0:80])`. σ is a 3309-byte signature and pk a 1952-byte
public key; a signature element is σ followed by one hash type byte.

## 3. Modes and what is kept

**ST1. Modes.** The default keeps blocks as today. Three local modes are
proposed for regtest: `off` (original files), `split` (bodies stored apart,
block still complete) and `prune` (split, then bodies may be deleted).
Ordinary whole-block pruning is a separate feature and cannot be combined
with these modes in the first version.

**ST2. Kept and moved data.**

| Data | Handling |
|---|---|
| Block header, transactions without witness, marker and flag, witness counts and length prefixes | Kept, original bytes |
| Every witnessScript, ordinary witness element, branch selector, preimage and ECDSA data | Kept, whatever its length |
| The coinbase witness, its reserved value and the witness commitment output | Kept |
| A verified signature element | The first 3309 bytes are moved out; the hash type byte stays in place |
| A verified public key | The 1952 bytes are moved out |
| The `[S]` witness of a secondary input, unrecognized scripts, data whose use cannot be confirmed | Kept |
| For every affected transaction: its original wtxid, the field directory and check values | Kept permanently with the record |

**ST3. Three stages of identification.**

*Candidate scan.* From parsed transaction boundaries alone, without the UTXO
set and without running scripts: T1 matches a complete three-element witness
(this includes the primary input of a shared authorization group); T2 matches
the four elements of its ML-DSA branch exactly; T3 is parsed from the top of
the stack downward according to v3 section 13 (N ≤ 20, distinct hashes),
skipping empty elements, requiring a key and a signature under each `01`, and
exactly M signers. The scan never searches the raw byte stream for elements of
a certain length.

*Confirmation of use.* A record made by full validation confirms native
P2WSH, the script commitment, the activation state, the signatures that
actually verified and their original stack positions. An offline scan cannot
establish these. The first implementation accepts exact T1, the ML-DSA branch
of T2, and T3 only. Other v3 scripts stay valid and keep all their data.

*Permission to delete.* ST7 to ST11 must hold as well. Without a trusted
validation record, when script checks were skipped, when a position is
ambiguous or validation failed, nothing is deleted. Deletability MUST NOT be
derived from `BLOCK_VALID_SCRIPTS`, element sizes, a relay policy exemption, a
cache hit or assumevalid alone.

## 4. Record formats

**ST4. Files.** New blocks are received and written to `blkNNNNN.dat` as
today. When a file is sealed, a separate directory `blocks/pqv1/` receives
`blkNNNNN.dat` with `PQB1` records and `pqwNNNNN.dat` with `PQW1` records.
`revNNNNN.dat` keeps its own life cycle. The private formats are never handed
to code that scans original block files. One record describes one complete
block that has at least one movable body; a block with none stays in the
original format.

**ST5. `PQB1`, the kept record.** Fields in this order:

| Offset | Bytes | Content |
|---:|---:|---|
| 0 | 4 + 32 | ASCII `PQB1`, then BHash |
| 36 | 16 | Four u32: original length L, kept stream length K, number of moved bodies m, number of affected transactions z |
| 52 | 64 | H(R), then H(the moved bodies concatenated) |
| 116 | 17m | Per body: u32 transaction index, u32 input index, u32 witness stack index, u32 offset in R, u8 kind |
| 116 + 17m | 36z | Per affected transaction, ascending: u32 transaction index, 32-byte original wtxid |
| 116 + 17m + 36z | K | The bytes of R that are not moved, in order |
| end | 32 | H(all preceding bytes of the record) |

Kind 1 is a signature body, kind 2 a public key. The offset points at the
first content byte of the element, after its length prefix. Transaction index
0 is the coinbase, which is never affected. The directory is strictly
ascending by offset, without duplicates or overlaps.

**ST6. `PQW1`, the body record.** ASCII `PQW1`, BHash, u32 body length, the
bodies in directory order, then H(all preceding bytes of the record). Its
length is 72 + L − K. Both files are append-only; the index locates a record
by BHash and generation.

## 5. Deleting

**ST7. Checks on write, and space.** With p moved pairs: m = 2p,
L − K = 5261p, 0 < z ≤ p. A `PQB1` record is 148 + 34p + 36z + K bytes. After
deletion the net saving against R is 5227p − 148 − 36z bytes; while split, the
two records are 220 + 34p + 36z bytes larger than R. Neither figure includes
the index database, file system allocation, temporary double writes or undo
data.

Before parsing a record, check its length against the block size limit of its
height, integer overflow, bounds and kinds. Check every field position, the
pairing within each input, and the kept length prefixes and hash type bytes.
The reassembled block MUST equal R byte for byte. Check BHash, every txid and
wtxid, the transaction Merkle root and the BIP141 commitment. Check values
detect damage; they are no substitute for consensus validation.

**ST8. Sufficient conditions.** Only sealed files of the active chain are
processed. With tip height T, a block is eligible when h ≤ T − Rkeep. The
proposed default is Rkeep = 2016. Its hard lower bound is the largest of
`MIN_BLOCKS_TO_KEEP` (288), 291, the user setting and what the announced
services require. This is a storage parameter, not consensus finality.

- The block and the use of every moved body were actually validated, all
  asynchronous signature checks succeeded, and the chainstate, validation
  record and indexes are persisted. If any check was skipped, validate again
  or keep the original.
- No prune lock, active reader, rollback, reorganization, wallet rescan, index
  catching up or background snapshot validation needs the data. With several
  chainstates the strictest applies.
- Only a file in which every block qualifies is processed. Otherwise skip it,
  or copy the remaining original blocks byte for byte into an indexed complete
  file before releasing the old one.
- Reassembly succeeded, the kept records and the manifest are on disk, and
  there is enough temporary space. Tip, generation and reference counts are
  checked again under lock right before deletion. Any doubt aborts the round.

**ST9. Durable switch.** While the original is still present: write two
temporary files, sync, verify and reassemble; rename atomically and sync the
directory; publish the `SPLIT` generation in one durable database batch.
Release the original file only after old readers are gone. Persist `PRUNED`
and the change in service capability first, then remove the whole body file
and sync the directory. Never punch holes into an original block file.

## 6. Availability, reorganization and recovery

**ST10. States.**

| State | Complete block readable | Behaviour |
|---|---|---|
| `FULL` | Yes | The original block position is valid |
| `SPLIT` | Yes | Lock both records of one generation, reassemble and verify |
| `PRUNED` | No | Only the explicit partial read interface; a complete read reports missing data |
| `RESTORING` | No | Write and verify to temporary files; the old view stays until publication |
| `CORRUPT` | No | Stop serving the data, record the fault and recover; neither the peer nor the block is treated as invalid |

The manifest durably records mode, format version, generation, block hash,
file positions, validation state, available range and undo state. After a
restart the last committed and verifiable manifest counts. Files without a
committed manifest are quarantined. A body file left behind in state `PRUNED`
is not treated as available. A missing file in state `SPLIT` is a fault.

**ST11. Block index.** `BLOCK_HAVE_DATA` means a complete block at the
original position, and the code assumes `BLOCK_HAVE_UNDO` implies
`BLOCK_HAVE_DATA`. A dedicated database version has to distinguish the
original block position, recoverability of the complete block, partial
records and availability of undo data; serialization, loading, candidate
chain selection, consistency checks and re-download have to be reviewed.
Clearing one bit and reusing the old index is not allowed. An older binary
MUST refuse to open the new database.

**ST12. Deep reorganization and refill.**

1. Before switching chains, check that every complete block and undo record
   needed to disconnect, and every block needed to connect, is present and
   locked. If not, stop before changing the chainstate and report height, hash
   and what is missing. Missing data is never treated as invalid.
2. Fetch original blocks by hash from a complete archive source. No new
   peer-to-peer message is needed. Check header chain membership, the
   transaction tree, the witness commitment, the original wtxids, the field
   positions and the local manifest.
3. Reconnecting needs the correct historical UTXO set and the rules of that
   height. Without undo data, rebuild from complete history before an
   available checkpoint, or synchronize again. A partial record never replaces
   a complete block.

A kept record cannot be replayed on its own. A stored wtxid does not restore a
signature and does not prove that the kept scripts belong to it. Complete
history needs an archive source.

## 7. Services and operation

**ST13. Peer-to-peer and complete reads.** `FULL` and `SPLIT` blocks are
served as verified original bytes. A `PRUNED` block MUST NOT be returned by
`ReadBlock`, `ReadRawBlock`, `getblock` or a raw transaction interface as a
serialization with holes, empty stacks, zero signatures or a made-up stripped
transaction.

- A node that cannot serve complete history MUST NOT announce `NODE_NETWORK`.
  It announces `NODE_NETWORK_LIMITED` only while it can serve the most recent
  288 complete blocks and the implementation's buffer, as BIP159 requires.
- Requests outside the announced window follow the existing limited-node
  behaviour. Compact blocks, `blocktxn` and witnesses are never built from
  missing data.
- Initial block download, independent validation of full history and
  rebuilding a node need a complete source. A pruned node is not an archive.

**ST14. Queries.**

| Service | First version |
|---|---|
| `getblockheader`, UTXO queries | Unchanged |
| `getblock`, `getrawtransaction` | Report that data is unavailable, not that it does not exist |
| Optional `getpqblockview` | Versioned on its own. Returns txid, stored wtxid, scripts, missing ranges, original size and integrity state; no broadcastable hex |
| `txindex`, address index, wallet rescan | Incompatible combinations are disabled or out-of-range requests refused until adapted. The stored transaction offset of `txindex` cannot locate a split record |
| Electrum servers, explorer backends | Keep using a complete archive node |

**ST15. Operation.** The modes exclude `-prune` and an unadapted `-txindex`.
With gaps in history, `-reindex-chainstate` and `-reindex` in place are
refused. There is a defined path to restore or to synchronize again; turning
the option off does not restore history. Monitoring covers the earliest
contiguous complete height, missing blocks, split and released bytes, the
refill queue, faults and reachability of an archive.

## 8. Implementation notes

Read from the source at commit `67dae29`; none of this is implemented.

- No persistent record of which witness elements a validation verified exists
  today. ST3 needs one, written when a block is connected with script checks.
- Script checks are skipped below the assumevalid block
  (`fScriptChecks`, `src/validation.cpp`). Such blocks are not eligible under
  ST3 and ST8 unless they are validated again.
- The consistency check asserts that `BLOCK_HAVE_UNDO` implies
  `BLOCK_HAVE_DATA` (`ChainstateManager::CheckBlockIndex`).
- `MIN_BLOCKS_TO_KEEP` is 288. A limited node serves blocks up to depth 290,
  which is 291 blocks (`NODE_NETWORK_LIMITED_MIN_BLOCKS + 2`,
  `src/net_processing.cpp`).
- `CDiskTxPos::nTxOffset` is an offset into the original block serialization.
- Block files are obfuscated with the key in `xor.dat`; R is the block after
  that is removed.

## 9. Test plan

| Test | Content | Expected |
|---|---|---|
| B01 | T1, both branches of T2, T3, an unrecognized script, a script as long as an oversized element | Only confirmed signature and key bodies are moved |
| B02 | Caches, assumevalid, assumeutxo, script checks not finished | Everything is kept without sufficient evidence |
| B03 | Original records, records across files, mixed files, directory out of bounds, truncation, exchanged bodies | Good records reassemble exactly; bad ones are rejected or quarantined |
| B04 | Abort at every sync, rename, batch commit and removal | After restart the old or the complete new generation is readable; availability is never overstated |
| B05 | Rollback beyond the complete window, missing undo data, archive offline | No partial chain switch; missing data is not recorded as invalid |
| B06 | Peer-to-peer, RPC, indexes, wallet recovery, service bits, export before downgrade | No made-up complete response; announced services match reality |

Read-only scanning and split with reassembly come first, then a reversible
deletion experiment on regtest.

## 10. Status of the statements in this document

- **Checked by arithmetic:** the length and saving formulas of ST7 and the
  record sizes of the draft's disk vector (968, 10,594 and 10,270 bytes for
  its 11,238-byte block).
- **Confirmed in the source code:** the items of section 8.
- **Confirmed by an executable model** of ST5 to ST7 (see
  TASK-20261223-0928-02): blocks with a shared authorization transaction and
  with ordinary T1 spends split and reassemble to the original bytes; the
  record lengths, the net saving and the split overhead equal the formulas;
  scripts stay in the kept record; damaged, truncated, exchanged and reordered
  records are rejected; a kept record alone is not readable as a block.
- **Reasoned, not tested:** ST8 to ST15, which concern the node's files,
  index, crash behaviour, reorganization and services; identification of T2
  and T3.
- **Not reproduced:** the exact bytes of the draft's disk vector, whose vector
  file was not available. The model's block differs from it by the 8 bytes of
  its coinbase.

## 11. Open questions

1. What this mode offers over existing `-prune`: it keeps the transactions
   and scripts of old blocks at the cost of a new block index version, a state
   machine and changed service announcements. Whether that is worth the
   change has not been assessed against real script repetition and archive
   coverage.
2. The form and location of the validation record of ST3.
3. Whether blocks below the assumevalid block are validated again or kept
   whole.
4. Adapting `txindex`, wallet rescan and the block filter indexes.
5. How many archive nodes the network needs before deletion is enabled
   outside regtest.
