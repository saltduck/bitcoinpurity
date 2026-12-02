// Copyright (c) 2020-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <wallet/dump.h>

#include <common/args.h>
#include <streams.h>
#include <util/fs.h>
#include <util/fs_helpers.h>
#include <util/translation.h>
#include <wallet/wallet.h>
#include <wallet/walletdb.h>

#include <algorithm>
#include <cerrno>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace wallet {
static const std::string DUMP_MAGIC = "BITCOIN_CORE_WALLET_DUMP";
uint32_t DUMP_VERSION = 1;

bool DumpWallet(WalletDatabase& db, bilingual_str& error, const std::string& dump_filename)
{
    fs::path path = fs::PathFromString(dump_filename);
    path = fs::absolute(path);
    AutoFile dump_file{fsbridge::fopen(path, "wbx")};
    if (dump_file.IsNull() && errno == EEXIST) {
        error = strprintf(_("File %s already exists. If you are sure this is what you want, move it out of the way first."), fs::PathToString(path));
        return false;
    }
    if (dump_file.IsNull()) {
        error = strprintf(_("Unable to open %s for writing"), fs::PathToString(path));
        return false;
    }

    HashWriter hasher{};

    std::unique_ptr<DatabaseBatch> batch = db.MakeBatch();

    struct DumpWalletError {
        bilingual_str message;
    };
    auto throw_error = [](bilingual_str message) {
        throw DumpWalletError{std::move(message)};
    };
    auto throw_write_error = [&] {
        throw_error(strprintf(_("Unable to write complete dump file %s."), fs::PathToString(path)));
    };
    auto write = [&](const std::string& line) {
        try {
            dump_file.write(MakeByteSpan(line));
        } catch (const std::ios_base::failure&) {
            throw_write_error();
        }
    };
    auto write_record = [&](const std::string& line) {
        write(line);
        hasher << Span{line};
    };

    try {
        std::unique_ptr<DatabaseCursor> cursor = batch->GetNewCursor();
        if (!cursor) {
            throw_error(_("Error: Couldn't create cursor into database"));
        }

        // Write out a magic string with version
        std::string line = strprintf("%s,%u\n", DUMP_MAGIC, DUMP_VERSION);
        write_record(line);

        // Write out the file format
        std::string format = db.Format();
        // BDB files that are opened using BerkeleyRODatabase have it's format as "bdb_ro"
        // We want to override that format back to "bdb"
        if (format == "bdb_ro") {
            format = "bdb";
        }
        line = strprintf("%s,%s\n", "format", format);
        write_record(line);

        // Read the records
        while (true) {
            DataStream ss_key{};
            DataStream ss_value{};
            DatabaseCursor::Status status = cursor->Next(ss_key, ss_value);
            if (status == DatabaseCursor::Status::DONE) {
                break;
            } else if (status == DatabaseCursor::Status::FAIL) {
                throw_error(_("Error reading next record from wallet database"));
            }
            std::string key_str = HexStr(ss_key);
            std::string value_str = HexStr(ss_value);
            line = strprintf("%s,%s\n", key_str, value_str);
            write_record(line);
        }

        // Write the hash
        line = strprintf("checksum,%s\n", HexStr(hasher.GetHash()));
        write(line);
        if (!dump_file.Commit()) throw_write_error();
        if (dump_file.fclose() != 0) throw_write_error();
        DirectoryCommit(path.parent_path());
    } catch (const DumpWalletError& e) {
        error = e.message;
        // Remove the dumpfile on failure
        (void)dump_file.fclose();
        fs::remove(path);
        return false;
    }

    return true;
}

// The standard wallet deleter function blocks on the validation interface
// queue, which doesn't exist for the bitcoin-wallet. Define our own
// deleter here.
static void WalletToolReleaseWallet(CWallet* wallet)
{
    wallet->WalletLogPrintf("Releasing wallet\n");
    wallet->Close();
    delete wallet;
}

bool RestoreDumpRecords(std::istream& dump_file, DatabaseBatch& batch, HashWriter& hasher, bilingual_str& error)
{
    if (!batch.TxnBegin()) {
        error = _("Could not begin wallet restoration transaction");
        return false;
    }
    bool ret{true};
    uint256 checksum;
    // Read the records from the dump file and write them to the database
    size_t record_number{2};
    while (dump_file.good()) {
        ++record_number;
        std::string key;
        std::getline(dump_file, key, ',');
        std::string value;
        std::getline(dump_file, value, '\n');

        if (key == "checksum") {
            std::vector<unsigned char> parsed_checksum = ParseHex(value);
            if (parsed_checksum.size() != checksum.size()) {
                error = Untranslated("Error: Checksum is not the correct size");
                ret = false;
                break;
            }
            std::copy(parsed_checksum.begin(), parsed_checksum.end(), checksum.begin());
            break;
        }

        std::string line = strprintf("%s,%s\n", key, value);
        hasher << Span{line};

        if (key.empty() || value.empty()) {
            continue;
        }

        if (!IsHex(key)) {
            error = strprintf(_("Error: Invalid hexadecimal key in dump record %u"), record_number);
            ret = false;
            break;
        }
        if (!IsHex(value)) {
            error = strprintf(_("Error: Invalid hexadecimal value in dump record %u"), record_number);
            ret = false;
            break;
        }

        std::vector<unsigned char> k = ParseHex(key);
        std::vector<unsigned char> v = ParseHex(value);
        if (!batch.Write(Span{k}, Span{v})) {
            error = strprintf(_("Error: Unable to write record to new wallet"));
            ret = false;
            break;
        }
    }

    if (ret) {
        uint256 comp_checksum = hasher.GetHash();
        if (checksum.IsNull()) {
            error = _("Error: Missing checksum");
            ret = false;
        } else if (checksum != comp_checksum) {
            error = _("Error: Dumpfile checksum does not match.");
            ret = false;
        }
    }

    if (ret && batch.TxnCommit()) return true;
    if (ret) error = _("Could not commit wallet restoration transaction");
    batch.TxnAbort();
    return false;
}

bool CreateFromDump(const ArgsManager& args, const std::string& name, const fs::path& wallet_path, bilingual_str& error, std::vector<bilingual_str>& warnings)
{
    // Get the dumpfile
    std::string dump_filename = args.GetArg("-dumpfile", "");
    if (dump_filename.empty()) {
        error = _("No dump file provided. To use createfromdump, -dumpfile=<filename> must be provided.");
        return false;
    }

    fs::path dump_path = fs::PathFromString(dump_filename);
    dump_path = fs::absolute(dump_path);
    if (!fs::exists(dump_path)) {
        error = strprintf(_("Dump file %s does not exist."), fs::PathToString(dump_path));
        return false;
    }
    std::ifstream dump_file{dump_path};

    // Compute the checksum
    HashWriter hasher{};

    // Check the magic and version
    std::string magic_key;
    std::getline(dump_file, magic_key, ',');
    std::string version_value;
    std::getline(dump_file, version_value, '\n');
    if (magic_key != DUMP_MAGIC) {
        error = strprintf(_("Error: Invalid dumpfile identifier, expected %s."), DUMP_MAGIC);
        dump_file.close();
        return false;
    }
    // Check the version number (value of first record)
    uint32_t ver;
    if (!ParseUInt32(version_value, &ver)) {
        error = _("Error: Invalid dumpfile version number");
        dump_file.close();
        return false;
    }
    if (ver != DUMP_VERSION) {
        error = strprintf(_("Error: Dumpfile version is not supported. This version of bitcoin-wallet only supports version 1 dumpfiles. Got dumpfile with version %u"), ver);
        dump_file.close();
        return false;
    }
    std::string magic_hasher_line = strprintf("%s,%s\n", magic_key, version_value);
    hasher << Span{magic_hasher_line};

    // Get the stored file format
    std::string format_key;
    std::getline(dump_file, format_key, ',');
    std::string format_value;
    std::getline(dump_file, format_value, '\n');
    if (format_key != "format") {
        error = _("Error: Invalid dumpfile format record");
        dump_file.close();
        return false;
    }
    // Get the data file format with format_value as the default
    std::string file_format = args.GetArg("-format", format_value);
    if (file_format.empty()) {
        error = _("No wallet file format provided. To use createfromdump, -format=<format> must be provided.");
        return false;
    }
    if (file_format.starts_with("bdb") || format_value.starts_with("bdb")) {
        warnings.push_back(_("Warning: BDB-backed wallets have a wallet id that is not currently restored."));
    }
    DatabaseFormat data_format;
    if (file_format == "bdb") {
        data_format = DatabaseFormat::BERKELEY;
    } else if (file_format == "sqlite") {
        data_format = DatabaseFormat::SQLITE;
    } else if (file_format == "bdb_swap") {
        data_format = DatabaseFormat::BERKELEY_SWAP;
    } else {
        error = _("Unknown wallet file format. Please provide one of \"bdb\" or \"sqlite\".");
        return false;
    }
    if (file_format != format_value) {
        warnings.push_back(strprintf(_("Warning: Using command line wallet format \"%s\" instead of the dumpfile format."), file_format));
    }
    std::string format_hasher_line = strprintf("%s,%s\n", format_key, format_value);
    hasher << Span{format_hasher_line};

    DatabaseOptions options;
    DatabaseStatus status;
    ReadDatabaseArgs(args, options);
    options.require_create = true;
    options.require_format = data_format;
    std::unique_ptr<WalletDatabase> database = MakeDatabase(wallet_path, options, status, error);
    if (!database) return false;

    // dummy chain interface
    bool ret = true;
    std::shared_ptr<CWallet> wallet(new CWallet(/*chain=*/nullptr, name, std::move(database)), WalletToolReleaseWallet);
    {
        LOCK(wallet->cs_wallet);
        DBErrors load_wallet_ret = wallet->LoadWallet();
        if (load_wallet_ret != DBErrors::LOAD_OK) {
            error = strprintf(_("Error creating %s"), name);
            return false;
        }

        // Get the database handle
        WalletDatabase& db = wallet->GetDatabase();
        std::unique_ptr<DatabaseBatch> batch = db.MakeBatch();
        ret = RestoreDumpRecords(dump_file, *batch, hasher, error);
        batch.reset();

        dump_file.close();
    }
    // On failure, gather the paths to remove
    std::vector<fs::path> paths_to_remove = wallet->GetDatabase().Files();
    if (!name.empty()) paths_to_remove.push_back(wallet_path);

    wallet.reset(); // The pointer deleter will close the wallet for us.

    // Remove the wallet dir if we have a failure
    if (!ret) {
        for (const auto& p : paths_to_remove) {
            fs::remove(p);
        }
    }

    return ret;
}
} // namespace wallet
