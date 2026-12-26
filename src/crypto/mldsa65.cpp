// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <crypto/mldsa65.h>

#define MLD_CONFIG_FILE "crypto/mldsa65_config.h"
#include <mldsa-native/mldsa/mldsa_native.h>

#include <cstdint>

static_assert(MLDSA65_PUBKEY_SIZE == MLDSA65_PUBLICKEYBYTES);
static_assert(MLDSA65_SECKEY_SIZE == MLDSA65_SECRETKEYBYTES);
static_assert(MLDSA65_SIGNATURE_SIZE == MLDSA65_BYTES);
static_assert(MLDSA65_SEED_SIZE == MLDSA_SEEDBYTES);

//! FIPS 204 limits the context string to 255 bytes.
static constexpr size_t MAX_CONTEXT_SIZE{255};

bool MLDSA65Verify(Span<const unsigned char> pubkey, Span<const unsigned char> message, Span<const unsigned char> signature, Span<const unsigned char> context)
{
    if (pubkey.size() != MLDSA65_PUBKEY_SIZE || signature.size() != MLDSA65_SIGNATURE_SIZE || context.size() > MAX_CONTEXT_SIZE) return false;
    return purity_mldsa65_verify(signature.data(), message.data(), message.size(), context.data(), context.size(), pubkey.data()) == 0;
}

bool MLDSA65KeyGen(Span<const unsigned char> seed, std::vector<unsigned char>& pubkey, std::vector<unsigned char>& seckey)
{
    if (seed.size() != MLDSA65_SEED_SIZE) return false;
    pubkey.resize(MLDSA65_PUBKEY_SIZE);
    seckey.resize(MLDSA65_SECKEY_SIZE);
    return purity_mldsa65_keypair_internal(pubkey.data(), seckey.data(), seed.data()) == 0;
}

bool MLDSA65Sign(Span<const unsigned char> seckey, Span<const unsigned char> message, std::vector<unsigned char>& signature, Span<const unsigned char> context)
{
    if (seckey.size() != MLDSA65_SECKEY_SIZE || context.size() > MAX_CONTEXT_SIZE) return false;
    uint8_t prefix[MLD_DOMAIN_SEPARATION_MAX_BYTES];
    const size_t prefix_size{purity_mldsa65_prepare_domain_separation_prefix(prefix, nullptr, 0, context.data(), context.size(), MLD_PREHASH_NONE)};
    if (prefix_size == 0) return false;
    const uint8_t rnd[MLDSA_RNDBYTES]{};
    signature.resize(MLDSA65_SIGNATURE_SIZE);
    return purity_mldsa65_signature_internal(signature.data(), message.data(), message.size(), prefix, prefix_size, rnd, seckey.data(), 0) == 0;
}
