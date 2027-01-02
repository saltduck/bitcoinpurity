// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <kernel/software_updates.h>

#include <common/args.h>
#include <kernel/official_packages.h>
#include <logging.h>
#include <pubkey.h>
#include <util/strencodings.h>

#include <univalue.h>

#include <algorithm>
#include <charconv>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

//! Reuse the official-packages signing key for release manifests.
constexpr const char* SOFTWARE_UPDATES_SIGNING_PUBKEY_HEX =
    "02f7b5f924d626f3b2378d9bcaf81c944800deb1172fb13a212428c05e4cc9509a";

struct ParsedSoftwareVersion {
    int major{0};
    int minor{0};
    int patch{0};
    int rc{-1};
    bool is_dev{false};
};

std::optional<CPubKey> EmbeddedSigningPubKey()
{
    const auto bytes = ParseHex(SOFTWARE_UPDATES_SIGNING_PUBKEY_HEX);
    if (bytes.size() != CPubKey::COMPRESSED_SIZE) {
        LogPrintf("Software updates: invalid embedded signing pubkey\n");
        return std::nullopt;
    }
    CPubKey pubkey(bytes);
    if (!pubkey.IsFullyValid()) {
        LogPrintf("Software updates: embedded signing pubkey is not valid\n");
        return std::nullopt;
    }
    return pubkey;
}

std::string ToLowerAscii(std::string_view input)
{
    return ToLower(input);
}



bool IsAllowedArtifactHost(std::string_view host)
{
    static constexpr std::string_view ALLOWED_HOSTS[] = {
        "downloads.bitcoinpurity.org",
        "github.com",
        "release-assets.githubusercontent.com",
    };
    const std::string lowered = ToLowerAscii(host);
    for (const auto allowed : ALLOWED_HOSTS) {
        if (lowered == allowed) return true;
    }
    return false;
}

bool ParseUnsignedComponent(std::string_view text, int& out)
{
    if (text.empty()) return false;
    int value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return false;
    }
    out = value;
    return true;
}

std::optional<ParsedSoftwareVersion> ParseSoftwareVersionString(std::string_view input)
{
    if (!input.empty() && input.front() == 'v') {
        input.remove_prefix(1);
    }

    ParsedSoftwareVersion parsed;
    const auto dev_pos = input.find("-dev");
    if (dev_pos != std::string_view::npos) {
        parsed.is_dev = true;
        input = input.substr(0, dev_pos);
    }

    // Release builds may append a git commit id, e.g. 1.0.0rc1-4143c14706e8.
    const auto dash = input.find('-');
    if (dash != std::string_view::npos && dash > 0) {
        const auto suffix = input.substr(dash + 1);
        const bool build_metadata = !suffix.empty() &&
            std::all_of(suffix.begin(), suffix.end(), [](char c) { return IsDigit(c) || (ToLower(c) >= 'a' && ToLower(c) <= 'z'); });
        if (build_metadata) {
            input = input.substr(0, dash);
        }
    }

    int rc_number = -1;
    const auto rc_pos = input.find("rc");
    if (rc_pos != std::string_view::npos) {
        size_t rc_start = rc_pos + 2;
        size_t rc_end = rc_start;
        while (rc_end < input.size() && IsDigit(input[rc_end])) {
            ++rc_end;
        }
        if (rc_end == rc_start || !ParseUnsignedComponent(input.substr(rc_start, rc_end - rc_start), rc_number) || rc_number < 1) {
            return std::nullopt;
        }
        input = input.substr(0, rc_pos);
        parsed.rc = rc_number;
    }

    const auto first_dot = input.find('.');
    if (first_dot == std::string_view::npos) return std::nullopt;
    const auto second_dot = input.find('.', first_dot + 1);
    if (second_dot == std::string_view::npos) return std::nullopt;
    if (input.find('.', second_dot + 1) != std::string_view::npos) return std::nullopt;

    if (!ParseUnsignedComponent(input.substr(0, first_dot), parsed.major)) return std::nullopt;
    if (!ParseUnsignedComponent(input.substr(first_dot + 1, second_dot - first_dot - 1), parsed.minor)) return std::nullopt;
    if (!ParseUnsignedComponent(input.substr(second_dot + 1), parsed.patch)) return std::nullopt;
    return parsed;
}

int CompareParsedVersions(const ParsedSoftwareVersion& lhs, const ParsedSoftwareVersion& rhs)
{
    if (lhs.major != rhs.major) return lhs.major < rhs.major ? -1 : 1;
    if (lhs.minor != rhs.minor) return lhs.minor < rhs.minor ? -1 : 1;
    if (lhs.patch != rhs.patch) return lhs.patch < rhs.patch ? -1 : 1;

    const int lhs_rc = lhs.rc < 0 ? std::numeric_limits<int>::max() : lhs.rc;
    const int rhs_rc = rhs.rc < 0 ? std::numeric_limits<int>::max() : rhs.rc;
    if (lhs_rc != rhs_rc) return lhs_rc < rhs_rc ? -1 : 1;
    return 0;
}

std::optional<SoftwareUpdateUrgency> ParseUrgency(std::string_view urgency)
{
    const std::string lowered = ToLowerAscii(urgency);
    if (lowered == "optional") return SoftwareUpdateUrgency::OPTIONAL_UPDATE;
    if (lowered == "recommended") return SoftwareUpdateUrgency::RECOMMENDED;
    if (lowered == "required") return SoftwareUpdateUrgency::REQUIRED;
    return std::nullopt;
}

std::optional<SoftwareReleaseArtifact> ParseArtifact(const UniValue& value, SoftwareUpdateTrustPolicy trust_policy)
{
    if (!value.isObject()) return std::nullopt;

    const std::string platform = value.find_value("platform").isStr() ? value.find_value("platform").get_str() : "";
    const std::string download_uri = value.find_value("download_uri").isStr() ? value.find_value("download_uri").get_str() : "";
    const std::string archive_sha256_hex = value.find_value("archive_sha256").isStr()
        ? value.find_value("archive_sha256").get_str()
        : "";
    const int64_t archive_size_bytes = value.find_value("archive_size_bytes").isNum()
        ? value.find_value("archive_size_bytes").getInt<int64_t>()
        : 0;

    if (platform.empty() || download_uri.empty() || archive_sha256_hex.empty() || archive_size_bytes <= 0) {
        return std::nullopt;
    }
    if (!IsSoftwareUpdateDownloadUriAllowed(download_uri, trust_policy)) {
        LogPrintf("Software updates: rejected artifact download URI %s\n", download_uri);
        return std::nullopt;
    }

    const auto hash = ParseStandardSha256Hex(archive_sha256_hex);
    if (!hash) {
        LogPrintf("Software updates: invalid archive_sha256 for platform %s\n", platform);
        return std::nullopt;
    }

    SoftwareReleaseArtifact artifact;
    artifact.platform = platform;
    artifact.download_uri = download_uri;
    artifact.archive_sha256 = *hash;
    artifact.archive_size_bytes = static_cast<uint64_t>(archive_size_bytes);
    return artifact;
}

bool VerifyManifestSignature(const std::string& json_contents, SoftwareUpdateTrustPolicy trust_policy)
{
    if (trust_policy == SoftwareUpdateTrustPolicy::LOCAL) return true;

    const auto signing_pubkey = EmbeddedSigningPubKey();
    if (!signing_pubkey) return false;
    return VerifyOfficialPackagesManifestSignature(json_contents, *signing_pubkey);
}

} // namespace

std::string GetDefaultSoftwareUpdatesManifestUrl()
{
    return "https://downloads.bitcoinpurity.org/releases.json";
}

std::optional<std::string> GetSoftwareUpdatesManifestUrl(const ArgsManager& args)
{
    if (args.IsArgSet("-updatesmanifest")) {
        return args.GetArg("-updatesmanifest", "");
    }
    return GetDefaultSoftwareUpdatesManifestUrl();
}

std::string DetectCurrentSoftwarePlatform()
{
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
    return "windows-x86_64";
#elif defined(__APPLE__) && defined(__x86_64__)
    return "macos-x86_64";
#elif defined(__APPLE__) && defined(__aarch64__)
    return "macos-arm64";
#elif defined(__linux__) && defined(__aarch64__) && defined(__LP64__)
    return "linux-arm64";
#elif defined(__linux__) && defined(__x86_64__) && defined(__LP64__)
    return "linux-x86_64";
#else
    return {};
#endif
}

std::optional<int> CompareSoftwareVersions(std::string_view lhs, std::string_view rhs)
{
    const auto parsed_lhs = ParseSoftwareVersionString(lhs);
    const auto parsed_rhs = ParseSoftwareVersionString(rhs);
    if (!parsed_lhs || !parsed_rhs) return std::nullopt;
    return CompareParsedVersions(*parsed_lhs, *parsed_rhs);
}

bool IsNewerSoftwareVersion(std::string_view remote, std::string_view local)
{
    const auto comparison = CompareSoftwareVersions(remote, local);
    return comparison && *comparison > 0;
}

bool ShouldSkipAutomaticSoftwareUpdatePrompt(std::string_view local_version)
{
    const auto parsed = ParseSoftwareVersionString(local_version);
    return parsed && parsed->is_dev;
}

std::optional<SoftwareReleaseInfo> ParseSoftwareReleaseManifest(
    const std::string& json_contents,
    const std::string& source_label,
    SoftwareUpdateTrustPolicy trust_policy)
{
    UniValue json;
    if (!json.read(json_contents) || !json.isObject() || JsonHasDuplicateKeys(json)) {
        LogPrintf("Software updates: failed to parse JSON from %s\n", source_label);
        return std::nullopt;
    }

    if (!VerifyManifestSignature(json_contents, trust_policy)) {
        LogPrintf("Software updates: manifest signature verification failed for %s\n", source_label);
        return std::nullopt;
    }

    if (!json.exists("schema") || !json.find_value("schema").isNum() || json.find_value("schema").getInt<int>() != 1) {
        LogPrintf("Software updates: unsupported schema in %s\n", source_label);
        return std::nullopt;
    }

    const UniValue latest = json.find_value("latest");
    if (!latest.isObject()) {
        LogPrintf("Software updates: missing latest object in %s\n", source_label);
        return std::nullopt;
    }

    SoftwareReleaseInfo release;
    release.version = latest.find_value("version").isStr() ? latest.find_value("version").get_str() : "";
    release.released_at = latest.find_value("released_at").isStr() ? latest.find_value("released_at").get_str() : "";
    release.release_notes_url = latest.find_value("release_notes_url").isStr()
        ? latest.find_value("release_notes_url").get_str()
        : "";

    const std::string urgency = latest.find_value("urgency").isStr() ? latest.find_value("urgency").get_str() : "optional";
    const auto parsed_urgency = ParseUrgency(urgency);
    if (!parsed_urgency || release.version.empty() || release.release_notes_url.empty()) {
        LogPrintf("Software updates: invalid latest metadata in %s\n", source_label);
        return std::nullopt;
    }
    release.urgency = *parsed_urgency;

    const UniValue& artifacts = latest.find_value("artifacts");
    if (!artifacts.isArray()) {
        LogPrintf("Software updates: missing artifacts array in %s\n", source_label);
        return std::nullopt;
    }

    for (size_t i = 0; i < artifacts.size(); ++i) {
        if (const auto artifact = ParseArtifact(artifacts[i], trust_policy)) {
            release.artifacts.push_back(*artifact);
        }
    }

    if (release.artifacts.empty()) {
        LogPrintf("Software updates: no valid artifacts in %s\n", source_label);
        return std::nullopt;
    }

    return release;
}

std::optional<SoftwareReleaseArtifact> FindSoftwareReleaseArtifact(
    const SoftwareReleaseInfo& release, std::string_view platform)
{
    for (const auto& artifact : release.artifacts) {
        if (artifact.platform == platform) return artifact;
    }
    return std::nullopt;
}

bool IsSoftwareUpdateDownloadUriAllowed(const std::string& uri, SoftwareUpdateTrustPolicy trust_policy)
{
    if (trust_policy == SoftwareUpdateTrustPolicy::LOCAL) {
        return uri.starts_with("https://") || uri.starts_with("http://");
    }

    constexpr std::string_view prefix{"https://"};
    const std::string_view url{uri};
    if (!url.starts_with(prefix)) return false;
    const auto rest = url.substr(prefix.size());
    const auto slash = rest.find('/');
    if (slash == std::string_view::npos) return false;
    const auto host = rest.substr(0, slash);
    // No userinfo, ports, escapes, whitespace or browser path normalization.
    if (!IsAllowedArtifactHost(host) || url.find_first_of("\\\r\n\t ") != std::string_view::npos) return false;
    const auto path_end = rest.find_first_of("?#", slash);
    const auto path = rest.substr(slash, path_end == std::string_view::npos ? path_end : path_end - slash);
    if (path.find('%') != std::string_view::npos) return false;
    size_t start = 0;
    while (start < path.size()) {
        const auto end = path.find('/', start);
        const auto component = path.substr(start, end == std::string_view::npos ? end : end - start);
        if (component == "." || component == "..") return false;
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    if (ToLowerAscii(host) == "github.com") {
        return path.starts_with("/saltduck/bitcoinpurity/releases/download/") &&
               path.size() > std::string_view{"/saltduck/bitcoinpurity/releases/download/"}.size();
    }
    return true;
}
