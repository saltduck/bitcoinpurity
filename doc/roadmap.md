# Bitcoin Purity roadmap

## Short-term (this tree)

See [purity-consensus.md](purity-consensus.md).

1. Rebrand the node as Bitcoin Purity (documentation and `CLIENT_NAME`).
2. Make BIP110/RDTS rules permanently active; remove the opt-out.
3. Switch difficulty adjustment to 24-hour ASERT (`aserti3-1d`), anchor
   enforcement-chain block 961632. Keep SHA256d.
4. Enable Bitcoin Cash Node-style deep-reorg parking (depth greater than 6,
   local policy via `-parkreorgdepth`, not consensus).
5. Specify automatic double-spend freeze; **do not implement it yet**.

No replay protection.

## Later (not scheduled, not implemented)

These items are product direction only. They have no activation height and
must not be treated as incomplete bugs in the current node.

1. SEAL-2 block header.
2. Remove Taproot. Segwit is kept.
3. 32 MB block size.

Work on those requires a new consensus document and an explicit decision to
implement.

## Post-quantum signatures (regtest prototype)

Specified in [purity-pqc-consensus.md](purity-pqc-consensus.md) and implemented
as a prototype that only regtest can activate. Mainnet, testnet and signet
have no activation height. Still open before any public activation: the final
ML-DSA parameter set, wallet support, an activation height, and whether and
when to retire ECDSA and Schnorr spending.
