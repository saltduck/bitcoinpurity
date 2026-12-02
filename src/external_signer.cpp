// Copyright (c) 2018-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <external_signer.h>

#include <chainparams.h>
#include <common/run_command.h>
#include <core_io.h>
#include <primitives/transaction.h>
#include <psbt.h>
#include <util/result.h>
#include <util/strencodings.h>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

ExternalSigner::ExternalSigner(const std::string& command, const std::string chain, const std::string& fingerprint, const std::string name): m_command(command), m_chain(chain), m_fingerprint(fingerprint), m_name(name) {}

std::string ExternalSigner::NetworkArg() const
{
    return " --chain " + m_chain;
}

bool ExternalSigner::Enumerate(const std::string& command, std::vector<ExternalSigner>& signers, const std::string chain)
{
    // Call <command> enumerate
    const UniValue result = RunCommandParseJSON(command + " enumerate");
    if (!result.isArray()) {
        throw std::runtime_error(strprintf("'%s' received invalid response, expected array of signers", command));
    }
    for (const UniValue& signer : result.getValues()) {
        // Check for error
        const UniValue& error = signer.find_value("error");
        if (!error.isNull()) {
            if (!error.isStr()) {
                throw std::runtime_error(strprintf("'%s' error", command));
            }
            throw std::runtime_error(strprintf("'%s' error: %s", command, error.getValStr()));
        }
        // Check if fingerprint is present
        const UniValue& fingerprint = signer.find_value("fingerprint");
        if (fingerprint.isNull()) {
            throw std::runtime_error(strprintf("'%s' received invalid response, missing signer fingerprint", command));
        }
        const std::string& fingerprintStr{fingerprint.get_str()};
        if (fingerprintStr.size() != 8 || !IsHex(fingerprintStr)) {
            throw std::runtime_error(strprintf("'%s' received invalid fingerprint: must be exactly 8 hex characters", command));
        }
        // Skip duplicate signer
        bool duplicate = false;
        for (const ExternalSigner& signer : signers) {
            if (signer.m_fingerprint.compare(fingerprintStr) == 0) duplicate = true;
        }
        if (duplicate) break;
        std::string name;
        const UniValue& model_field = signer.find_value("model");
        if (model_field.isStr() && model_field.getValStr() != "") {
            name += model_field.getValStr();
        }
        signers.emplace_back(command, chain, fingerprintStr, name);
    }
    return true;
}

UniValue ExternalSigner::DisplayAddress(const std::string& descriptor) const
{
    return RunCommandParseJSON(m_command + " --fingerprint " + m_fingerprint + NetworkArg() + " displayaddress --desc " + descriptor);
}

UniValue ExternalSigner::GetDescriptors(const int account)
{
    return RunCommandParseJSON(m_command + " --fingerprint " + m_fingerprint + NetworkArg() + " getdescriptors --account " + strprintf("%d", account));
}

bool ExternalSigner::SignTransaction(PartiallySignedTransaction& psbtx, std::string& error)
{
    // Serialize the PSBT
    DataStream ssTx{};
    ssTx << psbtx;
    // parse ExternalSigner master fingerprint
    std::vector<unsigned char> parsed_m_fingerprint = ParseHex(m_fingerprint);
    // Check if signer fingerprint matches any input master key fingerprint
    auto matches_signer_fingerprint = [&](const PSBTInput& input) {
        for (const auto& entry : input.hd_keypaths) {
            if (std::ranges::equal(parsed_m_fingerprint, entry.second.fingerprint)) return true;
        }
        for (const auto& entry : input.m_tap_bip32_paths) {
            if (std::ranges::equal(parsed_m_fingerprint, entry.second.second.fingerprint)) return true;
        }
        return false;
    };

    if (!std::any_of(psbtx.inputs.begin(), psbtx.inputs.end(), matches_signer_fingerprint)) {
        error = "Signer fingerprint does not match any transaction input";
        return false;
    }

    const std::string command = m_command + " --stdin --fingerprint " + m_fingerprint + NetworkArg();
    const std::string stdinStr = "signtx " + EncodeBase64(ssTx.str());

    UniValue signer_result;
    try {
        signer_result = RunCommandParseJSON(command, stdinStr);
    } catch (const std::runtime_error&) {
        error = "Could not read the external signer response";
        return false;
    }

    if (signer_result.find_value("error").isStr()) {
        error = "External signer reported an error";
        return false;
    }

    if (!signer_result.find_value("psbt").isStr()) {
        error = "Unexpected result from signer";
        return false;
    }

    util::Result<PartiallySignedTransaction> signer_psbtx = DecodeBase64PSBT(signer_result.find_value("psbt").get_str());
    if (!signer_psbtx) {
        error = "External signer returned an invalid PSBT";
        return false;
    }

    // The signer must return the transaction it was asked to sign. Compare the
    // whole unsigned transaction: the unique ID of a version 2 PSBT ignores the
    // sequence numbers.
    const std::optional<CMutableTransaction> tx{psbtx.GetUnsignedTx()};
    const std::optional<CMutableTransaction> signer_tx{signer_psbtx->GetUnsignedTx()};
    if (!tx || !signer_tx || tx->GetHash() != signer_tx->GetHash()) {
        error = "Signer returned a different transaction";
        return false;
    }

    // Some signers (e.g. HWI with a Coldcard) return a version 0 PSBT when given
    // a version 2 one, but only PSBTs of the same version can be merged. Global
    // fields don't carry signatures, so only take over inputs and outputs then.
    bool merged{true};
    if (signer_psbtx->GetVersion() == psbtx.GetVersion()) {
        merged = psbtx.Merge(*signer_psbtx);
    } else {
        PartiallySignedTransaction converted{*signer_tx, psbtx.GetVersion()};
        for (size_t i{0}; i < converted.inputs.size(); ++i) {
            merged &= converted.inputs[i].Merge(signer_psbtx->inputs[i]);
        }
        for (size_t i{0}; i < converted.outputs.size(); ++i) {
            merged &= converted.outputs[i].Merge(signer_psbtx->outputs[i]);
        }
        merged = merged && psbtx.Merge(converted);
    }
    if (!merged) {
        error = "Signer returned a different transaction";
        return false;
    }

    return true;
}
