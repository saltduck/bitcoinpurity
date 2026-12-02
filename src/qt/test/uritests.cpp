// Copyright (c) 2009-2018 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/test/uritests.h>

#include <qt/guiutil.h>
#include <qt/walletmodel.h>

#include <bitcoin-build-config.h> // IWYU pragma: keep
#include <qt/officialnetwork.h>
#ifdef ENABLE_WALLET
#include <qt/paymentserver.h>
#endif
#include <common/args.h>
#include <test/util/setup_common.h>
#include <fstream>
#include <QBuffer>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>

void URITests::uriTests()
{
    SendCoinsRecipient rv;
    QUrl uri;
    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?req-dontexist="));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?dontexist="));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 0);

    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?label=Wikipedia Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString("Wikipedia Example Address"));
    QVERIFY(rv.amount == 0);

    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=0.001"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 100000);

    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=1.001"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 100100000);

    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=100&label=Wikipedia Example"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.amount == 10000000000LL);
    QVERIFY(rv.label == QString("Wikipedia Example"));

    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=x100x4"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.amount == 16777216LL);

    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=100x2"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.amount == 10000LL);

    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?message=Wikipedia Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString());

    QVERIFY(GUIUtil::parseBitcoinURI("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?message=Wikipedia Example Address", &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString());

    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?req-message=Wikipedia Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));

    // Commas in amounts are not allowed.
    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=1,000&label=Wikipedia Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=x1,0000&label=Wikipedia Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=1,000.0&label=Wikipedia Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    // There are two amount specifications. The last value wins.
    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=100&amount=200&label=Wikipedia Example"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.amount == 20000000000LL);
    QVERIFY(rv.label == QString("Wikipedia Example"));

    // The first amount value is correct. However, the second amount value is not valid. Hence, the URI is not valid.
    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=100&amount=1,000&label=Wikipedia Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    // Test label containing a question mark ('?').
    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=100&label=?"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.amount == 10000000000LL);
    QVERIFY(rv.label == QString("?"));

    // Escape sequences are not supported.
    uri.setUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=100&label=%3F"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.amount == 10000000000LL);
    QVERIFY(rv.label == QString("%3F"));
}

void URITests::officialNetworkPolicy()
{
    ArgsManager args;
    args.ForceSetArg("-proxy", "127.0.0.1:9050");
    QNetworkAccessManager manager;
    QVERIFY(ConfigureOfficialNetwork(manager, args));
    QCOMPARE(manager.proxy().type(), QNetworkProxy::Socks5Proxy);
    QCOMPARE(manager.proxy().port(), quint16{9050});
    args.ForceSetArg("-proxy", "127.0.0.1:9150=IPv4");
    QVERIFY(ConfigureOfficialNetwork(manager, args));
    QCOMPARE(manager.proxy().port(), quint16{9150});
    args.ForceSetArg("-onlynet", "onion");
    QVERIFY(!ConfigureOfficialNetwork(manager, args));
    args.ForceSetArg("-onlynet", "ipv4");
    args.ForceSetArg("-proxy", "unix:/unused");
    QVERIFY(!ConfigureOfficialNetwork(manager, args));
}

void URITests::wizardProxySettings()
{
    BasicTestingSetup setup{ChainType::REGTEST, {.extra_args = {"-chain=regtest"}}};
    std::ofstream{gArgs.GetDataDirBase() / "bitcoin.conf"} << "[regtest]\nproxy=127.0.0.1:9160\n";
    ArgsManager preview;
    QString error;
    QVERIFY2(ReadWizardNetworkSettings(preview, error), qPrintable(error));
    QNetworkAccessManager manager;
    QVERIFY(ConfigureOfficialNetwork(manager, preview));
    QCOMPARE(manager.proxy().port(), quint16{9160});
}

void URITests::boundedDownloads()
{
    QByteArray data("abcd");
    QBuffer input(&data), output;
    QVERIFY(input.open(QIODevice::ReadOnly));
    QVERIFY(output.open(QIODevice::WriteOnly));
    QVERIFY(!CopyAvailable(input, output, 3));
    QCOMPARE(output.pos(), qint64{0});
    QVERIFY(CopyAvailable(input, output, 4));
    QCOMPARE(output.data(), data);
}

void URITests::verifiedArtifact()
{
    QTemporaryDir tmp;
    const QString path = tmp.filePath("update.zip");
    QFile existing(path);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    QCOMPARE(existing.write("old"), qint64{3});
    existing.close();
    {
        VerifiedArtifact file(path, 3, uint256::ZERO);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("new"), qint64{3});
        QVERIFY(!file.verifyAndCommit());
    }
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("old"));
    existing.close();
    uint256 digest;
    CSHA256().Write(reinterpret_cast<const unsigned char*>("new"), 3).Finalize(digest.begin());
    VerifiedArtifact valid(path, 3, digest);
    QVERIFY(valid.open(QIODevice::WriteOnly));
    QCOMPARE(valid.write("new"), qint64{3});
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("old"));
    existing.close();
    QVERIFY(valid.verifyAndCommit());
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("new"));
}

void URITests::archiveFilename()
{
    const auto name = PackageCacheFilename(QUrl("https://example.test/releases/"), uint256::ONE);
    QCOMPARE(name, QString::fromStdString(uint256::ONE.GetHex()) + ".zip");
    QCOMPARE(PackageCacheFilename(QUrl("https://example.test/release.zip"), uint256::ONE), QString("release.zip"));
}

void URITests::packageRedirectPolicy()
{
    const QUrl origin("https://downloads.bitcoinpurity.org/pkg.zip");
    QVERIFY(PackageRedirectAllowed(origin, QUrl("/archive/pkg.zip")));
    QVERIFY(!PackageRedirectAllowed(origin, QUrl("https://example.test/pkg.zip")));
    QVERIFY(!PackageRedirectAllowed(origin, QUrl("http://downloads.bitcoinpurity.org/pkg.zip")));
}

void URITests::paymentFrame()
{
#ifdef ENABLE_WALLET
    const QString original("bitcoin:example");
    QByteArray frame;
    QDataStream stream(&frame, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_4_0);
    stream << original;
    QString uri;
    for (int length = 0; length < frame.size(); ++length) {
        QByteArray partial = frame.left(length);
        QBuffer input(&partial);
        QVERIFY(input.open(QIODevice::ReadOnly));
        QCOMPARE(PaymentServer::readFrame(input, uri), PaymentServer::Frame::Incomplete);
        QCOMPARE(input.pos(), qint64{0});
    }
    QBuffer input(&frame);
    QVERIFY(input.open(QIODevice::ReadOnly));
    QCOMPARE(PaymentServer::readFrame(input, uri), PaymentServer::Frame::Complete);
    QCOMPARE(uri, original);
#endif
}
