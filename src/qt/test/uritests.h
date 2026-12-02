// Copyright (c) 2009-2015 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_TEST_URITESTS_H
#define BITCOIN_QT_TEST_URITESTS_H

#include <QObject>
#include <QTest>

class URITests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void uriTests();
    void officialNetworkPolicy();
    void wizardProxySettings();
    void boundedDownloads();
    void verifiedArtifact();
    void archiveFilename();
    void packageRedirectPolicy();
    void paymentFrame();
};

#endif // BITCOIN_QT_TEST_URITESTS_H
