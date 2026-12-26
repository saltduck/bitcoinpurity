// Distributed under the MIT software license, see the accompanying
// file COPYING or https://opensource.org/license/mit/.

#ifndef BITCOIN_TEST_UTIL_CUSTOM_TESTNET_H
#define BITCOIN_TEST_UTIL_CUSTOM_TESTNET_H

#include <kernel/chainparams.h>

// Exercise both fork schedules with the same synthetic history.
inline std::unique_ptr<const CChainParams> CustomTestParams(int activation)
{
    return CChainParams::CustomTestNet({
        .name = "example",
        .magic = {0xd6, 0xa3, 0xf1, 0x9c},
        .p2p_port = 28333,
        .rpc_port = 28332,
        .timestamp = "Bitcoin Purity testnet 1",
        .time = 1767225600,
        .nonce = 572480,
        .bits = 0x1e1fffff,
        .genesis_hash = uint256{"000007575d95051f42143e01a8c7987be2d2e0ada2254509bc00aa0bebe1eb2b"},
        .pow_limit = uint256{"00001fffff000000000000000000000000000000000000000000000000000000"},
        .activation_height = activation,
        .spacing = 600,
        .half_life = 86400,
        .halving_interval = 210000,
    });
}

#endif // BITCOIN_TEST_UTIL_CUSTOM_TESTNET_H
