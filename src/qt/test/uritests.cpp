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
#include <util/string.h>
#include <fstream>
#include <QBuffer>
#include <QFile>
#include <QNetworkReply>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrl>

#if QT_CONFIG(ssl)
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslError>
#include <QSslKey>
#include <QSslSocket>

namespace {
class ManifestTestServer final : public QTcpServer
{
public:
    ManifestTestServer(const QSslCertificate& certificate, const QSslKey& key)
        : m_certificate(certificate), m_key(key) {}

protected:
    void incomingConnection(qintptr descriptor) override
    {
        auto* socket = new QSslSocket(this);
        if (!socket->setSocketDescriptor(descriptor)) {
            QFAIL("Could not accept the loopback TLS connection");
        }
        socket->setLocalCertificate(m_certificate);
        socket->setPrivateKey(m_key);
        socket->setPeerVerifyMode(QSslSocket::VerifyNone); // The server does not request a client certificate.
        connect(socket, &QSslSocket::readyRead, socket, [socket] {
            if (!socket->peek(4096).contains("\r\n\r\n")) return;
            socket->readAll();
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}");
            socket->disconnectFromHost();
        });
        socket->startServerEncryption();
    }

private:
    const QSslCertificate m_certificate;
    const QSslKey m_key;
};
} // namespace
#endif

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
    args.ForceSetArg("-networkactive", "0");
    QVERIFY(!ConfigureOfficialNetwork(manager, args));
    args.ForceSetArg("-networkactive", "1");
    QVERIFY(ConfigureOfficialNetwork(manager, args));
    QCOMPARE(manager.proxy().type(), QNetworkProxy::Socks5Proxy);
    QCOMPARE(manager.proxy().hostName(), QStringLiteral("127.0.0.1"));
    QCOMPARE(manager.proxy().port(), quint16{9050});
    QVERIFY(!manager.proxy().user().isEmpty());
    QVERIFY(!manager.proxy().password().isEmpty());

    QNetworkAccessManager second;
    QVERIFY(ConfigureOfficialNetwork(second, args));
    QVERIFY(manager.proxy().user() != second.proxy().user());
    QVERIFY(manager.proxy().password() != second.proxy().password());
    args.ForceSetArg("-proxyrandomize", "0");
    QVERIFY(ConfigureOfficialNetwork(second, args));
    QVERIFY(second.proxy().user().isEmpty());
    QVERIFY(second.proxy().password().isEmpty());

    args.ForceSetArg("-proxy", "127.0.0.1:9150=IPv4");
    QVERIFY(ConfigureOfficialNetwork(manager, args));
    QCOMPARE(manager.proxy().port(), quint16{9150});
    args.ForceSetArg("-onlynet", "onion");
    QVERIFY(!ConfigureOfficialNetwork(manager, args));
    args.ForceSetArg("-onlynet", "ipv4");
    args.ForceSetArg("-proxy", "unix:/unused");
    QVERIFY(!ConfigureOfficialNetwork(manager, args));
}

void URITests::socks5Proxy()
{
    QTcpServer proxy;
    QVERIFY2(proxy.listen(QHostAddress::LocalHost), qPrintable(proxy.errorString()));
    ArgsManager args;
    args.ForceSetArg("-proxy", "127.0.0.1:" + util::ToString(proxy.serverPort()));
    QNetworkAccessManager manager;
    QVERIFY(ConfigureOfficialNetwork(manager, args));
    const auto user = manager.proxy().user().toUtf8();
    const auto password = manager.proxy().password().toUtf8();
    const QByteArray credentials = QByteArray(1, '\x01') + char(user.size()) + user + char(password.size()) + password;
    const QByteArray request = QByteArray::fromHex("050100030f") + "fixture.invalid" + QByteArray::fromHex("0050");
    bool authenticated{false};
    bool tunneled{false};

    connect(&proxy, &QTcpServer::newConnection, &proxy, [&] {
        auto* socket = proxy.nextPendingConnection();
        enum class Step { METHODS, AUTHENTICATE, CONNECT, HTTP };
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket, step = Step::METHODS]() mutable {
            switch (step) {
            case Step::METHODS: {
                const QByteArray header = socket->peek(2);
                if (header.size() < 2) return;
                QCOMPARE(header.front(), '\x05');
                const int length = 2 + static_cast<unsigned char>(header.back());
                if (socket->bytesAvailable() < length) return;
                QVERIFY(socket->read(length).mid(2).contains('\x02'));
                socket->write(QByteArray::fromHex("0502"));
                step = Step::AUTHENTICATE;
                break;
            }
            case Step::AUTHENTICATE:
                if (socket->bytesAvailable() < credentials.size()) return;
                QCOMPARE(socket->read(credentials.size()), credentials);
                authenticated = true;
                socket->write(QByteArray::fromHex("0100"));
                step = Step::CONNECT;
                break;
            case Step::CONNECT:
                if (socket->bytesAvailable() < request.size()) return;
                QCOMPARE(socket->read(request.size()), request);
                tunneled = true;
                socket->write(QByteArray::fromHex("050000017f0000010050"));
                step = Step::HTTP;
                break;
            case Step::HTTP:
                if (!socket->peek(4096).contains("\r\n\r\n")) return;
                QVERIFY(socket->readAll().startsWith("GET /manifest HTTP/1.1\r\n"));
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}");
                socket->disconnectFromHost();
                break;
            }
        });
    });

    const QNetworkRequest manifest_req{QUrl("http://fixture.invalid/manifest")};
    const auto result = FetchOfficialManifest(manager, manifest_req, /*timeout_ms=*/5000);
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QVERIFY(authenticated);
    QVERIFY(tunneled);
    QCOMPARE(result.body, QByteArray("{}"));

    QTcpServer direct_target;
    QVERIFY(direct_target.listen(QHostAddress::LocalHost));
    proxy.close();
    const QNetworkRequest direct_req{QUrl(QStringLiteral("http://127.0.0.1:%1/manifest").arg(direct_target.serverPort()))};
    QNetworkAccessManager retry;
    QVERIFY(ConfigureOfficialNetwork(retry, args));
    auto network_error = QNetworkReply::NoError;
    connect(&retry, &QNetworkAccessManager::finished, &retry, [&](QNetworkReply* reply) {
        network_error = reply->error();
    });
    const auto failed = FetchOfficialManifest(retry, direct_req, /*timeout_ms=*/5000);
#if QT_VERSION < QT_VERSION_CHECK(6, 5, 3) || defined(Q_OS_MACOS)
    // Qt before 6.5.3 and the macOS network backend can report a refused proxy as unknown.
    QVERIFY(network_error == QNetworkReply::ProxyConnectionRefusedError ||
            network_error == QNetworkReply::UnknownNetworkError);
#else
    QCOMPARE(network_error, QNetworkReply::ProxyConnectionRefusedError);
#endif
    QVERIFY(!direct_target.hasPendingConnections());
    QVERIFY(!failed.error.isEmpty());
    QVERIFY(failed.body.isEmpty());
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

void URITests::httpsCertificates_data()
{
    QTest::addColumn<QString>("certificate");
    QTest::addColumn<bool>("trust_root");
    QTest::addColumn<bool>("success");
    QTest::newRow("trusted") << QStringLiteral("trusted.crt") << true << true;
    QTest::newRow("expired") << QStringLiteral("expired.crt") << true << false;
    QTest::newRow("wrong host") << QStringLiteral("wrong-host.crt") << true << false;
    QTest::newRow("untrusted") << QStringLiteral("trusted.crt") << false << false;
}

void URITests::httpsCertificates()
{
#if QT_CONFIG(ssl)
    if (!QSslSocket::supportsSsl()) QSKIP("HTTPS requires an available TLS backend.");
    QFETCH(QString, certificate);
    QFETCH(bool, trust_root);
    QFETCH(bool, success);

    // Synthetic credentials for a loopback-only server.
    const QString fixtures = QStringLiteral(":/test/data/tls/");
    QFile key_file(fixtures + "server-key.fixture");
    QVERIFY(key_file.open(QIODevice::ReadOnly));
    const QSslKey key(&key_file, QSsl::Rsa);
    QVERIFY(!key.isNull());
    const auto certificates = QSslCertificate::fromPath(fixtures + certificate);
    QCOMPARE(certificates.size(), 1);

    ManifestTestServer server(certificates.front(), key);
    QVERIFY2(server.listen(QHostAddress::LocalHost), qPrintable(server.errorString()));

    auto client_config = QSslConfiguration::defaultConfiguration();
    client_config.setPeerVerifyMode(QSslSocket::VerifyPeer);
    if (trust_root) {
        const auto ca = QSslCertificate::fromPath(fixtures + "ca.crt");
        QCOMPARE(ca.size(), 1);
        client_config.setCaCertificates(ca);
    }
    QNetworkRequest request(QUrl(QString("https://127.0.0.1:%1/manifest").arg(server.serverPort())));
    request.setSslConfiguration(client_config);
    QNetworkAccessManager manager;
    manager.setProxy(QNetworkProxy::NoProxy);
    bool certificate_rejected{false};
    connect(&manager, &QNetworkAccessManager::sslErrors, &manager,
            [&](QNetworkReply*, const QList<QSslError>& errors) { certificate_rejected = !errors.isEmpty(); });
    const auto result = FetchOfficialManifest(manager, request, /*timeout_ms=*/5000);
    if (success) {
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.status, 200);
        QCOMPARE(result.body, QByteArray("{}"));
    } else {
        QVERIFY2(certificate_rejected, qPrintable(result.error));
        QVERIFY(!result.error.isEmpty());
        QVERIFY(result.body.isEmpty());
    }
#else
    QSKIP("This Qt build has no SSL support.");
#endif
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

void URITests::verifiedArtifact_data()
{
    QTest::addColumn<QByteArray>("download");
    QTest::addColumn<bool>("cancel");
    QTest::addColumn<bool>("valid");
    QTest::newRow("valid") << QByteArray("verified") << false << true;
    QTest::newRow("truncated") << QByteArray("verifi") << false << false;
    QTest::newRow("wrong digest") << QByteArray("modified") << false << false;
    QTest::newRow("cancelled") << QByteArray("verified") << true << false;
}

void URITests::verifiedArtifact()
{
    QFETCH(QByteArray, download);
    QFETCH(bool, cancel);
    QFETCH(bool, valid);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filename = dir.filePath(QStringLiteral("package.zip"));
    const QByteArray old_data("previous");
    const QByteArray expected("verified");
    QFile existing(filename);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    QCOMPARE(existing.write(old_data), qint64(old_data.size()));
    existing.close();

    uint256 digest;
    CSHA256().Write(reinterpret_cast<const unsigned char*>(expected.constData()), expected.size()).Finalize(digest.begin());
    {
        VerifiedArtifact file(filename, expected.size(), digest);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(download), qint64(download.size()));
        QVERIFY(existing.open(QIODevice::ReadOnly));
        QCOMPARE(existing.readAll(), old_data);
        existing.close();
        if (cancel) {
            file.cancelWriting();
        } else {
            QCOMPARE(file.verifyAndCommit(), valid);
        }
    }
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), valid ? expected : old_data);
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
    QVERIFY(!PackageRedirectAllowed(origin, QUrl("https://downloads.bitcoinpurity.org:8443/pkg.zip")));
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
