// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_CRYPTO_MLDSA65_H
#define BITCOIN_CRYPTO_MLDSA65_H

#include <span.h>

#include <cstddef>
#include <vector>

/** ML-DSA-65 (FIPS 204) sizes in bytes. */
inline constexpr size_t MLDSA65_PUBKEY_SIZE{1952};
inline constexpr size_t MLDSA65_SECKEY_SIZE{4032};
inline constexpr size_t MLDSA65_SIGNATURE_SIZE{3309};
inline constexpr size_t MLDSA65_SEED_SIZE{32};

/** Verify a signature with the pure interface (FIPS 204 ML-DSA.Verify).
 *  Returns false for inputs of the wrong size. */
bool MLDSA65Verify(Span<const unsigned char> pubkey, Span<const unsigned char> message, Span<const unsigned char> signature, Span<const unsigned char> context = {});

/** Derive a key pair from a 32-byte seed (FIPS 204 ML-DSA.KeyGen_internal).
 *  For tests and benchmarks; the node does not hold ML-DSA keys. */
bool MLDSA65KeyGen(Span<const unsigned char> seed, std::vector<unsigned char>& pubkey, std::vector<unsigned char>& seckey);

/** Sign with the pure interface and all-zero randomness (the deterministic
 *  variant of FIPS 204 ML-DSA.Sign). For tests and benchmarks. */
bool MLDSA65Sign(Span<const unsigned char> seckey, Span<const unsigned char> message, std::vector<unsigned char>& signature, Span<const unsigned char> context = {});

#endif // BITCOIN_CRYPTO_MLDSA65_H
