// Copyright (c) 2020-2021 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_WALLET_DUMP_H
#define BITCOIN_WALLET_DUMP_H

#include <util/fs.h>

#include <iosfwd>
#include <string>
#include <vector>

struct bilingual_str;
class ArgsManager;
class HashWriter;

namespace wallet {
class WalletDatabase;
class DatabaseBatch;
bool RestoreDumpRecords(std::istream& input, DatabaseBatch& batch, HashWriter& hasher, bilingual_str& error);

bool DumpWallet(WalletDatabase& db, bilingual_str& error, const std::string& dump_filename);
bool CreateFromDump(const ArgsManager& args, const std::string& name, const fs::path& wallet_path, bilingual_str& error, std::vector<bilingual_str>& warnings);
} // namespace wallet

#endif // BITCOIN_WALLET_DUMP_H
