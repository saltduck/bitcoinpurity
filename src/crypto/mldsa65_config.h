/* Copyright (c) 2026 The Bitcoin Purity developers
 * Distributed under the MIT software license, see the accompanying
 * file COPYING or http://www.opensource.org/licenses/mit-license.php. */

#ifndef BITCOIN_CRYPTO_MLDSA65_CONFIG_H
#define BITCOIN_CRYPTO_MLDSA65_CONFIG_H

/* Configuration of the mldsa-native sources in src/mldsa-native, used both to
 * build them (cmake/mldsa.cmake) and to declare their API (mldsa65.cpp).
 * Native arithmetic and Keccak backends stay disabled, so every platform runs
 * the same portable C code. */

#define MLD_CONFIG_PARAMETER_SET 65
#define MLD_CONFIG_NAMESPACE_PREFIX purity_mldsa65

/* Only the deterministic interfaces: no random number generator is needed. */
#define MLD_CONFIG_NO_RANDOMIZED_API

/* The library is one compilation unit; keep its internals out of the symbol table. */
#define MLD_CONFIG_INTERNAL_API_QUALIFIER static

#endif /* BITCOIN_CRYPTO_MLDSA65_CONFIG_H */
