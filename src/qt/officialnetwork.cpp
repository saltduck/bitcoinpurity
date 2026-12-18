// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or https://opensource.org/license/mit/.

#include <qt/officialnetwork.h>

#include <chainparams.h>
#include <common/args.h>
#include <init.h>
#include <kernel/official_packages.h>
#include <random.h>
#include <univalue.h>
#include <util/strencodings.h>

#include <QBuffer>
#include <QEventLoop>
#include <QHostAddress>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QTimer>

#include <algorithm>
#include <array>
#include <memory>

#ifdef Q_OS_MACOS
static_assert(QT_CONFIG(ssl), "The macOS GUI requires Qt HTTPS support for official downloads");
#endif

bool ReadWizardNetworkSettings(ArgsManager& args, QString& error)
{
    SetupServerArgs(args);
    gArgs.LockSettings([&](const common::Settings& current) {
        args.LockSettings([&](common::Settings& copy) { copy = current; });
    });
    std::string reason;
    try {
        if (!args.ReadConfigFiles(reason, true)) {
            error = QString::fromStdString(reason);
            return false;
        }
        const auto chain = args.GetChainType();
        if (chain != Params().GetChainType()) {
            error = QObject::tr("Select the configured network on the command line before downloading a package.");
            return false;
        }
        args.SelectConfigNetwork(ChainTypeToString(chain));
        if (!args.ReadSettingsFile()) {
            error = QObject::tr("Cannot read node network settings.");
            return false;
        }
        // The wizard runs before OptionsModel migrates legacy GUI proxy settings.
        const QSettings legacy;
        if (!args.IsArgSet("-proxy") && legacy.value("fUseProxy", false).toBool()) {
            args.ForceSetArg("-proxy", legacy.value("addrProxy", "127.0.0.1:9050").toString().toStdString());
        }
    } catch (const std::exception&) {
        error = QObject::tr("Invalid node network configuration.");
        return false;
    }
    return true;
}

bool ConfigureOfficialNetwork(QNetworkAccessManager& manager, const ArgsManager& args) try
{
    if (!args.GetBoolArg("-networkactive", true)) return false;
    bool ipv4{false}, ipv6{false};
    const auto networks = args.GetArgs("-onlynet");
    for (const auto& network : networks) {
        ipv4 |= ToLower(network) == "ipv4";
        ipv6 |= ToLower(network) == "ipv6";
    }
    if (networks.empty()) ipv4 = ipv6 = true;
    if (!ipv4 && !ipv6) return false;

    std::string v4, v6;
    for (const auto& arg : args.GetArgs("-proxy")) {
        const auto eq = arg.rfind('=');
        const auto net = eq == arg.npos ? "" : ToLower(arg.substr(eq + 1));
        if (eq != arg.npos && net.empty()) return false;
        const auto address = arg.substr(0, eq);
        const auto endpoint = address == "0" ? "" : address;
        if (net.empty() || net == "ipv4") v4 = endpoint;
        if (net.empty() || net == "ipv6") v6 = endpoint;
        if (!net.empty() && net != "ipv4" && net != "ipv6" && net != "onion" && net != "tor" && net != "cjdns") return false;
    }
    // A Qt request uses one proxy for both address families.
    if (!ipv4) v4.clear();
    if (!ipv6) v6.clear();
    if (!v4.empty() && !v6.empty() && v4 != v6) return false;
    const auto& endpoint = v4.empty() ? v6 : v4;
    if (endpoint.empty()) {
        manager.setProxy(QNetworkProxy::DefaultProxy);
        return true;
    }
    uint16_t port{9050};
    std::string host;
    if (!SplitHostPort(endpoint, port, host) || !port || QHostAddress(QString::fromStdString(host)).isNull()) return false;
    QNetworkProxy proxy(QNetworkProxy::Socks5Proxy, QString::fromStdString(host), port);
    if (args.GetBoolArg("-proxyrandomize", true)) {
        proxy.setUser(QString::fromStdString(GetRandHash().GetHex()));
        proxy.setPassword(QString::fromStdString(GetRandHash().GetHex()));
    }
    manager.setProxy(proxy);
    return true;
} catch (const std::runtime_error&) {
    return false;
}

bool CopyAvailable(QIODevice& input, QIODevice& output, uint64_t limit)
{
    const auto pos = output.pos();
    const auto available = input.bytesAvailable();
    if (pos < 0 || available < 0 || uint64_t(pos) > limit || uint64_t(available) > limit - uint64_t(pos)) return false;
    std::array<char, 64 * 1024> buffer;
    for (qint64 left = available; left > 0;) {
        const auto n = input.read(buffer.data(), std::min<qint64>(buffer.size(), left));
        if (n <= 0 || output.write(buffer.data(), n) != n) return false;
        left -= n;
    }
    return true;
}

ManifestResponse FetchOfficialManifest(QNetworkAccessManager& manager, const QNetworkRequest& request, int timeout_ms)
{
    constexpr uint64_t limit = 1 << 20;
    std::unique_ptr<QNetworkReply> reply(manager.get(request));
    reply->setReadBufferSize(64 * 1024);
    QBuffer body;
    body.open(QIODevice::WriteOnly);
    bool within_limit{true};
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(reply.get(), &QIODevice::readyRead, &loop, [&] {
        if (!CopyAvailable(*reply, body, limit)) {
            within_limit = false;
            reply->abort();
        }
    });
    QObject::connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(timeout_ms);
    if (!reply->isFinished()) loop.exec();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!within_limit) return {{}, QObject::tr("Manifest exceeds the download limit."), status};
    if (!reply->isFinished()) return {{}, QObject::tr("Manifest download timed out."), status};
    if (reply->error() != QNetworkReply::NoError) return {{}, reply->errorString(), status};
    if ((status && (status < 200 || status >= 300)) || !CopyAvailable(*reply, body, limit)) {
        return {{}, QObject::tr("Invalid manifest response."), status};
    }
    return {body.data(), {}, status};
}

bool PackageRedirectAllowed(const QUrl& from, const QUrl& target)
{
    const QUrl url = from.resolved(target);
    return url.isValid() && url.port(443) == 443 && url.userInfo().isEmpty() &&
        IsOfficialDownloadUriAllowed(url.toString(QUrl::FullyEncoded).toStdString(), OfficialPackageTrustPolicy::REMOTE_SIGNED);
}

QString PackageCacheFilename(const QUrl& url, const uint256& digest)
{
    // Keep portable existing cache names so downloads can resume after an upgrade.
    static const QRegularExpression safe("^[a-zA-Z0-9_-][a-zA-Z0-9_. -]{0,180}\\.zip$", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression reserved("^(con|prn|aux|nul|com[0-9]|lpt[0-9])(?:\\.|$)", QRegularExpression::CaseInsensitiveOption);
    QString name = url.fileName(QUrl::FullyDecoded);
    if (safe.match(name).capturedLength() == name.size() && !name.isEmpty() && !name.contains(" .") && !reserved.match(name).hasMatch()) return name;
    return QString::fromStdString(digest.GetHex()) + ".zip";
}

VerifiedArtifact::VerifiedArtifact(const QString& path, uint64_t size, const uint256& digest)
    : QSaveFile(path), m_remaining(size), m_digest(digest)
{
    setDirectWriteFallback(false);
}

qint64 VerifiedArtifact::writeData(const char* data, qint64 len)
{
    if (len < 0 || uint64_t(len) > m_remaining) return -1;
    const qint64 written = QSaveFile::writeData(data, len);
    if (written > 0) {
        m_hash.Write(reinterpret_cast<const unsigned char*>(data), written);
        m_remaining -= written;
    }
    return written;
}

bool VerifiedArtifact::verifyAndCommit()
{
    uint256 digest;
    m_hash.Finalize(digest.begin());
    if (m_remaining || digest != m_digest) {
        cancelWriting();
        return false;
    }
    return commit();
}
