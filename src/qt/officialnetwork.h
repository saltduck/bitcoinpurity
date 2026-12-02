// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or https://opensource.org/license/mit/.

#ifndef BITCOIN_QT_OFFICIALNETWORK_H
#define BITCOIN_QT_OFFICIALNETWORK_H

#include <crypto/sha256.h>
#include <uint256.h>

#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QSaveFile>

class ArgsManager;

bool ConfigureOfficialNetwork(QNetworkAccessManager& manager, const ArgsManager& args);
bool ReadWizardNetworkSettings(ArgsManager& args, QString& error);
bool CopyAvailable(QIODevice& input, QIODevice& output, uint64_t limit);
struct ManifestResponse {
    QByteArray body;
    QString error;
    int status;
};
ManifestResponse FetchOfficialManifest(QNetworkAccessManager& manager, const QNetworkRequest& request, int timeout_ms);
bool PackageRedirectAllowed(const QUrl& from, const QUrl& target);
QString PackageCacheFilename(const QUrl& url, const uint256& digest);

class VerifiedArtifact final : public QSaveFile
{
public:
    VerifiedArtifact(const QString& path, uint64_t size, const uint256& digest);
    bool verifyAndCommit();

protected:
    qint64 writeData(const char* data, qint64 len) override;

private:
    uint64_t m_remaining;
    const uint256 m_digest;
    CSHA256 m_hash;
};
#endif // BITCOIN_QT_OFFICIALNETWORK_H
